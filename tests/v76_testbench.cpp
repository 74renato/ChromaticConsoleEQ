// =============================================================================
//  v76_testbench.cpp — Banco di misura offline per V76Stage. Nessun JUCE.
//
//  Build:
//    g++ -O2 -std=c++17 v76_testbench.cpp -o v76test
//    clang++ -O2 -std=c++17 v76_testbench.cpp -o v76test
//    cl /O2 /std:c++17 /EHsc v76_testbench.cpp
//
//  Run: ./v76test        (scrive alcuni WAV nella cartella corrente)
// =============================================================================
#include "V76TubeStage.h"

#include <vector>
#include <string>
#include <cstdio>
#include <cstdint>
#include <chrono>
#include <fstream>
#include <limits>

static constexpr double PI = 3.14159265358979323846;
static int gPass = 0, gFail = 0;

static void check(bool ok, const char* name, const char* fmt = nullptr, double v = 0.0)
{
    if (ok) ++gPass; else ++gFail;
    std::printf("[%s] %-46s", ok ? "PASS" : "FAIL", name);
    if (fmt) std::printf(fmt, v);
    std::printf("\n");
}

// -----------------------------------------------------------------------------
//  FFT radix-2 iterativa, twiddle precalcolati (nessuna deriva di ricorrenza)
// -----------------------------------------------------------------------------
struct FFT
{
    size_t n; std::vector<double> cs, sn;
    explicit FFT(size_t n_) : n(n_), cs(n_ / 2), sn(n_ / 2)
    {
        for (size_t k = 0; k < n / 2; ++k)
        { cs[k] = std::cos(-2.0 * PI * k / n); sn[k] = std::sin(-2.0 * PI * k / n); }
    }
    void run(std::vector<double>& re, std::vector<double>& im) const
    {
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const size_t step = n / len, half = len >> 1;
            for (size_t i = 0; i < n; i += len)
                for (size_t k = 0; k < half; ++k)
                {
                    const double wr = cs[k * step], wi = sn[k * step];
                    const size_t a = i + k, b = a + half;
                    const double vr = re[b] * wr - im[b] * wi;
                    const double vi = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - vr; im[b] = im[a] - vi;
                    re[a] += vr;        im[a] += vi;
                }
        }
    }
};

static std::vector<double> mag(const std::vector<double>& x)
{
    const size_t n = x.size();
    std::vector<double> re(x), im(n, 0.0);
    FFT(n).run(re, im);
    std::vector<double> m(n / 2 + 1);
    for (size_t k = 0; k <= n / 2; ++k) m[k] = std::hypot(re[k], im[k]);
    return m;
}

// Ampiezza di un seno bin-centered: A = 2|X[k]|/N
static double binAmp(const std::vector<double>& m, size_t k, size_t n)
{ return 2.0 * m[k] / static_cast<double>(n); }

static double dbfs(double a) { return 20.0 * std::log10(std::max(a, 1.0e-300)); }

// Rumore totale escludendo i bin segnalati (Parseval, solo meta' spettro)
static double noiseDbfs(const std::vector<double>& m, const std::vector<bool>& excl)
{
    const size_t n = (m.size() - 1) * 2;
    double acc = 0.0;
    for (size_t k = 1; k < m.size() - 1; ++k)
        if (k >= excl.size() || !excl[k]) acc += m[k] * m[k];
    return dbfs(std::sqrt(2.0 * acc) / static_cast<double>(n));
}

// -----------------------------------------------------------------------------
//  WAV float32 (format 3)
// -----------------------------------------------------------------------------
static void writeWav(const std::string& path, const std::vector<float>& d, int fs)
{
    auto le32 = [](uint32_t v) { char b[4]; for (int i = 0; i < 4; ++i) b[i] = char((v >> (8 * i)) & 0xFF); return std::string(b, 4); };
    auto le16 = [](uint16_t v) { char b[2]; for (int i = 0; i < 2; ++i) b[i] = char((v >> (8 * i)) & 0xFF); return std::string(b, 2); };
    const uint32_t bytes = uint32_t(d.size() * 4);
    std::string s = "RIFF" + le32(36 + 2 + bytes) + "WAVEfmt " + le32(18)
                  + le16(3) + le16(1) + le32(uint32_t(fs)) + le32(uint32_t(fs * 4))
                  + le16(4) + le16(32) + le16(0) + "data" + le32(bytes);
    std::ofstream f(path, std::ios::binary);
    f.write(s.data(), std::streamsize(s.size()));
    f.write(reinterpret_cast<const char*>(d.data()), std::streamsize(bytes));
}

