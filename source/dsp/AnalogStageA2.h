#pragma once
// ============================================================================
//  AnalogStageA2 - stadio analogico master True Stereo (post-mixer), Core C++ puro.
//  Gira a base rate. Ordine fisico (da documento):
//    detector -> head bump -> sag/bias/hum -> isteresi+glue -> roll-off
//    -> wow/flutter -> crosstalk -> pinch(Vinyl) -> DC block -> trim.
//  Detector fisici auto-contenuti (post-mixer). Latenza wow COSTANTE dichiarata.
//  Parametri expert (finestra F7): an_bump, an_sag, an_tape, an_warm, an_move,
//  an_space, an_mode + trim (bumpHz/Q, sagDb, bias, hum, drive, glue, wow/flutter
//  rate/depth, crosstalk, pinch) + slider globali vel_amount / ef_amount.
// ============================================================================
#include "AnalogCommon.h"
#include <juce_dsp/juce_dsp.h>

class AnalogStageA2
{
public:
    enum class Model : int { Tape = 0, Vinyl = 1, Console = 2 };

    struct Params
    {
        bool  enable     = true;
        int   model      = 0;        // 0 Tape, 1 Vinyl, 2 Console
        // macro di profondita' (sezioni finestra expert)
        float bump       = 0.4f;     // head bump
        float sag        = 0.4f;     // voltage sag + bias + hum
        float tape       = 0.5f;     // isteresi + glue + self-erasure
        float warm       = 0.3f;     // roll-off statico
        float move       = 0.25f;    // wow + flutter + drift
        float space      = 0.3f;     // crosstalk
        // modulazione musicale (slider globali)
        float velocity   = 0.0f;     // aggregate 0..1
        float ef         = 0.0f;     // EF musicale 0..1
        float velAmount  = 0.0f;
        float efAmount   = 0.0f;
        // trim expert
        float bumpHz     = 80.0f;    // 50..120
        float bumpQ      = 0.9f;
        float sagDb      = 1.5f;     // max calo gain
        float bias       = 0.15f;    // offset DC pre-shaper
        float hum        = 0.3f;     // livello hum
        float humHz      = 50.0f;    // rete 50 / 60 Hz (l'hum non segue piu' le note)
        float bumpKeyHz  = 0.0f;     // fondamentale della nota piu' bassa tenuta: il head bump la segue (0 = nessuna nota ancora suonata, vale bumpHz)
        float driveTrimDb = 0.0f;
        float glue       = 0.5f;
        float wowRate    = 0.6f;     // Hz
        float wowDepth   = 0.5f;
        float flutterRate = 9.0f;    // Hz
        float flutterDepth = 0.4f;
        float drift      = 0.3f;
        float crosstalk  = 0.4f;
        float pinch      = 0.4f;     // solo Vinyl
        float outTrimDb  = 0.0f;
    };

    void prepare (double sampleRate, int maxBlockSize);
    void reset();
    void setParams (const Params& p);
    void process (float* left, float* right, int numSamples);   // in-place (internamente a 2x se il motore e' a 1x)

    static constexpr int wowBaseDelay = 48;                     // ~1 ms a 48k
    static constexpr int getLatencySamples() { return wowBaseDelay; }

    // Con l'oversampling in rendering l'intero motore gira a "scale" volte la frequenza dell'host: i ritardi
    // di wow/flutter, espressi in campioni, vanno moltiplicati per tenere gli stessi millisecondi (stesso suono)
    void setRateScale(int scale) noexcept { rateScale = scale >= 1 ? scale : 1; }
    int getLatencySamplesScaled() const noexcept { return wowBaseDelay * rateScale; }
    float getOversamplingLatency() const noexcept { return osMul > 1 ? os2x.getLatencyInSamples() : 0.0f; }

private:
    void processCore (float* left, float* right, int numSamples);   // l'intero stadio, alla frequenza interna "sr"
    int rateScale = 1;
    // Oversampling 2x dell'intero stadio (isteresi, saturazione, wow/flutter, pinch): attivo solo quando il motore
    // gira alla frequenza dell'host. Nel rendering 4x/8x il motore e' gia' sovracampionato e non serve altro.
    int osMul = 1;
juce::dsp::Oversampling<float> os2x { 2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true };

    struct Detector
    {
        pdan::FastEnv fast, high;
        pdan::OnePoleLP highHPlp, lowLP, slowSq;
        float slow = 0, low = 0;
        void prepare (float sr);
        void reset();
        void process (float x);
    };

    struct Channel
    {
        Detector det;
        pdan::Biquad headBump;
        pdan::OnePoleLP rollOff;
        pdan::AdaaTanh tapeSat;
        float tapeLag = 0;
        pdan::FastEnv glueEnv;
        pdan::FracDelay<512> wowLine;   // 128 campioni x 4 (oversampling in rendering)
        float wowPhase = 0, flutterPhase = 0;
        pdan::OnePoleLP driftLP;
        pdan::OnePoleHP ctHP, ctHP2;
        pdan::OnePoleLP ctLP;
        pdan::Biquad ctAP;
        pdan::OnePoleLP pinchLP;
        pdan::OnePoleHP dc;
    };

    double sr = 48000.0;
    Params target{};
    pdan::Smoother smBump, smSag, smTape, smWarm, smMove, smSpace;
    pdan::Smoother smVel, smEf, smVelAmt, smEfAmt;
    std::array<Channel, 2> ch{};
    pdan::FastEnv sagEnv;
    float humPhase = 0, groovePhase = 0;
    float bumpHzCur = 0;                                        // frequenza del head bump, smussata (0 = da inizializzare)
    pdan::Rng rng;
    float driveTrimLin = 1, outTrimLin = 1;
    float cFastA = 0, cFastR = 0, cTapeA = 0, cTapeR = 0;
};