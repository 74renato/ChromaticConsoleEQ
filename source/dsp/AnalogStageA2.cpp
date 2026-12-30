#include "AnalogStageA2.h"
#include <cstring>

// ---- Detector fisici (post-mixer): 4 env per canale -------------------------
void AnalogStageA2::Detector::prepare (float sr)
{
    fast.prepare (sr, 0.001f, 0.005f);
    high.prepare (sr, 0.002f, 0.040f);
    highHPlp.set (4000.0f, sr);
    lowLP.set (150.0f, sr);
    slowSq.a = pdan::lpA (10.0f, sr);          // RMS ~100 ms
}
void AnalogStageA2::Detector::reset()
{
    fast.reset(); high.reset();
    highHPlp.reset(); lowLP.reset(); slowSq.reset();
    slow = low = 0;
}
void AnalogStageA2::Detector::process (float x)
{
    fast.process (x);
    const float hx = x - highHPlp.process (x); // HP ~4 kHz
    high.process (hx);
    const float lx = lowLP.process (x);        // LP ~150 Hz
    low = std::fabs (lx);
    slowSq.process (x * x);
    slow = std::sqrt (slowSq.z + pdan::kDenorm);
}

// ---- prepare / reset / setParams -------------------------------------------
void AnalogStageA2::prepare (double sampleRate, int maxBlockSize)
{
    (void) maxBlockSize;
    osMul = rateScale <= 1 ? 2 : 1;
os2x.initProcessing (static_cast<size_t> (std::max (maxBlockSize, 64)));
os2x.reset();

    sr = (sampleRate > 1000.0 ? sampleRate : 48000.0) * (double) osMul;
    const float s = (float) sr;

    for (auto* sm : { &smBump, &smSag, &smTape, &smWarm, &smMove, &smSpace,
                      &smVel, &smEf, &smVelAmt, &smEfAmt })
        sm->prepare (s, 3.0f);

    for (auto& c : ch)
    {
        c.det.prepare (s);
        c.rollOff.set (16000.0f, s);
        c.tapeSat.reset();
        c.tapeLag = 0;
        c.glueEnv.prepare (s, 0.0005f, 0.080f);
        c.wowLine.reset();
        c.wowPhase = c.flutterPhase = 0;
        c.driftLP.set (2.0f, s);
        c.ctHP.set (1000.0f, s);
        c.ctHP2.set (500.0f, s);
        c.ctLP.set (8000.0f, s);
        c.ctAP.allPass (s, 2000.0f, 0.7f);
        c.pinchLP.set (16000.0f, s);
        c.dc.set (7.0f, s);
    }
    sagEnv.prepare (s, 0.005f, 0.150f);
    humPhase = groovePhase = 0;
    bumpHzCur = 0;
    cFastA = pdan::tauG (0.001f, s);
    cFastR = pdan::tauG (0.005f, s);
    cTapeA = pdan::tauG (0.0005f, s);
    cTapeR = pdan::tauG (0.002f, s);

    setParams (target);
    for (auto* sm : { &smBump, &smSag, &smTape, &smWarm, &smMove, &smSpace,
                      &smVel, &smEf, &smVelAmt, &smEfAmt })
        sm->snap();
}

void AnalogStageA2::reset()
{
    for (auto& c : ch)
    {
        c.det.reset();
        c.headBump.reset();
        c.rollOff.reset();
        c.tapeSat.reset();
        c.tapeLag = 0;
        c.glueEnv.reset();
        c.wowLine.reset();
        c.driftLP.reset();
        c.ctHP.reset(); c.ctHP2.reset(); c.ctLP.reset();
        c.ctAP.reset();
        c.pinchLP.reset();
        c.dc.reset();
    }
    sagEnv.reset();
os2x.reset();
}

void AnalogStageA2::setParams (const Params& p)
{
    target = p;
    driveTrimLin = std::pow (2.0f, p.driveTrimDb / 20.0f);
    outTrimLin   = std::pow (2.0f, p.outTrimDb / 20.0f);
    smBump.set (p.bump);   smSag.set (p.sag);   smTape.set (p.tape);
    smWarm.set (p.warm);   smMove.set (p.move); smSpace.set (p.space);
    smVel.set (p.velocity); smEf.set (p.ef);
    smVelAmt.set (p.velAmount); smEfAmt.set (p.efAmount);
}

// ---- process ---------------------------------------------------------------
void AnalogStageA2::process(float* left, float* right, int numSamples)
{
    if (left == nullptr || right == nullptr || numSamples <= 0)
        return;
    if (!target.enable)
        return;                                   // bypass bit-exact
    if (osMul == 1 || (numSamples & 3) != 0)
    {
        processCore(left, right, numSamples);
        return;
    }

    float* chans[2] = { left, right };
    juce::dsp::AudioBlock<float> block (chans, 2, static_cast<size_t> (numSamples));
    auto osBlock = os2x.processSamplesUp (block);
    processCore (osBlock.getChannelPointer (0),
                 osBlock.getChannelPointer (1),
                 static_cast<int> (osBlock.getNumSamples()));
    os2x.processSamplesDown (block);

}

