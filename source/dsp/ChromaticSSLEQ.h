#pragma once
// ============================================================================
//  ChromaticSSLEQ.h — EQ stile console (4 bande + HP/LP continui)
//  Topologia: Cytomic SVF 64-bit (double) lineare e trasparente (stile ZL EQ)
//  Bande quantizzate sulla scala cromatica C1..C8 (432 Hz / 440 Hz)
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

// Filtro HP/LP "da synth": lineare, 12/24 dB/oct, risonanza morbida, sweep senza scalini.
// A risonanza 0 la risposta e' Butterworth; in 24 dB la risonanza agisce su una sola cella.
class SweepFilter
{
public:
    static constexpr double kMinHz = 20.0, kMaxHz = 20000.0;

    void prepare (double sampleRate) noexcept
    {
        sr = sampleRate;
        smooth = 1.0 - std::exp (-kInterval / (0.005 * sr));   // ~5 ms su cutoff e risonanza
        fade   = 1.0 / (0.010 * sr);                           // ~10 ms per on/off e cambio pendenza
        snapped = false;
        reset();
    }

    void reset() noexcept
    {
        for (auto& c : ch) c = {};
        counter = 0;
    }

    void set (bool highPass, double freqHz, double resonance, bool steep) noexcept
    {
        hp = highPass;
        targetPitch = std::log2 (std::clamp (freqHz, kMinHz, kMaxHz));
        targetRes   = std::clamp (resonance, 0.0, 1.0);
        targetSteep = steep ? 1.0 : 0.0;
        targetMix   = (hp ? freqHz > kMinHz * 1.005 : freqHz < kMaxHz * 0.995) ? 1.0 : 0.0;   // estremo = spento

        if (! snapped)
        {
            pitch = targetPitch; res = targetRes; steepMix = targetSteep; mix = targetMix;
            update();
            snapped = true;
        }
    }

    bool isActive() const noexcept { return targetMix > 0.0; }
    bool isIdle()   const noexcept { return mix <= 0.0 && targetMix <= 0.0; }

    // Un campione stereo
    void process (double& l, double& r) noexcept
    {
        if (isIdle())
        {
            pitch = targetPitch; res = targetRes;
            return;
        }
        if (counter == 0)
        {
            pitch += smooth * (targetPitch - pitch);
            res   += smooth * (targetRes - res);
            update();
        }
        counter = (counter + 1) % kInterval;
        mix      = approach (mix, targetMix);
        steepMix = approach (steepMix, targetSteep);

        double* io[2] = { &l, &r };
        for (int i = 0; i < 2; ++i)
        {
            auto& c = ch[static_cast<size_t> (i)];
            const double x = *io[i];
            const double y12 = tick (c.s12, c12, x);
            const double y24 = tick (c.s24b, c24b, tick (c.s24a, c24a, x));
            const double y = (y12 + steepMix * (y24 - y12)) * makeup;
            *io[i] = x + mix * (y - x);
        }

        if (mix <= 0.0)
            reset();
    }

private:
    static constexpr int kInterval = 8;
    struct State { double ic1 = 0.0, ic2 = 0.0; };
    struct Coeffs { double a1 = 0.0, a2 = 0.0, a3 = 0.0, k = 1.0; };
    struct Channel { State s12, s24a, s24b; };

    double approach (double value, double target) const noexcept
    {
        return value < target ? std::min (value + fade, target) : std::max (value - fade, target);
    }

    static Coeffs make (double g, double q) noexcept
    {
        Coeffs c;
        c.k = 1.0 / q;
        c.a1 = 1.0 / (1.0 + g * (g + c.k));
        c.a2 = g * c.a1;
        c.a3 = g * c.a2;
        return c;
    }

    void update() noexcept
    {
        const double f = std::min (std::pow (2.0, pitch), sr * 0.49);
        const double g = std::tan (3.14159265358979323846 * f / sr);
        // Curva esponenziale del Q: progressiva, picco massimo circa +13 dB, nessuna autoscillazione
        c12  = make (g, 0.7071 * std::pow (4.5 / 0.7071, res));
        c24a = make (g, 0.5412);
        c24b = make (g, 1.3066 * std::pow (8.0 / 1.3066, res));
        makeup = std::pow (10.0, -4.0 * res / 20.0);          // fino a -4 dB per non sovraccaricare A2 e V76
    }