// -----------------------------------------------------------------------------
//  Stimoli
// -----------------------------------------------------------------------------
static std::vector<double> sine(size_t n, double fs, double f, double amp, double warm = 0.25)
{
    const size_t nw = size_t(warm * fs);
    std::vector<double> v(n + nw);
    for (size_t i = 0; i < v.size(); ++i) v[i] = amp * std::sin(2.0 * PI * f * i / fs);
    return std::vector<double>(v.begin() + nw, v.end());
}

// Processa con warm-up (gli HPF a 6/20/28 Hz hanno code lunghe)
static std::vector<double> run(tube::V76Stage& st, const std::vector<double>& in, double warmSec = 1.0)
{
    const size_t nw = size_t(warmSec * 44100.0);
    std::vector<double> out(in.size());
    for (size_t i = 0; i < nw; ++i) st.processSample(0.0f);
    for (size_t i = 0; i < in.size(); ++i) out[i] = st.processSample(float(in[i]));
    return out;
}

// =============================================================================
//  TEST 1 — Statica della curva: monotonia, continuita' C2, antiderivata
// =============================================================================
static void testCurve()
{
    std::printf("\n--- CURVA VALVOLARE ---\n");
    tube::V76Stage st;
    double worstDrop = 0.0, worstSlope = 1e9, worstJump = 0.0, worstF = 0.0;

    for (int ai = 0; ai <= 10; ++ai)
        for (int ci = 0; ci <= 10; ++ci)
        {
            st.rebuildCurvesForTest(ai / 10.0, ci / 10.0);
            const bool doIntegral = (ai % 5 == 0) && (ci % 5 == 0);

            for (int which = 0; which < 2; ++which)
            {
                const auto& c = which ? st.getCurve2() : st.getCurve1();

                double prev = c.f(-12.0);
                for (int i = 1; i <= 24000; ++i)
                {
                    const double x = -12.0 + 24.0 * i / 24000.0;
                    const double v = c.f(x);
                    // Non-decrescenza su TUTTO il dominio (gli asintoti sono piatti).
                    worstDrop = std::min(worstDrop, v - prev);
                    // Pendenza strettamente positiva solo nella zona di lavoro.
                    if (std::abs(x) <= 0.5)
                        worstSlope = std::min(worstSlope, (v - prev) / 0.001);
                    prev = v;
                }
                // I ginocchi veri, letti dalla curva: con kCurveScale i valori
                // hardcoded non cadrebbero piu' sui punti di giunzione.
                for (double k : { c.kneeNeg(), c.kneePos() })
                {
                    const double e = 1e-7;
                    worstJump = std::max(worstJump, std::abs(c.f(k + e) - c.f(k - e)));
                }

                if (!doIntegral) continue;
                for (int t = 0; t < 60; ++t)
                {
                    const double a = -6.0 + 12.0 * (t / 60.0);
                    const double b = a + 0.05 + 0.9 * ((t * 37) % 100) / 100.0;
                    const int NS = 4000;
                    const double hh = (b - a) / NS;
                    double acc = c.f(a) + c.f(b);
                    for (int i = 1; i < NS; ++i) acc += c.f(a + i * hh) * ((i % 2) ? 4.0 : 2.0);
                    acc *= hh / 3.0;
                    worstF = std::max(worstF, std::abs(acc - (c.F(b) - c.F(a))));
                }
            }
        }
    st.rebuildCurvesForTest(0.5, 0.5);
    check(worstDrop > -1e-12, "non-decrescenza su tutto il dominio", " max drop %.2e", worstDrop);
    check(worstSlope > 0.10, "pendenza positiva in zona di lavoro", " min slope %.4f", worstSlope);
    check(worstJump < 1e-6, "continuita' di f ai ginocchi", " max jump %.2e", worstJump);
    check(worstF < 1e-9, "antiderivata esatta vs Simpson", " max err %.2e", worstF);

    const auto& c1 = st.getCurve1();
    std::printf("       headroom stadio 1: floor %.4f  ceiling %.4f  ratio %.2f\n",
        c1.floor(), c1.ceiling(), std::abs(c1.floor() / c1.ceiling()));
    const double h = 1e-4;
    const double a2 = (c1.f(h) - 2.0 * c1.f(0.0) + c1.f(-h)) / (2.0 * h * h);
    const double a3 = (c1.f(2 * h) - 2.0 * c1.f(h) + 2.0 * c1.f(-h) - c1.f(-2 * h)) / (12.0 * h * h * h);
    std::printf("       Taylor: a2 %.4f  a3 %.4f  crossover HD2=HD3 a A=%.3f\n",
        a2, a3, 2.0 * std::abs(a2) / std::max(std::abs(a3), 1e-9));
    check(std::abs(c1.f(0.0)) < 1e-12, "g(0) = 0");
    const double e = 1e-5;
    check(std::abs((c1.f(e) - c1.f(-e)) / (2 * e) - 1.0) < 1e-5, "g'(0) = 1 (gain unitario)");
}

