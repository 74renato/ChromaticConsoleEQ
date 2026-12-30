#include "AnalogStageA1.h"

void AnalogStageA1::prepare (double sampleRateOS, int maxBlockSize)
{
    (void) maxBlockSize;
    sr = sampleRateOS > 1000.0 ? sampleRateOS : 96000.0;
    const float s = (float) sr;

    for (auto* sm : { &smDrive, &smAsym, &smSlew, &smVel, &smEf, &smTiming,
                      &smGainL, &smGainR, &smDriveL, &smDriveR })
        sm->prepare (s, 3.0f);

    for (auto& c : ch)
    {
        c.fast.prepare(s, 0.001f, 0.005f);
        c.dc.set(7.0f, s);
        c.timingLine.reset();
        c.slewPrev = 0;
        c.satAdaa.reset();
    }
    rebuildTolerance();
    setParams (target);
    for (auto* sm : { &smDrive, &smAsym, &smSlew, &smVel, &smEf, &smTiming,
                      &smGainL, &smGainR, &smDriveL, &smDriveR })
        sm->snap();
}

void AnalogStageA1::setVoiceIndex (uint32_t index)
{
    voiceIndex = index;
    rebuildTolerance();
}

void AnalogStageA1::reset()
{
    for (auto& c : ch)
    {
        c.fast.reset();
        c.dc.reset();
        c.timingLine.reset();
        c.slewPrev = 0;
        c.satAdaa.reset();
    }
}

void AnalogStageA1::rebuildTolerance()
{
    const float t = target.tolerance;
    const uint32_t b = voiceIndex * 7u;
    tol.pitchCents    = 10.0f * t * pdan::hashSigned (b + 1);
    tol.cutoffSt      = 1.5f  * t * pdan::hashSigned (b + 2);
    tol.driveMul      = 1.0f + 0.15f * t * pdan::hashSigned (b + 3);
    tol.gainLin       = std::pow (2.0f, (0.3f * t * pdan::hashSigned (b + 4)) / 20.0f);
    tol.timingSamples = 8.0f * t * 0.5f * (1.0f + pdan::hashSigned (b + 5));
    tol.lrDriveMul    = 1.0f + 0.10f * t * pdan::hashSigned (b + 6);
    tol.lrGainLin     = std::pow (2.0f, (0.2f * t * pdan::hashSigned (b + 7)) / 20.0f);
}

void AnalogStageA1::setParams(const Params& p)
{
    // Ricalcola la tolleranza SOLO se il parametro è effettivamente cambiato
    // oppure se gli smoother non sono ancora stati inizializzati (target == 0)
    if (target.tolerance != p.tolerance || smGainL.target == 0.0f)
    {
        target.tolerance = p.tolerance;
        rebuildTolerance();
        smGainL.set(tol.gainLin);
        smGainR.set(tol.gainLin * tol.lrGainLin);
        smDriveL.set(tol.driveMul);
        smDriveR.set(tol.driveMul * tol.lrDriveMul);
    }

    target = p;
    driveTrimLin = std::pow(2.0f, p.driveTrimDb / 20.0f);
    smDrive.set(p.drive);
    smAsym.set(p.asym);
    smSlew.set(p.slew);
    smVel.set(p.velocity);
    smEf.set(p.ef);
    smTiming.set(p.timing);
}

void AnalogStageA1::process (float* left, float* right, int numSamples)
{
    if (left == nullptr || right == nullptr || numSamples <= 0)
        return;
    if (! target.enable)
        return;                                   // bypass bit-exact

    const float velAmt = target.velAmount;
    const float efAmt  = target.efAmount;
    const float slewBase = pdan::clampf (target.slewBase, 0.02f, 1.0f);

    for (int i = 0; i < numSamples; ++i)
    {
        const float drv  = smDrive.next();
        const float asym = smAsym.next();
        const float slw  = smSlew.next();
        const float vel  = smVel.next();
        const float ef   = smEf.next();
        const float tim  = smTiming.next();
        const float gL = smGainL.next(), gR = smGainR.next();
        const float dL = smDriveL.next(), dR = smDriveR.next();

        // Modulazione musicale globale (slider V / EF), smoothata
        const float mod = pdan::clamp01 (0.55f * vel * velAmt + 0.45f * ef * efAmt);
        const float jitter = tim * tol.timingSamples;

        for (int c = 0; c < 2; ++c)
        {
            Channel& s = ch[c];
            float x = (c == 0) ? left[i] : right[i];

            // 1. Timing offset meccanico (delay frazionario, base 1 campione costante)
            s.timingLine.push (x);
            x = s.timingLine.read ((1.0f + jitter) * rateScale);

            // 2. Detector locale veloce (program-dependence istantanea per voce)
            const float f = s.fast.process (x);

            // 3. Slew rate limiter: la soglia scende con l'energia locale e la velocity
            const float maxD = slewBase
                * (1.0f - 0.75f * slw * pdan::clamp01 (0.6f * f + 0.4f * vel * velAmt));
            float y = s.slewPrev + pdan::clampf (x - s.slewPrev, -maxD, maxD);
            s.slewPrev = y;

            // 4. Drive asimmetrico: gain cresce con livello/velocity/EF,
            //    il bias (armoniche pari) pesa di piu' a bassi livelli
            const float level = pdan::clamp01(f);
            const float g = driveTrimLin * (c == 0 ? dL : dR)
                * (1.0f + 6.0f * drv * (0.35f + 0.65f * pdan::clamp01(mod + 0.7f * level)));
            const float b = 0.8f * asym * (1.0f - 0.5f * level);
            const float tb = std::tanh(b); // Calcolato una volta per campione
            const float norm = (1.0f - tb * tb) * g;

            // Sostituito std::tanh(g*y+b) con AdaaTanh per anti-aliasing
            y = (s.satAdaa.process(g * y + b) - tb) / norm;

            // 5. Tolerance di gain + DC blocker post-shaper
            y *= (c == 0 ? gL : gR);
            y = s.dc.process (y);

            if (c == 0) left[i] = y; else right[i] = y;
        }
    }
}