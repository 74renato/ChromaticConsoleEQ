#pragma once
// ============================================================================
//  ChromaticSSLEQ.h — EQ stile console (10 controlli + Bell/Filters)
//  Topologia: Cytomic SVF 64-bit (double) lineare e trasparente (stile ZL EQ)
//  Frequenze quantizzate sulla scala cromatica C1..C8 (432 Hz / 440 Hz)
// ============================================================================
#include <cmath>
#include <algorithm>
#include <array>

namespace dsp
{
class CytomicSVF
{
public:
    enum class Type { LowPass, HighPass, Peak, LowShelf, HighShelf };

    void reset() noexcept { ic1eq = ic2eq = 0.0; }

    void setParameters (double sampleRate, double freqHz, double q, double gainDb, Type type) noexcept
    {
        const double safeFreq = std::clamp (freqHz, 10.0, sampleRate * 0.49);
        const double safeQ    = std::max (q, 0.1);
        const double g        = std::tan (3.14159265358979323846 * safeFreq / sampleRate);
        const double A        = std::pow (10.0, gainDb / 40.0);

        switch (type)
        {
            case Type::LowPass:
            {
                const double k = 1.0 / safeQ;
                a1 = 1.0 / (1.0 + g * (g + k));
                a2 = g * a1;
                a3 = g * a2;
                m0 = 0.0; m1 = 0.0; m2 = 1.0;
                break;
            }
            case Type::HighPass:
            {
                const double k = 1.0 / safeQ;
                a1 = 1.0 / (1.0 + g * (g + k));
                a2 = g * a1;
                a3 = g * a2;
                m0 = 1.0; m1 = -k; m2 = -1.0;
                break;
            }
            case Type::Peak:
            {
                const double k = 1.0 / (safeQ * A);
                a1 = 1.0 / (1.0 + g * (g + k));
                a2 = g * a1;
                a3 = g * a2;
                m0 = 1.0; m1 = k * (A * A - 1.0); m2 = 0.0;
                break;
            }
            case Type::LowShelf:
            {
                const double gs = g / std::sqrt (A);
                const double k  = 1.0 / safeQ;
                a1 = 1.0 / (1.0 + gs * (gs + k));
                a2 = gs * a1;
                a3 = gs * a2;
                m0 = 1.0; m1 = k * (A - 1.0); m2 = (A * A - 1.0);
                break;
            }
            case Type::HighShelf:
            {
                const double gs = g * std::sqrt (A);
                const double k  = 1.0 / safeQ;
                a1 = 1.0 / (1.0 + gs * (gs + k));
                a2 = gs * a1;
                a3 = gs * a2;
                m0 = A * A; m1 = k * (1.0 - A) * A; m2 = (1.0 - A * A);
                break;
            }
        }
    }

    inline double process (double v0) noexcept
    {
        const double v3 = v0 - ic2eq;
        const double v1 = a1 * ic1eq + a2 * v3;
        const double v2 = ic2eq + a2 * ic1eq + a3 * v3;
        ic1eq = 2.0 * v1 - ic1eq;
        ic2eq = 2.0 * v2 - ic2eq;
        return m0 * v0 + m1 * v1 + m2 * v2;
    }

private:
    double a1 = 0.0, a2 = 0.0, a3 = 0.0;
    double m0 = 1.0, m1 = 0.0, m2 = 0.0;
    double ic1eq = 0.0, ic2eq = 0.0;
};

class ChromaticSSLEQ
{
public:
    // Indici note MIDI: C1 = 24, C8 = 108 (85 semitoni totali)
    static constexpr int kMinMidi = 24;  // C1
    static constexpr int kMaxMidi = 108; // C8

    // Range cromatici per banda (indici MIDI)
    static constexpr int kHpfMin = 24, kHpfMax = 60;  // C1 .. C4
    static constexpr int kLfMin  = 24, kLfMax  = 55;  // C1 .. G3
    static constexpr int kLmfMin = 43, kLmfMax = 79;  // G2 .. G5
    static constexpr int kHmfMin = 67, kHmfMax = 103; // G4 .. G7
    static constexpr int kHfMin  = 72, kHfMax  = 108; // C5 .. C8
    static constexpr int kLpfMin = 72, kLpfMax = 108; // C5 .. C8

    struct Params
    {
        bool  bypass     = false;
        bool  tuning432  = false; // false = 440 Hz, true = 432 Hz

        // Filtri (step 0 = OFF, step 1..N = nota cromatica)
        int   hpfStep    = 0;
        int   lpfStep    = 0;

        // Low Band (LF)
        int   lfNoteIdx  = 12;    // offset da kLfMin (default C2)
        float lfGainDb   = 0.0f;
        bool  lfBell     = false;

        // Low-Mid Band (LMF)
        int   lmfNoteIdx = 17;    // offset da kLmfMin (default C4)
        float lmfGainDb  = 0.0f;
        float lmfQ       = 1.0f;

        // High-Mid Band (HMF)
        int   hmfNoteIdx = 17;    // offset da kHmfMin (default C6)
        float hmfGainDb  = 0.0f;
        float hmfQ       = 1.0f;