// =============================================================================
//  TEST 2 — ADAA: continuita' alla soglia e noise floor
// =============================================================================
static void testADAA()
{
    std::printf("\n--- ADAA DOUBLE ---\n");
    tube::V76Stage st; st.prepare(44100.0);
    st.setDrive(0.0f); st.setInputGainDb(0.0f); st.setAutoGain(false);
    const auto& c = st.getCurve1();

    // L'ADAA1 e' una media a 2 tap: il residuo rispetto a f(x) vale ~ -f'(x)*d/2.
    // Attraversando la soglia d=1e-6 il residuo deve variare CONTINUAMENTE
    // (Taylor al punto medio e divided difference sono la stessa quantita').
    double worst = 0.0, prevRes = 0.0, xAcc = 0.0;
    tube::detail::ADAA1 a; a.reset();
    for (int i = 0; i < 6000; ++i)
    {
        const double step = std::pow(10.0, -8.0 + 4.0 * i / 6000.0);  // 1e-8 .. 1e-4
        xAcc += step;
        const double y = a.process(c, xAcc);
        const double res = y - c.f(xAcc);
        if (i > 0) worst = std::max(worst, std::abs(res - prevRes));
        prevRes = res;
    }
    check(worst < 1e-6, "continuita' del residuo alla soglia ADAA", " max jump %.2e", worst);

    // Noise floor con tono a -120 dBFS, A/B isteresi
    const size_t N = 65536; const double fs = 44100.0;
    const size_t k0 = size_t(std::lround(1000.0 * N / fs));
    const double f0 = k0 * fs / N;
    auto in = sine(N, fs, f0, std::pow(10.0, -120.0 / 20.0));

    auto measureNF = [&](float hyst) {
        tube::V76Stage s; s.prepare(fs);
        s.setDrive(0.0f); s.setInputGainDb(0.0f); s.setAutoGain(false);
        s.setFeedbackAmount(0.0f); s.setHysteresis(hyst);
        auto out = run(s, in, 2.0);
        auto m = mag(out);
        std::vector<bool> excl(m.size(), false);
        for (int h = 1; h <= 24; ++h) { size_t k = size_t(h) * k0; if (k < excl.size()) excl[k] = true; }
        excl[0] = true;
        return noiseDbfs(m, excl);
        };

    const double nf0 = measureNF(0.0f);
    const double nf1 = measureNF(1.0f);
    std::printf("       noise floor A/B: hyst 0 %.1f dBFS | hyst 1 %.1f dBFS\n", nf0, nf1);
    check(nf1 < -140.0, "noise floor < -140 dBFS (tono -120 dBFS)", " %.1f dBFS", nf1);
    check(nf1 - nf0 < 6.0, "isteresi non degrada il noise floor > 6 dB", " delta %.1f dB", nf1 - nf0);
}

