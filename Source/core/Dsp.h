// =============================================================================
//  Dsp.h  —  shared DSP building blocks (JUCE-free, realtime-safe)
// =============================================================================
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace gx
{
constexpr float kPi    = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

inline float clampf (float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float lerp (float a, float b, float t)     { return a + (b - a) * t; }
inline float dbToGain (float db)                  { return db <= -96.f ? 0.f : std::pow (10.f, db * 0.05f); }
inline float midiToRatio (float semis)            { return std::pow (2.f, semis / 12.f); }
inline float fastTanh (float x)
{
    x = clampf (x, -3.f, 3.f);              // rational approx reaches exactly +-1 at +-3
    const float x2 = x * x;
    return x * (27.f + x2) / (27.f + 9.f * x2);
}
inline float flushDenormal (float v) { return std::fabs (v) < 1.0e-15f ? 0.f : v; }

// 4-point, 3rd-order Hermite interpolation
inline float hermite (float xm1, float x0, float x1, float x2, float t)
{
    const float c = (x1 - xm1) * 0.5f;
    const float v = x0 - x1;
    const float w = c + v;
    const float a = w + v + (x2 - x0) * 0.5f;
    const float b = w + a;
    return ((((a * t) - b) * t + c) * t + x0);
}

// Read a (wrapping) mono buffer at fractional position
inline float readWrap (const float* buf, int len, double pos)
{
    if (len <= 0) return 0.f;
    double p = std::fmod (pos, (double) len);
    if (p < 0) p += len;
    const int i = (int) p;
    const float t = (float) (p - i);
    auto at = [&] (int k) { k %= len; if (k < 0) k += len; return buf[k]; };
    return hermite (at (i - 1), at (i), at (i + 1), at (i + 2), t);
}

// -----------------------------------------------------------------------------
//  Random: xorshift128+ — fast, deterministic per instance, audio-thread safe
// -----------------------------------------------------------------------------
class Rng
{
public:
    explicit Rng (uint64_t seed = 0x9E3779B97F4A7C15ull) { reseed (seed); }
    void reseed (uint64_t seed)
    {
        s0 = seed ^ 0xA0761D6478BD642Full;
        s1 = (seed << 7) ^ 0xE7037ED1A0B428DBull;
        for (int i = 0; i < 8; ++i) next();
    }
    uint64_t next()
    {
        uint64_t x = s0; const uint64_t y = s1;
        s0 = y; x ^= x << 23; s1 = x ^ y ^ (x >> 17) ^ (y >> 26);
        return s1 + y;
    }
    float uni()                    { return (float) ((next() >> 40) * (1.0 / 16777216.0)); } // [0,1)
    float bi()                     { return uni() * 2.f - 1.f; }                              // [-1,1)
    float range (float a, float b) { return a + (b - a) * uni(); }
    int   integer (int n)          { return n <= 0 ? 0 : (int) (uni() * n) % n; }
    bool  chance (float p01)       { return uni() < p01; }
private:
    uint64_t s0 = 1, s1 = 2;
};

// Max/MSP-style [drunk]: bounded random walk with a max step size (0..1 domain)
class DrunkWalk
{
public:
    float value = 0.5f;
    float step (Rng& r, float maxStep)
    {
        value += r.bi() * maxStep;
        if (value < 0.f) value = -value;          // reflect at the borders
        if (value > 1.f) value = 2.f - value;
        value = clampf (value, 0.f, 1.f);
        return value;
    }
};

// -----------------------------------------------------------------------------
//  Smoothing
// -----------------------------------------------------------------------------
struct LinearRamp
{
    float current = 0.f, target = 0.f, inc = 0.f; int left = 0;
    void reset (float v) { current = target = v; left = 0; inc = 0.f; }
    void set (float v, int samples)
    {
        if (v == target) return;
        target = v;
        if (samples <= 0) { current = v; left = 0; return; }
        left = samples; inc = (target - current) / (float) samples;
    }
    float next() { if (left > 0) { current += inc; if (--left == 0) current = target; } return current; }
    bool  isRamping() const { return left > 0; }
};

struct OnePoleSmoother
{
    float y = 0.f, a = 0.f;
    void setTime (float seconds, double sr) { a = seconds <= 0 ? 0.f : (float) std::exp (-1.0 / (seconds * sr)); }
    float process (float x) { y = x + a * (y - x); return y; }
};

// -----------------------------------------------------------------------------
//  Filters
// -----------------------------------------------------------------------------
struct Biquad
{
    enum class Type { LowPass, HighPass, BandPass, Peak, LowShelf, HighShelf, Notch };
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1 = 0, z2 = 0;

    void reset() { z1 = z2 = 0; }
    void set (Type t, double sr, float freq, float q, float gainDb = 0.f)
    {
        freq = clampf (freq, 10.f, (float) sr * 0.49f);
        q    = std::max (q, 0.05f);
        const double w = 2.0 * M_PI * freq / sr, cw = std::cos (w), sw = std::sin (w);
        const double A = std::pow (10.0, gainDb / 40.0), alpha = sw / (2.0 * q);
        double B0 = 1, B1 = 0, B2 = 0, A0 = 1, A1 = 0, A2 = 0;
        switch (t)
        {
            case Type::LowPass:  B0 = (1 - cw) / 2; B1 = 1 - cw; B2 = B0; A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha; break;
            case Type::HighPass: B0 = (1 + cw) / 2; B1 = -(1 + cw); B2 = B0; A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha; break;
            case Type::BandPass: B0 = alpha; B1 = 0; B2 = -alpha; A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha; break;
            case Type::Notch:    B0 = 1; B1 = -2 * cw; B2 = 1; A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha; break;
            case Type::Peak:     B0 = 1 + alpha * A; B1 = -2 * cw; B2 = 1 - alpha * A; A0 = 1 + alpha / A; A1 = -2 * cw; A2 = 1 - alpha / A; break;
            case Type::LowShelf:
            {
                const double sq = 2 * std::sqrt (A) * alpha;
                B0 = A * ((A + 1) - (A - 1) * cw + sq); B1 = 2 * A * ((A - 1) - (A + 1) * cw); B2 = A * ((A + 1) - (A - 1) * cw - sq);
                A0 = (A + 1) + (A - 1) * cw + sq;      A1 = -2 * ((A - 1) + (A + 1) * cw);   A2 = (A + 1) + (A - 1) * cw - sq; break;
            }
            case Type::HighShelf:
            {
                const double sq = 2 * std::sqrt (A) * alpha;
                B0 = A * ((A + 1) + (A - 1) * cw + sq); B1 = -2 * A * ((A - 1) + (A + 1) * cw); B2 = A * ((A + 1) + (A - 1) * cw - sq);
                A0 = (A + 1) - (A - 1) * cw + sq;      A1 = 2 * ((A - 1) - (A + 1) * cw);     A2 = (A + 1) - (A - 1) * cw - sq; break;
            }
        }
        b0 = (float) (B0 / A0); b1 = (float) (B1 / A0); b2 = (float) (B2 / A0); a1 = (float) (A1 / A0); a2 = (float) (A2 / A0);
    }
    float process (float x)
    {
        const float y = b0 * x + z1;
        z1 = flushDenormal (b1 * x - a1 * y + z2);
        z2 = flushDenormal (b2 * x - a2 * y);
        return y;
    }
};

// Stereo 4-band EQ: low shelf, 2 peaks, high shelf (Gleetchlab looper EQ)
struct FourBandEq
{
    Biquad f[2][4];
    float  cache[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    bool   flat = true;

    void update (double sr, float lowDb, float lowMidDb, float lowMidHz, float hiMidDb, float hiMidHz, float highDb)
    {
        const float key[8] = { lowDb, lowMidDb, lowMidHz, hiMidDb, hiMidHz, highDb, (float) sr, 0 };
        if (std::memcmp (key, cache, sizeof (key)) == 0) return;
        std::memcpy (cache, key, sizeof (key));
        flat = std::fabs (lowDb) < 0.05f && std::fabs (lowMidDb) < 0.05f && std::fabs (hiMidDb) < 0.05f && std::fabs (highDb) < 0.05f;
        for (auto& ch : f)
        {
            ch[0].set (Biquad::Type::LowShelf, sr, 120.f, 0.7f, lowDb);
            ch[1].set (Biquad::Type::Peak, sr, lowMidHz, 0.9f, lowMidDb);
            ch[2].set (Biquad::Type::Peak, sr, hiMidHz, 0.9f, hiMidDb);
            ch[3].set (Biquad::Type::HighShelf, sr, 7000.f, 0.7f, highDb);
        }
    }
    void process (float* l, float* r, int n)
    {
        if (flat) return;
        for (int i = 0; i < n; ++i)
            for (int b = 0; b < 4; ++b) { l[i] = f[0][b].process (l[i]); r[i] = f[1][b].process (r[i]); }
    }
};

// Sample-rate + bit-depth reducer (Gleetchlab "SFreq / Bit")
struct Decimator
{
    float holdL = 0, holdR = 0, phase = 1.f;
    void process (float* l, float* r, int n, float rateRatio /*0..1*/, float bits /*1..24*/)
    {
        const bool doRate = rateRatio < 0.999f, doBits = bits < 23.5f;
        if (! doRate && ! doBits) return;
        const float q = std::pow (2.f, clampf (bits, 1.f, 24.f) - 1.f);
        for (int i = 0; i < n; ++i)
        {
            phase += clampf (rateRatio, 0.001f, 1.f);
            if (phase >= 1.f || ! doRate)
            {
                phase -= std::floor (phase);
                holdL = l[i]; holdR = r[i];
                if (doBits) { holdL = std::round (holdL * q) / q; holdR = std::round (holdR * q) / q; }
            }
            l[i] = holdL; r[i] = holdR;
        }
    }
};

// Fractional delay line (mono)
class DelayLine
{
public:
    void allocate (int maxSamples) { buf.assign ((size_t) std::max (4, maxSamples + 4), 0.f); w = 0; }
    void clear() { std::fill (buf.begin(), buf.end(), 0.f); }
    int  size() const { return (int) buf.size(); }
    void push (float x) { buf[(size_t) w] = x; if (++w >= (int) buf.size()) w = 0; }
    // delay in samples (>= 1)
    float read (float d) const
    {
        const int n = (int) buf.size();
        d = clampf (d, 1.f, (float) (n - 3));
        double p = (double) w - d;
        while (p < 0) p += n;
        return readWrap (buf.data(), n, p);
    }
private:
    std::vector<float> buf; int w = 0;
};

// -----------------------------------------------------------------------------
//  FFT (iterative radix-2) + STFT helper with overlap-add
// -----------------------------------------------------------------------------
class FFT
{
public:
    explicit FFT (int order = 10) { init (order); }
    void init (int order)
    {
        n = 1 << order;
        rev.resize ((size_t) n);
        for (int i = 0; i < n; ++i) { int r = 0; for (int b = 0; b < order; ++b) if (i & (1 << b)) r |= 1 << (order - 1 - b); rev[(size_t) i] = r; }
        tw.resize ((size_t) n / 2);
        for (int i = 0; i < n / 2; ++i) tw[(size_t) i] = std::polar (1.f, -kTwoPi * (float) i / (float) n);
    }
    int size() const { return n; }
    void transform (std::complex<float>* d, bool inverse) const
    {
        for (int i = 0; i < n; ++i) if (i < rev[(size_t) i]) std::swap (d[i], d[rev[(size_t) i]]);
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len / 2, step = n / len;
            for (int i = 0; i < n; i += len)
                for (int k = 0; k < half; ++k)
                {
                    auto t = tw[(size_t) (k * step)];
                    if (inverse) t = std::conj (t);
                    const auto u = d[i + k], v = d[i + k + half] * t;
                    d[i + k] = u + v; d[i + k + half] = u - v;
                }
        }
        if (inverse) { const float s = 1.f / (float) n; for (int i = 0; i < n; ++i) d[i] *= s; }
    }
private:
    int n = 0; std::vector<int> rev; std::vector<std::complex<float>> tw;
};

// Mono STFT processor: feed samples, a callback edits the spectrum per frame.
// Latency = fftSize. Hann analysis+synthesis window, 4x overlap.
class Stft
{
public:
    static constexpr int kOrder = 10, kSize = 1 << kOrder, kHop = kSize / 4;
    Stft() : fft (kOrder)
    {
        win.resize (kSize);
        for (int i = 0; i < kSize; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (kTwoPi * (float) i / (float) kSize);
        in.assign (kSize, 0.f); out.assign (kSize * 2, 0.f); spec.resize (kSize);
    }
    void reset() { std::fill (in.begin(), in.end(), 0.f); std::fill (out.begin(), out.end(), 0.f); inPos = 0; hopCount = 0; outRead = 0; }

    template <typename Fn> float process (float x, Fn&& onFrame)
    {
        in[(size_t) inPos] = x; inPos = (inPos + 1) % kSize;
        const float y = out[(size_t) outRead]; out[(size_t) outRead] = 0.f; outRead = (outRead + 1) % (kSize * 2);
        if (++hopCount >= kHop)
        {
            hopCount = 0;
            for (int i = 0; i < kSize; ++i) spec[(size_t) i] = { in[(size_t) ((inPos + i) % kSize)] * win[(size_t) i], 0.f };
            fft.transform (spec.data(), false);
            onFrame (spec.data(), kSize);
            // keep conjugate symmetry so the output stays real
            for (int k = 1; k < kSize / 2; ++k) spec[(size_t) (kSize - k)] = std::conj (spec[(size_t) k]);
            fft.transform (spec.data(), true);
            const float norm = 1.f / 1.5f; // Hann^2 at 4x overlap sums to 1.5
            for (int i = 0; i < kSize; ++i)
                out[(size_t) ((outRead + i) % (kSize * 2))] += spec[(size_t) i].real() * win[(size_t) i] * norm;
        }
        return y;
    }
private:
    FFT fft; std::vector<float> win, in, out; std::vector<std::complex<float>> spec;
    int inPos = 0, hopCount = 0, outRead = 0;
};

// -----------------------------------------------------------------------------
//  Small stereo reverb (Freeverb-like, 4 combs + 2 allpasses per side)
// -----------------------------------------------------------------------------
class SmallReverb
{
public:
    void prepare (double sr)
    {
        const int combs[4] = { 1116, 1188, 1277, 1356 }, aps[2] = { 556, 441 };
        const float scale = (float) (sr / 44100.0);
        for (int c = 0; c < 2; ++c)
        {
            for (int i = 0; i < 4; ++i) { comb[c][i].assign ((size_t) ((combs[i] + c * 23) * scale), 0.f); cpos[c][i] = 0; cst[c][i] = 0; }
            for (int i = 0; i < 2; ++i) { ap[c][i].assign ((size_t) ((aps[i] + c * 23) * scale), 0.f); apos[c][i] = 0; }
        }
    }
    void process (float& l, float& r, float size, float damp)
    {
        const float fb = 0.70f + 0.28f * clampf (size, 0.f, 1.f), d = clampf (damp, 0.f, 0.95f);
        float io[2] = { l, r };
        for (int c = 0; c < 2; ++c)
        {
            const float x = (io[0] + io[1]) * 0.15f;
            float acc = 0.f;
            for (int i = 0; i < 4; ++i)
            {
                auto& b = comb[c][i]; if (b.empty()) continue;
                float& p = cpos[c][i]; const int ip = (int) p;
                const float y = b[(size_t) ip];
                cst[c][i] = flushDenormal (y * (1 - d) + cst[c][i] * d);
                b[(size_t) ip] = x + cst[c][i] * fb;
                p = (float) ((ip + 1) % (int) b.size());
                acc += y;
            }
            for (int i = 0; i < 2; ++i)
            {
                auto& b = ap[c][i]; if (b.empty()) continue;
                int& p = apos[c][i];
                const float bo = b[(size_t) p];
                b[(size_t) p] = acc + bo * 0.5f;
                acc = bo - acc;
                p = (p + 1) % (int) b.size();
            }
            io[c] = acc;
        }
        l = io[0]; r = io[1];
    }
private:
    std::vector<float> comb[2][4], ap[2][2];
    float cpos[2][4] {}, cst[2][4] {}; int apos[2][2] {};
};

// Colored noise generators (for Dirty Friend + generators)
struct NoiseBank
{
    float pink[7] {}, brown = 0.f, hold = 0.f; int holdCnt = 0; float humPhase = 0.f, crackleEnv = 0.f;
    // flavor 0..9
    float next (Rng& r, int flavor, double sr)
    {
        const float w = r.bi();
        switch (flavor)
        {
            default:
            case 0: return w;                                                                  // white
            case 1: { pink[0] = 0.99886f * pink[0] + w * 0.0555179f; pink[1] = 0.99332f * pink[1] + w * 0.0750759f;
                      pink[2] = 0.96900f * pink[2] + w * 0.1538520f; pink[3] = 0.86650f * pink[3] + w * 0.3104856f;
                      pink[4] = 0.55000f * pink[4] + w * 0.5329522f; pink[5] = -0.7616f * pink[5] - w * 0.0168980f;
                      const float p = pink[0] + pink[1] + pink[2] + pink[3] + pink[4] + pink[5] + pink[6] + w * 0.5362f;
                      pink[6] = w * 0.115926f; return p * 0.11f; }                                  // pink
            case 2: brown = clampf (brown + w * 0.02f, -1.f, 1.f) * 0.998f; return brown * 3.f; // brown
            case 3: return r.chance (0.0008f) ? r.bi() : 0.f;                                   // vinyl clicks
            case 4: crackleEnv *= 0.995f; if (r.chance (0.003f)) crackleEnv = r.uni();          // crackle
                    return w * crackleEnv;
            case 5: humPhase += (float) (50.0 / sr); humPhase -= std::floor (humPhase);         // 50 Hz hum + harmonics
                    return 0.6f * std::sin (kTwoPi * humPhase) + 0.25f * std::sin (3 * kTwoPi * humPhase) + 0.1f * std::sin (5 * kTwoPi * humPhase);
            case 6: if (--holdCnt <= 0) { hold = r.bi(); holdCnt = 1 + r.integer (40); } return hold;   // digital S&H
            case 7: return (r.next() & 1) ? 0.5f : -0.5f;                                       // bit noise
            case 8: { humPhase += (float) (100.0 / sr); humPhase -= std::floor (humPhase);       // buzz
                      return (humPhase < 0.5f ? 1.f : -1.f) * 0.4f + w * 0.1f; }
            case 9: return w * (0.5f + 0.5f * std::sin (kTwoPi * (float) r.uni()));             // radio static
        }
    }
};
} // namespace gx