        // High Band (HF)
        int   hfNoteIdx  = 24;    // offset da kHfMin (default C7)
        float hfGainDb   = 0.0f;
        bool  hfBell     = false;
    };

    static double midiToFreq (int midiNote, bool is432Hz) noexcept
    {
        const double a4 = is432Hz ? 432.0 : 440.0;
        return a4 * std::pow (2.0, (static_cast<double> (midiNote) - 69.0) / 12.0);
    }

    void prepare (double sampleRate) noexcept
    {
        sr = (sampleRate > 1000.0) ? sampleRate : 44100.0;
        reset();
        updateFilters (true);
    }

    void reset() noexcept
    {
        for (auto& c : ch)
        {
            c.hpf1.reset(); c.hpf2.reset();
            c.lpf.reset();
            c.lf.reset(); c.lmf.reset(); c.hmf.reset(); c.hf.reset();
        }
    }

    void setParams (const Params& p) noexcept
    {
        params = p;
        updateFilters (false);
    }

    void process (float* left, float* right, int numSamples) noexcept
    {
        if (params.bypass || left == nullptr || right == nullptr || numSamples <= 0)
            return;

        const bool hpfOn = params.hpfStep > 0;
        const bool lpfOn = params.lpfStep > 0;

        for (int i = 0; i < numSamples; ++i)
        {
            double l = static_cast<double> (left[i]);
            double r = static_cast<double> (right[i]);

            if (hpfOn)
            {
                // 18 dB/oct stile SSL (2° ordine + 1° ordine approssimato con doppio SVF Q=0.707/0.54)
                l = ch[0].hpf2.process (ch[0].hpf1.process (l));
                r = ch[1].hpf2.process (ch[1].hpf1.process (r));
            }
            if (lpfOn)
            {
                l = ch[0].lpf.process (l);
                r = ch[1].lpf.process (r);
            }

            l = ch[0].lf.process (l);
            r = ch[1].lf.process (r);

            l = ch[0].lmf.process (l);
            r = ch[1].lmf.process (r);

            l = ch[0].hmf.process (l);
            r = ch[1].hmf.process (r);

            l = ch[0].hf.process (l);
            r = ch[1].hf.process (r);

            left[i]  = static_cast<float> (l);
            right[i] = static_cast<float> (r);
        }
    }

private:
    struct ChannelFilters
    {
        CytomicSVF hpf1, hpf2, lpf;
        CytomicSVF lf, lmf, hmf, hf;
    };

    void updateFilters (bool force) noexcept
    {
        (void) force;
        const bool t432 = params.tuning432;

        if (params.hpfStep > 0)
        {
            const int midi = std::clamp (kHpfMin + (params.hpfStep - 1), kHpfMin, kHpfMax);
            const double f = midiToFreq (midi, t432);
            for (auto& c : ch)
            {
                c.hpf1.setParameters (sr, f, 0.7071, 0.0, CytomicSVF::Type::HighPass);
                c.hpf2.setParameters (sr, f, 0.5412, 0.0, CytomicSVF::Type::HighPass);
            }
        }

        if (params.lpfStep > 0)
        {
            const int midi = std::clamp (kLpfMin + (params.lpfStep - 1), kLpfMin, kLpfMax);
            const double f = midiToFreq (midi, t432);
            for (auto& c : ch)
                c.lpf.setParameters (sr, f, 0.7071, 0.0, CytomicSVF::Type::LowPass);
        }

        // LF
        {
            const int midi = std::clamp (kLfMin + params.lfNoteIdx, kLfMin, kLfMax);
            const double f = midiToFreq (midi, t432);
            const auto type = params.lfBell ? CytomicSVF::Type::Peak : CytomicSVF::Type::LowShelf;
            const double q  = params.lfBell ? 1.2 : 0.7071;
            for (auto& c : ch)
                c.lf.setParameters (sr, f, q, params.lfGainDb, type);
        }

        // LMF
        {
            const int midi = std::clamp (kLmfMin + params.lmfNoteIdx, kLmfMin, kLmfMax);
            const double f = midiToFreq (midi, t432);
            for (auto& c : ch)
                c.lmf.setParameters (sr, f, params.lmfQ, params.lmfGainDb, CytomicSVF::Type::Peak);
        }

        // HMF
        {
            const int midi = std::clamp (kHmfMin + params.hmfNoteIdx, kHmfMin, kHmfMax);
            const double f = midiToFreq (midi, t432);
            for (auto& c : ch)
                c.hmf.setParameters (sr, f, params.hmfQ, params.hmfGainDb, CytomicSVF::Type::Peak);
        }

        // HF
        {
            const int midi = std::clamp (kHfMin + params.hfNoteIdx, kHfMin, kHfMax);
            const double f = midiToFreq (midi, t432);
            const auto type = params.hfBell ? CytomicSVF::Type::Peak : CytomicSVF::Type::HighShelf;
            const double q  = params.hfBell ? 1.2 : 0.7071;
            for (auto& c : ch)
                c.hf.setParameters (sr, f, q, params.hfGainDb, type);
        }
    }

    double sr = 44100.0;
    Params params{};
    std::array<ChannelFilters, 2> ch{};
};
} // namespace dsp