// =============================================================================
//  TEST 3 — P0: gain staging (il rail non deve essere raggiunto a nominale)
// =============================================================================
static void testGainStaging()
{
    std::printf("\n--- P0 GAIN STAGING (drive 0.3, gain 0 dB, autoGain off) ---\n");
    const double fs = 44100.0; const size_t N = 32768;
    std::printf("       %-10s %-12s %-12s %-10s\n", "in dBFS", "out peak+", "out peak-", "gain dB");
    double nominalPeak = 0.0;
    for (double inDb : { -40.0, -24.0, -12.0, -6.0, -3.0, 0.0 })
    {
        tube::V76Stage st; st.prepare(fs);
        st.setDrive(0.3f); st.setInputGainDb(0.0f); st.setAutoGain(false);
        const double A = std::pow(10.0, inDb / 20.0);
        const size_t k0 = size_t(std::lround(997.0 * N / fs));
        auto in = sine(N, fs, k0 * fs / N, A);
        auto out = run(st, in, 2.0);
        double pk = -1e9, nk = 1e9, rms = 0.0;
        for (double v : out) { pk = std::max(pk, v); nk = std::min(nk, v); rms += v * v; }
        rms = std::sqrt(rms / out.size());
        const double g = dbfs(rms / (A / std::sqrt(2.0)));
        std::printf("       %-10.1f %-12.5f %-12.5f %-10.2f\n", inDb, pk, nk, g);
        if (inDb == -12.0) nominalPeak = pk;
    }
    check(nominalPeak < 0.80, "trasformatore NON in rail a livello nominale", " peak %.4f", nominalPeak);

    // Due criteri distinti: guadagno di piccolo segnale (deve essere unitario)
    // e compressione a livello nominale (deve essere contenuta ma non nulla).
    tube::V76Stage st; st.prepare(fs);
    st.setDrive(0.0f); st.setInputGainDb(0.0f); st.setAutoGain(false);
    const size_t k0 = size_t(std::lround(997.0 * N / fs));
    const double fTest = k0 * fs / N;
    double gainSmall = 0.0, gainNom = 0.0;
    for (int pass = 0; pass < 2; ++pass)
    {
        const double A = std::pow(10.0, (pass == 0 ? -40.0 : -6.0) / 20.0);
        st.reset();
        auto out = run(st, sine(N, fs, fTest, A), 2.0);
        double rms = 0.0; for (double v : out) rms += v * v;
        const double g = dbfs(std::sqrt(rms / out.size()) / (A / std::sqrt(2.0)));
        if (pass == 0) gainSmall = g; else gainNom = g;
    }
    std::printf("       drive 0: gain @-40dBFS %.3f dB | gain @-6dBFS %.3f dB\n", gainSmall, gainNom);
    check(std::abs(gainSmall) < 0.25, "drive 0: guadagno piccolo segnale unitario", " %.3f dB", gainSmall);
    check(std::abs(gainNom) < 1.00, "drive 0: compressione a -6 dBFS contenuta", " %.3f dB", gainNom);
}

// =============================================================================
//  TEST 4 — Spettro: armoniche pari e aliasing ADAA vs waveshaper
// =============================================================================
static void testSpectrum()
{
    std::printf("\n--- SPETTRO ---\n");
    const double fs = 44100.0; const size_t N = 65536;

    struct HDCase { double drive; double amp; int mode; };
    // mode: 0 = report, 1 = check HD2>HD3, 2 = check THD bassa (voicing B)
    const HDCase cases[] = {
        { 0.00, 0.30, 0 },{ 0.15, 0.30, 0 },{ 0.30, 0.30, 2 },
        { 0.50, 0.30, 1 },{ 0.70, 0.50, 0 },{ 1.00, 0.50, 0 }
    };
    for (const auto& tc : cases)
    {
        tube::V76Stage st; st.prepare(fs);
        st.setDrive(float(tc.drive)); st.setInputGainDb(0.0f); st.setAutoGain(false);
        const size_t k0 = size_t(std::lround(1000.0 * N / fs));
        auto out = run(st, sine(N, fs, k0 * fs / N, tc.amp), 2.0);
        auto m = mag(out);
        const double a1 = binAmp(m, k0, N);
        double thd = 0.0;
        for (int h = 2; h <= 20; ++h) { double a = binAmp(m, size_t(h) * k0, N); thd += a * a; }
        const double thdPct = 100.0 * std::sqrt(thd) / a1;
        const double h2 = dbfs(binAmp(m, 2 * k0, N) / a1);
        const double h3 = dbfs(binAmp(m, 3 * k0, N) / a1);
        std::printf("       drive %.2f @ %.2f : HD2 %7.1f dBc  HD3 %7.1f dBc  THD %6.2f%%\n",
            tc.drive, tc.amp, h2, h3, thdPct);
        if (tc.mode == 1)
            check(h2 > h3 + 3.0, "HD2 dominante su HD3 (asimmetria)", " delta %.1f dB", h2 - h3);
        if (tc.mode == 2)
            check(thdPct < 1.50, "drive 0.30: THD sotto 1.5% (voicing B)", " %.2f%%", thdPct);
    }

    // Aliasing: tono NON coerente, finestra Blackman-Harris. I prodotti aliased
    // cadono fuori dai bin armonici; con ADAA off si misura il riferimento.
    const double f0 = 5003.0, amp = 0.85;
    auto in = sine(N, fs, f0, amp);
    std::vector<double> win(N);
    for (size_t i = 0; i < N; ++i)
    {
        const double t = 2.0 * PI * i / (N - 1);
        win[i] = 0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2 * t) - 0.01168 * std::cos(3 * t);
    }
    double res[2] = { 0.0, 0.0 };
    for (int mode = 0; mode < 2; ++mode)
    {
        tube::V76Stage st; st.prepare(fs);
        st.setDrive(1.0f); st.setInputGainDb(0.0f); st.setAutoGain(false);
        st.setADAADisabled(mode == 1);
        auto out = run(st, in, 2.0);
        std::vector<double> w(N);
        double wsum = 0.0;
        for (size_t i = 0; i < N; ++i) { w[i] = out[i] * win[i]; wsum += win[i]; }
        auto m = mag(w);
        for (auto& v : m) v *= 2.0 / wsum;   // normalizza ampiezza alla finestra
        std::vector<bool> excl(m.size(), false);
        for (int h = 1; h <= 4; ++h)
        {
            const double fh = h * f0;
            if (fh >= fs * 0.5) break;
            const size_t k = size_t(std::lround(fh * N / fs));
            for (int d = -5; d <= 5; ++d)
            { long kk = long(k) + d; if (kk >= 0 && kk < long(excl.size())) excl[size_t(kk)] = true; }
        }
        excl[0] = excl[1] = excl[2] = true;
        res[mode] = noiseDbfs(m, excl);
    }
    std::printf("       residuo non-armonico: ADAA on %.1f dBFS | ADAA off %.1f dBFS\n", res[0], res[1]);
    check(res[0] < res[1] - 12.0, "ADAA riduce l'aliasing di >= 12 dB", " delta %.1f dB", res[1] - res[0]);
}

