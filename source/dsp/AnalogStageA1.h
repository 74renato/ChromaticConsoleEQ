#pragma once
// ============================================================================
//  AnalogStageA1 - stadio analogico per voce (pre-filtro), Core C++ puro.
//  Gira al rate OS esistente del synth (2x): nessun oversampling aggiuntivo.
//  Ordine fisico: timing offset -> slew limiter -> drive asimmetrico -> DC block.
//  Tolerance pitch/cutoff esposta al call site (non si fa sull'audio).
//  Parametri expert (finestra dedicata, F7): a1_drive, a1_asym, a1_slew,
//  a1_slew_base, a1_tol, a1_timing, a1_trim_db + slider globali vel/ef_amount.
// ============================================================================
#include "AnalogCommon.h"

class AnalogStageA1
{
public:
    struct Tolerance
    {
        float pitchCents    = 0;   // da sommare al pitch al note-on
        float cutoffSt      = 0;   // da sommare al cutoff (copia Settings per voce)
        float driveMul      = 1;
        float gainLin       = 1;
        float timingSamples = 0;   // jitter di timing a rate OS
        float lrDriveMul    = 1;   // mismatch L/R
        float lrGainLin     = 1;
    };

    struct Params
    {
        bool  enable     = true;
        float drive      = 0.5f;    // 0..1 macro/sezione Drive
        float asym       = 0.35f;   // 0..1 quota armoniche pari (bias punto operativo)
        float slew       = 0.4f;    // 0..1 profondita' slew program-dependent
        float slewBase   = 0.25f;   // delta massimo per campione (a rate OS)
        float tolerance  = 0.3f;    // 0..1 spread meccanico
        float timing     = 0.3f;    // 0..1 quota jitter di timing
        float velocity   = 0.0f;    // 0..1 della voce
        float ef         = 0.0f;    // EF musicale 0..1 (valore del blocco)
        float velAmount  = 0.0f;    // slider globale V (default 0)
        float efAmount   = 0.0f;    // slider globale EF (default 0)
        float driveTrimDb = 0.0f;   // trim expert -12..+12 dB
    };

    void prepare (double sampleRateOS, int maxBlockSize);
    void setRateScale (int factor) noexcept { rateScale = 0.5f * float (factor >= 1 ? factor : 2); }   // 1.0 = 2x
    void setVoiceIndex (uint32_t index);   // 0..15 voci, 16 = external in
    void reset();
    void setParams (const Params& p);      // una volta per blocco
    const Tolerance& tolerance() const { return tol; }
    void process (float* left, float* right, int numSamples);   // in-place
    float fastEnv (int channel) const { return ch[channel].fast.env; }

private:
    struct Channel
    {
        pdan::FastEnv fast;
        pdan::OnePoleHP dc;
        pdan::FracDelay<64> timingLine;
        float slewPrev = 0;
        pdan::AdaaTanh satAdaa;
    };

    void rebuildTolerance();

    float rateScale = 1.0f;
    double sr = 96000.0;
    Params target{};
    pdan::Smoother smDrive, smAsym, smSlew, smVel, smEf, smTiming;
    pdan::Smoother smGainL, smGainR, smDriveL, smDriveR;
    std::array<Channel, 2> ch{};
    Tolerance tol{};
    uint32_t voiceIndex = 0;
    float driveTrimLin = 1.0f;
};