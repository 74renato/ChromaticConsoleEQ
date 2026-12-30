#pragma once
// ============================================================================
//  AnalogCommon.h - utility DSP condivise A1/A2 (Core, C++17 puro, zero JUCE)
//  Zero allocazioni: delay line a capacita' fissa, tutto preallocato.
// ============================================================================
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace pdan
{
constexpr float kPi     = 3.14159265358979323846f;
constexpr float kDenorm = 1.0e-20f;

inline float clampf(float v, float lo, float hi) noexcept { return v < lo ? lo : (v > hi ? hi : v); }

inline float fastSin(float x) noexcept
{
    // Approssimazione polinomiale di Taylor al 7° ordine
    x = x - 6.2831853f * std::floor((x + 3.14159265f) * 0.15915494f);
    const float x2 = x * x;
    return x * (1.0f - x2 * (0.16666667f - x2 * (0.008333333f - x2 * 0.0001984127f)));
}
inline float clamp01 (float v) noexcept { return clampf (v, 0.0f, 1.0f); }
inline float flush (float v) noexcept { return std::fabs (v) < 1.0e-15f ? 0.0f : v; }

inline float tauG (float seconds, float sr) noexcept
{ return std::exp (-1.0f / (std::max (seconds, 1.0e-5f) * sr)); }
inline float lpA (float hz, float sr) noexcept
{ return 1.0f - std::exp (-2.0f * kPi * clampf (hz, 0.1f, sr * 0.49f) / sr); }
inline float hpG (float hz, float sr) noexcept
{ return std::exp (-2.0f * kPi * clampf (hz, 0.1f, sr * 0.49f) / sr); }

struct OnePoleLP
{
    float z = 0, a = 0.1f;
    void set (float hz, float sr) { a = lpA (hz, sr); }
    float process (float x) { z = flush (z + a * (x - z)); return z; }
    void reset() { z = 0; }
};

struct OnePoleHP
{
    float z = 0, x1 = 0, g = 0.99f;
    void set (float hz, float sr) { g = hpG (hz, sr); }
    float process (float x) { const float y = g * (z + x - x1); z = flush (y); x1 = x; return y; }
    void reset() { z = x1 = 0; }
};

/** Smoothing one-pole 2-5 ms sulle destinazioni (requisito di progetto). */
struct Smoother
{
    float cur = 0, target = 0, k = 0.01f;
    void prepare (float sr, float ms = 3.0f) { k = 1.0f - tauG (ms * 0.001f, sr); }
    void set (float t) { target = t; }
    void snap() { cur = target; }
    float next() { cur += k * (target - cur); return cur; }
};

/** Inviluppo di picco attack/release (detector locale per voce). */
struct FastEnv
{
    float env = 0, gA = 0, gR = 0;
    void prepare (float sr, float atk, float rel) { gA = tauG (atk, sr); gR = tauG (rel, sr); }
    float process (float x)
    {
        const float a = std::fabs (x);
        env = a > env ? env + (1.0f - gA) * (a - env) : env + (1.0f - gR) * (a - env);
        return env;
    }
    void reset() { env = 0; }
};

/** Biquad RBJ (head bump / shelf / all-pass di A2). Forma diretta II trasposta. */
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    float process (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void peaking (float sr, float f0, float q, float gainDb)
    {
        const float A = std::pow (10.0f, gainDb / 40.0f);
        const float w = 2.0f * kPi * clampf (f0, 1.0f, sr * 0.49f) / sr;
        const float al = std::sin (w) / (2.0f * q), cw = std::cos (w);
        const float a0 = 1.0f + al / A;
        b0 = (1.0f + al * A) / a0; b1 = -2.0f * cw / a0; b2 = (1.0f - al * A) / a0;
        a1 = b1;                   a2 = (1.0f - al / A) / a0;
    }
    void lowShelf (float sr, float f0, float q, float gainDb)
    {
        const float A = std::pow (10.0f, gainDb / 40.0f);
        const float w = 2.0f * kPi * clampf (f0, 1.0f, sr * 0.49f) / sr;
        const float cw = std::cos (w), sw = std::sin (w);
        const float al = sw * 0.5f * std::sqrt ((A + 1.0f / A) * (1.0f / q - 1.0f) + 2.0f);
        const float sA = 2.0f * std::sqrt (A) * al;
        const float a0 = (A + 1.0f) + (A - 1.0f) * cw + sA;
        b0 = A * ((A + 1.0f) - (A - 1.0f) * cw + sA) / a0;
        b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cw) / a0;
        b2 = A * ((A + 1.0f) - (A - 1.0f) * cw - sA) / a0;
        a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cw) / a0;
        a2 = ((A + 1.0f) + (A - 1.0f) * cw - sA) / a0;
    }
    void allPass (float sr, float f0, float q)
    {
        const float w = 2.0f * kPi * clampf (f0, 1.0f, sr * 0.49f) / sr;
        const float al = std::sin (w) / (2.0f * q), cw = std::cos (w);
        const float a0 = 1.0f + al;
        b0 = (1.0f - al) / a0; b1 = -2.0f * cw / a0; b2 = 1.0f;
        a1 = b1;               a2 = b0;
    }
};

/** Delay frazionario Hermite 3° ordine, capacita' fissa (wow/flutter, timing). */
template <int Capacity>
struct FracDelay
{
    std::array<float, Capacity> buf{};
    int w = 0;
    void reset() { buf.fill (0.0f); w = 0; }
    void push (float x) { buf[w] = x; w = (w + 1) % Capacity; }
    float read (float delaySamples) const
    {
        const float d = clampf (delaySamples, 1.0f, (float) Capacity - 3.0f);
        const int i1 = (int) d;
        const float f = d - (float) i1;
        auto at = [&] (int back)
        {
            int idx = w - 1 - back;
            idx %= Capacity;
            if (idx < 0) idx += Capacity;
            return buf[idx];
        };
        const float y0 = at (i1 - 1), y1 = at (i1), y2 = at (i1 + 1), y3 = at (i1 + 2);
        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + c0;
    }
};

/** Hash deterministico -> [-1,1]: tolerance meccanica per indice voce. */
inline float hashSigned (uint32_t seed) noexcept
{
    uint32_t x = seed * 747796405u + 2891336453u;
    x = ((x >> ((x >> 28) + 4)) ^ x) * 277803737u;
    x = (x >> 22) ^ x;
    return (float) (x & 0xFFFFFFu) / 8388607.5f - 1.0f;
}

struct Rng
{
    uint32_t s = 123456789u;
    float next()
    {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return (float) (s & 0xFFFFFFu) / 8388607.5f - 1.0f;
    }
};

/** Saturatore tanh con antiderivata (ADAA 1° ordine): aliasing ridotto senza OS. */
struct AdaaTanh
{
    float x1 = 0, F1 = 0;
    static float antideriv (float x) { return std::log (std::cosh (clampf (x, -20.0f, 20.0f))); }
    float process (float x)
    {
        x = clampf (x, -20.0f, 20.0f);
        const float F = antideriv (x);
        const float d = x - x1;
        const float y = std::fabs (d) < 1.0e-6f
            ? 0.5f * (std::tanh (x) + std::tanh (x1))
            : (F - F1) / d;
        x1 = x; F1 = F;
        return y;
    }
    void reset() { x1 = 0; F1 = antideriv (0.0f); }
};
} // namespace pdan