// =============================================================================
//  TEST 5 — Invarianza rispetto a fs / oversampling
// =============================================================================
static void testFsInvariance()
{
    std::printf("\n--- INVARIANZA fs ---\n");
    // Burst: misura la costante di tempo dell'inviluppo a fs diversi.
    double tauRatio = 0.0;
    double envs[2] = { 0.0, 0.0 };
    const double rates[2] = { 44100.0, 352800.0 };
    for (int r = 0; r < 2; ++r)
    {
        const double fs = rates[r];
        tube::V76Stage st; st.prepare(fs);
        st.setDrive(0.8f); st.setAutoGain(false);
        for (int i = 0; i < int(0.5 * fs); ++i) st.processSample(0.0f);
        for (int i = 0; i < int(0.10 * fs); ++i)
            st.processSample(float(0.6 * std::sin(2.0 * PI * 1000.0 * i / fs)));
        envs[r] = st.getEnvelope();
        for (int i = 0; i < int(0.022 * fs); ++i) st.processSample(0.0f);
        const double decayed = st.getEnvelope();
        tauRatio = decayed / std::max(envs[r], 1e-12);
    }
    check(std::abs(envs[0] - envs[1]) / std::max(envs[0], 1e-9) < 0.10,
          "inviluppo coerente a 44.1k e 352.8k", " rel diff %.3f",
          std::abs(envs[0] - envs[1]) / std::max(envs[0], 1e-9));
    check(std::abs(tauRatio - std::exp(-1.0)) < 0.08, "tau inviluppo = 22 ms reale", " ratio %.3f", tauRatio);
}