void AnalogStageA2::processCore(float* left, float* right, int numSamples)
{
    if (left == nullptr || right == nullptr || numSamples <= 0)
        return;
    if (!target.enable)
        return;

    const float s = (float)sr;
    const int model = target.model;
    const float bumpQ = pdan::clampf(target.bumpQ, 0.3f, 3.0f);
    // Head bump: segue la nota piu' bassa tenuta (keytrack automatico), con transizione smussata (circa 40 ms,
    // in scala logaritmica). Il bump e' un effetto di basse frequenze: le note acute vengono riportate per ottave
    // sotto i 500 Hz, cosi' il picco resta sulla stessa nota. Senza note suonate vale il controllo B.HZ.
    float bumpTarget = pdan::clampf(target.bumpHz, 50.0f, 120.0f);
    if (target.bumpKeyHz > 0.0f)
    {
        bumpTarget = pdan::clampf(target.bumpKeyHz, 20.0f, 20000.0f);
        while (bumpTarget > 500.0f)
            bumpTarget *= 0.5f;
        bumpTarget = std::max(bumpTarget, 30.0f);
    }
    if (bumpHzCur <= 0.0f)
        bumpHzCur = bumpTarget;
    const float bumpLogTarget = std::log(bumpTarget);
    const float humHz = target.humHz > 55.0f ? 60.0f : 50.0f;     // hum: sempre la frequenza di rete
    const float wowInc = 2.0f * pdan::kPi * pdan::clampf(target.wowRate, 0.1f, 4.0f) / s;
    const float flInc = 2.0f * pdan::kPi * pdan::clampf(target.flutterRate, 3.0f, 20.0f) / s;
    const float grooveInc = 2.0f * pdan::kPi * 0.05f / s;
    const float pinchAmt = pdan::clamp01(target.pinch);

    // Sub-block processing a 32 campioni per il Biquad
    for (int i = 0; i < numSamples; i += 32)
    {
        const int chunkEnd = std::min(i + 32, numSamples);

        // Head bump: un passo di smussamento per sub-block
        bumpHzCur = std::exp(std::log(bumpHzCur)
            + (bumpLogTarget - std::log(bumpHzCur)) * (1.0f - std::exp(-static_cast<float>(chunkEnd - i) / (0.040f * s))));

        // --- Calcolo Biquad ogni 32 campioni (Sub-block) ---
        for (int c = 0; c < 2; ++c)
        {
            Channel& st = ch[c];
            const float currentMod = pdan::clamp01(0.55f * smVel.cur * smVelAmt.cur + 0.45f * smEf.cur * smEfAmt.cur);
            const float bumpGain = smBump.cur * 4.0f * pdan::clamp01(st.det.low)
                * (1.0f - pdan::clamp01(st.det.low)) * (1.0f + 0.5f * currentMod);
            st.headBump.peaking(s, bumpHzCur, bumpQ, bumpGain * 3.0f);
        }

        // --- Elaborazione dei campioni nel sub-block ---
        for (int j = i; j < chunkEnd; ++j)
        {
            const float bump = smBump.next();
            const float sag = smSag.next();
            const float tape = smTape.next();
            const float warm = smWarm.next();
            const float move = smMove.next();
            const float space = smSpace.next();
            const float vel = smVel.next();
            const float ef = smEf.next();
            const float velA = smVelAmt.next();
            const float efA = smEfAmt.next();
            const float mod = pdan::clamp01(0.55f * vel * velA + 0.45f * ef * efA);

            const float x0 = left[j], x1 = right[j];
            ch[0].det.process(x0);
            ch[1].det.process(x1);

            // Alimentatore condiviso: sag sul picco energetico dei due canali
            const float sagDrive = std::max(ch[0].det.slow, ch[1].det.slow);
            const float sagE = sagEnv.process(sagDrive);

            // Sostituzione matematica: std::pow(10, x) -> std::exp(x * ln(10))
            const float sagGain = std::exp(-target.sagDb * sag * sagE * 0.11512925f);

            const float biasOff = target.bias * sag * sagE;
            humPhase += 2.0f * pdan::kPi * humHz / s;
            if (humPhase > 2.0f * pdan::kPi) humPhase -= 2.0f * pdan::kPi;

            // Sostituzione: std::sin -> pdan::fastSin
            const float humSig = target.hum * sag * sagE
                * (pdan::fastSin(humPhase) + 0.3f * pdan::fastSin(3.0f * humPhase));

            groovePhase += grooveInc;
            if (groovePhase > 2.0f * pdan::kPi) groovePhase -= 2.0f * pdan::kPi;
            const float groove = 0.5f + 0.5f * pdan::fastSin(groovePhase);
            const float noise = rng.next();

            float preX[2];
            for (int c = 0; c < 2; ++c)
            {
                Channel& st = ch[c];
                const Detector& d = st.det;
                float x = (c == 0) ? x0 : x1;

                // 1. Head bump (coefficienti già calcolati all'inizio del sub-block)
                x = st.headBump.process(x);

                // 2. Voltage sag + bias shift + hum
                x = x * sagGain + biasOff + humSig;

                // 3. Isteresi memory + saturazione ADAA
                const float dir = x - st.tapeLag;
                st.tapeLag += (1.0f - (dir > 0.0f ? cTapeA : cTapeR)) * dir;
                const float mem = x + tape * 0.5f * (st.tapeLag - x);
                const float drive = driveTrimLin
                    * (1.0f + 4.0f * tape * pdan::clamp01(0.3f + 0.7f * d.fast.env + 0.5f * mod));
                const float sat = st.tapeSat.process(mem * drive);
                x = x + tape * (sat - x);

                // 4. Glue compression (soft knee, rapida)
                const float gEnv = st.glueEnv.process(x);

                // Sostituzione: 20*log10(x) -> 8.6858*ln(x)
                const float gDb = 8.6858896f * std::log(std::max(gEnv, 1.0e-6f));

                const float thr = -10.0f, knee = 6.0f, ratio = 2.0f;
                float over = gDb - thr;
                float gr = 0.0f;
                if (over > knee * 0.5f)        gr = over * (1.0f - 1.0f / ratio);
                else if (over > -knee * 0.5f) { const float t = over + knee * 0.5f; gr = t * t / (2.0f * knee) * (1.0f - 1.0f / ratio); }

                // Sostituzione: std::pow(10, x) -> std::exp(x * ln(10))
                x *= std::exp(-gr * tape * target.glue * (1.0f + 0.5f * mod) * 0.11512925f);

                // 5. Dynamic HF roll-off (self-erasure): cutoff scende con envHigh
                const float baseCut = 20000.0f - warm * 8000.0f;
                const float cut = baseCut - pdan::clamp01(d.high.env) * tape * 9000.0f * (1.0f + 0.5f * ef * efA);
                st.rollOff.a = pdan::lpA(pdan::clampf(cut, 4000.0f, 20000.0f), s);
                x = st.rollOff.process(x);

                // 6. Wow & Flutter (delay frazionario, base costante)
                const float rateMul = (c == 0) ? 1.0f : 1.03f;
                st.wowPhase += wowInc * rateMul;
                if (st.wowPhase > 2.0f * pdan::kPi) st.wowPhase -= 2.0f * pdan::kPi;
                st.flutterPhase += flInc * rateMul;
                if (st.flutterPhase > 2.0f * pdan::kPi) st.flutterPhase -= 2.0f * pdan::kPi;
                const float drift = st.driftLP.process(noise);

                // Sostituzione: std::sin -> pdan::fastSin
                const float delay = ((float)wowBaseDelay
                    + move * target.wowDepth * 12.0f * pdan::fastSin(st.wowPhase)
                    + move * target.flutterDepth * 3.0f * pdan::fastSin(st.flutterPhase)
                    + move * target.drift * 2.0f * drift) * (float)(rateScale * osMul);
                st.wowLine.push(x);
                x = st.wowLine.read(delay);

                preX[c] = x;
            }

            // 7. Crosstalk true stereo (dal canale opposto, filtrato + sfasato + dinamico)
            for (int c = 0; c < 2; ++c)
            {
                Channel& st = ch[c];
                const float opp = preX[1 - c];
                float bleed;
                if (model == 2)                          // Console: HP ~1 kHz
                    bleed = opp - st.ctHP.process(opp);
                else                                     // Tape/Vinyl: BP 500 Hz - 8 kHz
                {
                    bleed = opp - st.ctHP2.process(opp);
                    bleed = st.ctLP.process(bleed);
                }
                bleed = st.ctAP.process(bleed);
                const float oppEnv = ch[1 - c].det.fast.env;
                const float amt = space * target.crosstalk
                    * (0.5f + 0.5f * pdan::clamp01(oppEnv)) * (1.0f + 0.5f * mod);
                float x = preX[c] + bleed * amt * 0.15f;

                // 8. Pinch effect (solo Vinyl): distorsione HF x livello x posizione solco
                if (model == 1)
                {
                    const float hf = x - st.pinchLP.process(x);
                    const float pd = pinchAmt * pdan::clamp01(st.det.high.env)
                        * (0.5f + 0.5f * groove) * (1.0f + 0.5f * mod);
                    x += pd * 0.3f * std::tanh(hf * 3.0f);
                    st.pinchLP.a = pdan::lpA(16000.0f - pd * 6000.0f, s);
                    x = st.pinchLP.process(x);
                }

                // 9. DC blocker + trim
                x = st.dc.process(x) * outTrimLin;
                if (c == 0) left[j] = x; else right[j] = x;
            }
        }
    }
}