    double tick (State& s, const Coeffs& c, double v0) const noexcept
    {
        const double v3 = v0 - s.ic2;
        const double v1 = c.a1 * s.ic1 + c.a2 * v3;
        const double v2 = s.ic2 + c.a2 * s.ic1 + c.a3 * v3;
        s.ic1 = 2.0 * v1 - s.ic1;
        s.ic2 = 2.0 * v2 - s.ic2;
        return hp ? v0 - c.k * v1 - v2 : v2;
    }

    double sr = 44100.0, smooth = 0.1, fade = 0.01;
    double pitch = 10.0, targetPitch = 10.0, res = 0.0, targetRes = 0.0;
    double steepMix = 0.0, targetSteep = 0.0, mix = 0.0, targetMix = 0.0, makeup = 1.0;
    bool hp = true, snapped = false;
    int counter = 0;
    Coeffs c12, c24a, c24b;
    std::array<Channel, 2> ch{};
};

class ChromaticSSLEQ
{
public:
    // Indici note MIDI: C1 = 24, C8 = 108 (85 semitoni totali)
    static constexpr int kMinMidi = 24;  // C1
    static constexpr int kMaxMidi = 108; // C8

    // Range cromatici per banda (indici MIDI)
    static constexpr int kLfMin  = 24, kLfMax  = 55;  // C1 .. G3
    static constexpr int kLmfMin = 43, kLmfMax = 79;  // G2 .. G5
    static constexpr int kHmfMin = 67, kHmfMax = 103; // G4 .. G7
    static constexpr int kHfMin  = 72, kHfMax  = 108; // C5 .. C8

    struct Params
    {
        bool  bypass     = false;
        bool  tuning432  = false; // false = 440 Hz, true = 432 Hz

        // Filtri continui (HPF spento a 20 Hz, LPF spento a 20 kHz)
        float hpfHz = 20.0f, lpfHz = 20000.0f;
        float hpfRes = 0.0f, lpfRes = 0.0f;          // 0..1
        bool  hpfSteep = true, lpfSteep = false;     // false = 12 dB/oct, true = 24 dB/oct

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
        hpf.prepare (sr);
        lpf.prepare (sr);
        reset();
        updateFilters (true);
    }

    void reset() noexcept
    {
        for (auto& c : ch)
        {
            c.lf.reset(); c.lmf.reset(); c.hmf.reset(); c.hf.reset();
        }
        hpf.reset();
        lpf.reset();
    }

    bool filtersActive() const noexcept { return hpf.isActive() || lpf.isActive(); }

    void setParams (const Params& p) noexcept
    {
        params = p;
        updateFilters (false);
    }

    void process (float* left, float* right, int numSamples) noexcept
    {
        if (left == nullptr || right == nullptr || numSamples <= 0)
            return;
        // EQ BYPASS esclude solo le bande: i filtri hanno il proprio stato Off
        if (params.bypass && hpf.isIdle() && lpf.isIdle())
            return;

        for (int i = 0; i < numSamples; ++i)
        {
            double l = static_cast<double> (left[i]);
            double r = static_cast<double> (right[i]);

            hpf.process (l, r);
            lpf.process (l, r);

            if (params.bypass)
            {
                left[i]  = static_cast<float> (l);
                right[i] = static_cast<float> (r);
                continue;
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
        CytomicSVF lf, lmf, hmf, hf;
    };

    void updateFilters (bool force) noexcept
    {
        (void) force;
        const bool t432 = params.tuning432;

        hpf.set (true,  params.hpfHz, params.hpfRes, params.hpfSteep);
        lpf.set (false, params.lpfHz, params.lpfRes, params.lpfSteep);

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
    SweepFilter hpf, lpf;
    std::array<ChannelFilters, 2> ch{};
};
} // namespace dsp