// =============================================================================
//  TEST 6 — Automazione (zipper) e robustezza
// =============================================================================
static void testAutomationAndRobustness()
{
    std::printf("\n--- AUTOMAZIONE / ROBUSTEZZA ---\n");
    const double fs = 44100.0;
    tube::V76Stage st; st.prepare(fs); st.setAutoGain(false);
    st.setDrive(0.0f);
    st.setInputGainDb(-12.0f);
    // Fase CONTINUA tra warm-up e sweep: nessun gradino nell'input di test.
    const double w = 2.0 * PI * 80.0 / fs;
    for (int i = 0; i < 20000; ++i) st.processSample(float(0.2 * std::sin(w * i)));
    // d2 ignora la pendenza naturale del segnale ma esalta i gradini.
    // I primi 2 campioni sono esclusi: p1/p2 non sono ancora validi.
    double maxD2 = 0.0; float p1 = 0.0f, p2 = 0.0f;
    for (int i = 0; i < 44100; ++i)
    {
        const int n = 20000 + i;
        st.setDrive(float(i) / 44100.0f);
        st.setInputGainDb(-12.0f + 24.0f * float(i) / 44100.0f);
        const float y = st.processSample(float(0.2 * std::sin(w * n)));
        if (i >= 2)
        {
            const double d2 = double(y) - 2.0 * double(p1) + double(p2);
            maxD2 = std::max(maxD2, std::abs(d2));
        }
        p2 = p1; p1 = y;
    }
    check(maxD2 < 0.006, "sweep drive/gain 1 s: nessun gradino", " max |d2| %.6f", maxD2);

    // NaN / Inf / DC / denormali
    tube::V76Stage r; r.prepare(fs);
    bool finite = true;
    const float hostile[] = { 0.0f, 1e30f, -1e30f,
        std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
        1e-30f, -1e-30f, 1.0f, -1.0f, 0.0f };
    for (int rep = 0; rep < 200; ++rep)
        for (float v : hostile) { const float y = r.processSample(v); if (!std::isfinite(y)) finite = false; }
    for (int i = 0; i < 200000; ++i) { const float y = r.processSample(1e-25f); if (!std::isfinite(y)) finite = false; }
    check(finite, "output sempre finito (NaN/Inf/denormali)");

    tube::V76Stage dc; dc.prepare(fs); dc.setDrive(0.8f);
    for (int i = 0; i < int(3.0 * fs); ++i) dc.processSample(0.5f);
    const float dcOut = dc.processSample(0.5f);
    check(std::abs(dcOut) < 0.02, "DC offset residuo su DC costante", " %.5f", double(dcOut));
}

// =============================================================================
//  TEST 7 — P3 Sag / bias shift
// =============================================================================
static void testSag()
{
    std::printf("\n--- P3 SAG / BIAS SHIFT ---\n");
    const double fs = 44100.0;
    tube::V76Stage st; st.prepare(fs);
    st.setDrive(0.8f); st.setInputGainDb(0.0f); st.setAutoGain(false); st.setSagAmount(1.0f);
    for (int i = 0; i < int(0.5 * fs); ++i) st.processSample(0.0f);
    for (int i = 0; i < int(0.10 * fs); ++i)
        st.processSample(float(0.6 * std::sin(2.0 * PI * 1000.0 * i / fs)));
    const double atk = st.getSagEnvelope();
    for (int i = 0; i < int(0.250 * fs); ++i) st.processSample(0.0f);
    const double rel = st.getSagEnvelope();
    const double ratio = rel / std::max(atk, 1e-12);
    check(atk > 0.05, "sag: attacco carica su burst", " env %.4f", atk);
    check(std::abs(ratio - std::exp(-1.0)) < 0.10, "sag: rilascio tau 250 ms", " ratio %.3f", ratio);
}

// =============================================================================
//  TEST 8 — P5 Filtri storici
// =============================================================================
static void testP5Filters()
{
    std::printf("\n--- P5 FILTRI STORICI ---\n");
    const double fs = 44100.0; const size_t N = 32768;

    auto measureLC = [&](int mode) {
        tube::V76Stage st; st.prepare(fs);
        st.setDrive(0.0f); st.setInputGainDb(0.0f); st.setAutoGain(false); st.setLowCut(mode);
        const size_t k0 = size_t(std::lround(40.0 * N / fs));
        auto out = run(st, sine(N, fs, k0 * fs / N, 0.3), 2.0);
        double rms = 0.0; for (double v : out) rms += v * v;
        return std::sqrt(rms / out.size());
        };
    const double off40 = measureLC(0);
    const double lc300 = measureLC(2);
    const double att = dbfs(lc300 / std::max(off40, 1e-12));
    check(att < -12.0, "low-cut 300 Hz attenua 40 Hz", " %.1f dB", att);

    auto measureHF = [&](float amount) {
        tube::V76Stage st; st.prepare(fs);
        st.setDrive(0.0f); st.setInputGainDb(0.0f); st.setAutoGain(false);
        st.setLowCut(0); st.setHFResonance(amount);
        const size_t k0 = size_t(std::lround(14000.0 * N / fs));
        auto out = run(st, sine(N, fs, k0 * fs / N, 0.05), 2.0);
        auto m = mag(out);
        return binAmp(m, k0, N);
        };
    const double a0 = measureHF(0.0f);
    const double a1 = measureHF(1.0f);
    const double bump = dbfs(a1 / std::max(a0, 1e-12));
    check(bump > 1.0, "risonanza HF bump a 14 kHz", " %.2f dB", bump);
}

// =============================================================================
//  WAV di ascolto
// =============================================================================
static void writeExamples()
{
    const double fs = 44100.0; const size_t N = size_t(3.0 * fs);
    for (double drive : { 0.0, 0.3, 0.7, 1.0 })
    {
        tube::V76Stage st; st.prepare(fs);
        st.setDrive(float(drive)); st.setInputGainDb(0.0f);
        std::vector<float> out(N);
        for (size_t i = 0; i < N; ++i)
        {
            const double t = double(i) / fs;
            const double envl = (t < 1.0) ? 0.05 : (t < 2.0 ? 0.5 : 0.95);
            out[i] = st.processSample(float(envl * std::sin(2.0 * PI * 220.0 * t)));
        }
        char name[128];
        std::snprintf(name, sizeof(name), "v76_drive_%02d.wav", int(drive * 10));
        writeWav(name, out, int(fs));
    }
    std::printf("\nScritti: v76_drive_00/03/07/10.wav (220 Hz, livelli 0.05/0.5/0.95)\n");
}

// =============================================================================
//  TEST 9 — CPU
// =============================================================================
static void testCpu()
{
    std::printf("\n--- CPU ---\n");
    const int N = 4000000;
    tube::V76Stage st; st.prepare(44100.0); st.setDrive(0.6f);
    std::vector<float> buf(1024);
    for (int i = 0; i < 1024; ++i) buf[size_t(i)] = static_cast<float>(0.3 * std::sin(0.05 * i));
    const auto t0 = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < N; ++i) { st.processSample(buf[size_t(i) & 1023]); }
    const auto t1 = std::chrono::high_resolution_clock::now();
    const double ns = std::chrono::duration<double, std::nano>(t1 - t0).count() / N;
    std::printf("       %.1f ns/sample  (%.2f%% CPU @ 44.1 kHz mono)\n", ns, ns * 44100.0 / 1e7);
#if defined(_DEBUG) || !defined(NDEBUG)
    std::printf("       [DEBUG: budget rilassato. Misura valida solo in Release]\n");
    const double budget = 3000.0;
#else
    const double budget = 280.0;
#endif
    check(ns < budget, "costo per campione entro budget", " %.1f ns", ns);
}

// =============================================================================
//  TEST 10 — P5 NFB / stabilità
// =============================================================================
// =============================================================================

// =============================================================================
//  TEST 11 — P4 Bouc-Wen / isteresi
// =============================================================================
static void testP4()
{
    std::printf("\n--- P4 BOUC-WEN / ISTERESI ---\n");
    const double fs = 44100.0; const size_t N = 32768;

    auto rmsOf = [&](float amount, double freq, double amp) {
        tube::V76Stage st; st.prepare(fs);
        st.setDrive(0.0f); st.setInputGainDb(0.0f); st.setAutoGain(false);
        st.setFeedbackAmount(0.0f); st.setHysteresis(amount);
        const size_t k0 = size_t(std::lround(freq * N / fs));
        auto out = run(st, sine(N, fs, k0 * fs / N, amp), 2.0);
        double s = 0.0; for (double v : out) s += v * v;
        return std::sqrt(s / out.size());
        };

    const double r0 = rmsOf(0.0f, 60.0, 0.02);
    const double r1 = rmsOf(1.0f, 60.0, 0.02);
    const double dg = dbfs(r1 / std::max(r0, 1e-12));
    check(std::abs(dg) < 0.50, "Bouc-Wen: guadagno piccolo segnale preservato", " %.3f dB", dg);

    const double b0 = rmsOf(0.0f, 60.0, 0.60);
    const double b1 = rmsOf(1.0f, 60.0, 0.60);
    const double dl = dbfs(b1 / std::max(b0, 1e-12));
    check(std::abs(dl) > 0.15, "Bouc-Wen: il ciclo apre a livello alto", " delta %.3f dB", dl);

    tube::V76Stage st; st.prepare(fs);
    st.setDrive(0.8f); st.setHysteresis(1.0f); st.setAutoGain(false);
    for (int i = 0; i < int(0.307 * fs); ++i)
        st.processSample(float(0.6 * std::sin(2.0 * PI * 60.0 * i / fs)));
    const double rem = std::abs(st.getHysteresisState());
    for (int i = 0; i < int(3.0 * fs); ++i) st.processSample(0.0f);
    const double remAfter = std::abs(st.getHysteresisState());
    check(rem > 1e-4 && remAfter < rem * 0.25,
        "Bouc-Wen: remanenza presente e decade", " ratio %.4f", remAfter / std::max(rem, 1e-12));

    tube::V76Stage h; h.prepare(fs);
    h.setDrive(1.0f); h.setHysteresis(1.0f); h.setAutoGain(false);
    bool ok = true; double pk = 0.0;
    for (int i = 0; i < int(fs); ++i)
    {
        float in = (i == 0) ? 2.0f : float(0.9 * std::sin(2.0 * PI * 35.0 * i / fs));
        if ((i % 3000) == 0) in += 1.5f;
        const float y = h.processSample(in);
        if (!std::isfinite(y)) ok = false;
        pk = std::max(pk, double(std::abs(y)));
    }
    check(ok && pk < 8.0, "Bouc-Wen: stabile su transienti estremi", " peak %.3f", pk);
}

static void testNFB()
{
    std::printf("\n--- P5 NFB / STABILITA ---\n");
    const double fs = 44100.0;

    tube::V76Stage st; st.prepare(fs);
    st.setDrive(1.0f); st.setInputGainDb(-12.0f); st.setFeedbackAmount(1.0f); st.setAutoGain(false);
    bool finite = true; double maxAbs = 0.0, tail = 0.0; int tailN = 0;
    for (int i = 0; i < int(fs); ++i)
    {
        const float y = st.processSample(i == 0 ? 1.0f : 0.0f);
        if (!std::isfinite(y)) finite = false;
        maxAbs = std::max(maxAbs, double(std::abs(y)));
        if (i > int(fs) - 1000) { tail += double(y) * double(y); ++tailN; }
    }
    tail = std::sqrt(tail / std::max(tailN, 1));
    check(finite && maxAbs < 8.0 && tail < 1e-3,
        "NFB: impulso stabile, coda smorzata", " tail %.2e", tail);

    tube::V76Stage sw; sw.prepare(fs); sw.setAutoGain(false); sw.setFeedbackAmount(1.0f);
    bool ok = true; double maxOut = 0.0;
    for (int i = 0; i < int(2.0 * fs); ++i)
    {
        sw.setInputGainDb(-12.0f + 24.0f * (float(i) / float(2.0 * fs)));
        sw.setDrive(1.0f);
        float in = static_cast<float>(0.9 * std::sin(2.0 * PI * 80.0 * i / fs));
        if ((i % 4000) == 0) in += 2.0f;
        const float y = sw.processSample(in);
        if (!std::isfinite(y)) ok = false;
        maxOut = std::max(maxOut, double(std::abs(y)));
    }
    check(ok && maxOut < 8.0, "NFB: sweep gain + transienti stabile", " peak %.3f", maxOut);

    tube::V76Stage u; u.prepare(fs);
    u.setDrive(0.0f); u.setInputGainDb(0.0f); u.setFeedbackAmount(1.0f); u.setAutoGain(false);
    const size_t N = 32768;
    const size_t k0 = size_t(std::lround(997.0 * N / fs));
    const double A = std::pow(10.0, -40.0 / 20.0);
    auto out = run(u, sine(N, fs, k0 * fs / N, A), 2.0);
    double rms = 0.0; for (double v : out) rms += v * v;
    const double g = dbfs(std::sqrt(rms / out.size()) / (A / std::sqrt(2.0)));
    check(std::abs(g) < 0.25, "NFB: guadagno piccolo segnale unitario", " %.3f dB", g);
}

int main()
{
    std::printf("=== V76Stage — banco di misura FASE A ===\n");
    testCurve();
    testADAA();
    testGainStaging();
    testSpectrum();
    testFsInvariance();
    testAutomationAndRobustness();
    testSag();
    testP5Filters();
    testP4();
    testCpu();
    testNFB();
    writeExamples();
    std::printf("\n=== RISULTATO: %d PASS, %d FAIL ===\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}