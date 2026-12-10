// =============================================================================
//  FxSpectral.h  —  tone & spectral processors
//  Muug Filter · Dirty Friend · Dual Spectral Delay · Spectral Beauty ·
//  Spectral Processor (16-band programmable vocoder) · Tropical Mixer
// =============================================================================
#pragma once
#include "FxTime.h"

namespace gx
{
// =============================================================================
//  MUUG — 24 dB/oct transistor ladder (non-linear, Huovilainen-style), with
//  clocked random cutoff modulation
// =============================================================================
class Muug : public Module
{
public:
    Muug() : Module ("muug", "Muug Filter", Category::Processor, 1, 1)
    {
        cutP   = &addParam ("cutoff", "Cutoff", 30, 16000, 1200, "Hz", 0.3f);
        resP   = &addParam ("emphasis", "Emphasis", 0, 1.1f, 0.4f);
        driveP = &addParam ("drive", "Drive", 0.5f, 6, 1.2f, "", 0.5f);
        rndOn  = &addChoice ("rndMode", "Random", { "Off", "Drunk", "Random" });
        rndSrc = &addChoice ("rndSource", "Clock", clockSourceNames());
        rndDiv = &addChoice ("rndDiv", "Rate", divisionNames(), 7);
        rndDep = &addParam ("rndDepth", "Depth", 0, 4, 2, "oct");
        rndStp = &addParam ("rndStep", "Step", 0, 1, 0.15f);
        rndSm  = &addParam ("rndSmooth", "Glide", 0.1f, 1000, 40, "ms", 0.5f);
        thresh = &addParam ("thresh", "Thresh", 0.001f, 1, 0.2f, "", 0.4f);
        mixP   = &addParam ("mix", "Mix", 0, 1, 1);
    }
    void prepare (double sr, int) override { for (auto& c : st) for (auto& v : c) v = 0; trig.reset(); glide.setTime (0.04f, sr); }

    void process (const Transport& t, int n) override
    {
        if (rndOn->effInt() > 0)
            trig.run (t, rndSrc->effInt(), rndDiv->effInt(), thresh->eff(), ins[0].l.data(), n, [&] (int)
            { rndTarget = (rndOn->effInt() == 1 ? drunk.step (rng, rndStp->eff()) : rng.uni()) * 2.f - 1.f; });
        else rndTarget = 0;
        glide.setTime (rndSm->eff() * 0.001f, sampleRate);
        const float res = resP->eff() * 4.f, drive = driveP->eff();
        for (int i = 0; i < n; ++i)
        {
            const float oct = glide.process (rndTarget) * rndDep->eff();
            const float fc = clampf (cutP->eff() * std::pow (2.f, oct), 20.f, (float) sampleRate * 0.45f);
            const float g = 1.f - std::exp (-kTwoPi * fc / (float) sampleRate);
            float* io[2] = { &outs[0].l[(size_t) i], &outs[0].r[(size_t) i] };
            const float x[2] = { ins[0].l[(size_t) i], ins[0].r[(size_t) i] };
            for (int c = 0; c < 2; ++c)
            {
                auto& s = st[c];
                const float in = fastTanh ((x[c] - res * s[4]) * drive);
                s[0] += g * (in - fastTanh (s[0]));
                s[1] += g * (fastTanh (s[0]) - fastTanh (s[1]));
                s[2] += g * (fastTanh (s[1]) - fastTanh (s[2]));
                s[3] += g * (fastTanh (s[2]) - fastTanh (s[3]));
                s[4] = 0.5f * (s[3] + s[5]); s[5] = s[3];     // half-sample delay average for stability
                for (auto& v : s) v = flushDenormal (v);
                *io[c] = s[3] * (1.f + res * 0.25f) / std::max (1.f, drive * 0.7f);
            }
        }
        dryWet (*this, n, mixP->eff());
        peakMeter (*this, n);
    }
private:
    float st[2][6] {}; TriggerGen trig; DrunkWalk drunk; OnePoleSmoother glide; float rndTarget = 0;
    Param *cutP, *resP, *driveP, *rndOn, *rndSrc, *rndDiv, *rndDep, *rndStp, *rndSm, *thresh, *mixP;
};

// =============================================================================
//  DIRTY FRIEND — tube saturator with 5 tube "blends" and 10 noise flavours
// =============================================================================
class DirtyFriend : public Module
{
public:
    DirtyFriend() : Module ("dirty", "Dirty Friend", Category::Processor, 1, 1)
    {
        driveP = &addParam ("drive", "Drive", 0, 1, 0.35f);
        blendP = &addChoice ("blend", "Blend", { "Warm Triode", "Hot Pentode", "Starved", "Rectifier", "Fuzz Fold" });
        biasP  = &addParam ("bias", "Bias", -0.5f, 0.5f, 0.1f);
        toneP  = &addParam ("tone", "Tone", 400, 18000, 8000, "Hz", 0.4f);
        noiseF = &addChoice ("noise", "Noise", { "White", "Pink", "Brown", "Vinyl", "Crackle", "Hum", "S&H", "Bits", "Buzz", "Static" }, 3);
        noiseL = &addParam ("noiseLevel", "Noise", 0, 1, 0.0f, "", 0.5f);
        noiseDuck = &addParam ("noiseFollow", "Noise Follow", 0, 1, 0.5f);
        outP   = &addParam ("output", "Output", 0, 2, 0.8f, "", 0.5f);
        mixP   = &addParam ("mix", "Mix", 0, 1, 1);
    }
    void prepare (double sr, int) override { lastTone = -1; env.setTime (0.05f, sr); for (auto& d : dc) d = 0; }

    static float tube (float x, int blend, float bias)
    {
        x += bias;
        switch (blend)
        {
            case 0:  return x > 0 ? fastTanh (x) : fastTanh (x * 0.7f) * 1.1f;            // asymmetric triode
            case 1:  return fastTanh (x * 1.6f) * 0.85f;                                     // pentode: harder
            case 2:  { const float y = fastTanh (x * 2.f); return std::fabs (y) < 0.15f ? y * 0.2f : y; } // starved/gated
            case 3:  return fastTanh (std::fabs (x) * 1.5f) * 0.9f;                         // rectifier (octave up)
            default: { float y = x * 1.4f; for (int k = 0; k < 3 && std::fabs (y) > 1.f; ++k) y = (y > 0 ? 2.f : -2.f) - y; return y; } // wavefold
        }
    }
    void process (const Transport&, int n) override
    {
        if (toneP->eff() != lastTone) { lastTone = toneP->eff(); for (auto& f : lp) f.set (Biquad::Type::LowPass, sampleRate, lastTone, 0.707f); }
        const float d = 1.f + driveP->eff() * 24.f, comp = 1.f / std::sqrt (d);
        const int blend = blendP->effInt(), flav = noiseF->effInt();
        const float bias = biasP->eff(), nl = noiseL->eff() * 0.3f, follow = noiseDuck->eff(), outG = outP->eff();
        for (int i = 0; i < n; ++i)
        {
            const float xl = ins[0].l[(size_t) i], xr = ins[0].r[(size_t) i];
            const float e = env.process (std::fabs (xl) + std::fabs (xr));
            const float nz = noise.next (rng, flav, sampleRate) * nl * (1.f - follow + follow * std::min (1.f, e * 4.f));
            float yl = tube ((xl + nz) * d, blend, bias), yr = tube ((xr + nz) * d, blend, bias);
            // remove DC introduced by bias/asymmetry
            dc[0] = yl - dcx[0] + 0.995f * dc[0]; dcx[0] = yl; yl = dc[0];
            dc[1] = yr - dcx[1] + 0.995f * dc[1]; dcx[1] = yr; yr = dc[1];
            outs[0].l[(size_t) i] = lp[0].process (yl) * comp * outG * 1.6f;
            outs[0].r[(size_t) i] = lp[1].process (yr) * comp * outG * 1.6f;
        }
        dryWet (*this, n, mixP->eff());
        peakMeter (*this, n);
    }
private:
    Biquad lp[2]; float lastTone = -1, dc[2] {}, dcx[2] {}; NoiseBank noise; OnePoleSmoother env;
    Param *driveP, *blendP, *biasP, *toneP, *noiseF, *noiseL, *noiseDuck, *outP, *mixP;
};

// Log-spaced band map over FFT bins
inline void makeBandMap (std::vector<int>& map, int bins, int bands, double sr, int fftSize)
{
    map.assign ((size_t) bins, 0);
    const double fLo = 40.0, fHi = sr * 0.5;
    for (int k = 0; k < bins; ++k)
    {
        const double f = std::max (fLo, k * sr / fftSize);
        int b = (int) (std::log (f / fLo) / std::log (fHi / fLo) * bands);
        map[(size_t) k] = std::clamp (b, 0, bands - 1);
    }
}

// =============================================================================
//  DUAL SPECTRAL DELAY — 16-band stereo spectral delay, per-band random times
// =============================================================================
class SpectralDelay : public Module
{
public:
    SpectralDelay() : Module ("specdelay", "Dual Spectral Delay", Category::Spectral, 1, 1)
    {
        maxP   = &addParam ("maxTime", "Delay Range", 20, 3000, 800, "ms", 0.5f);
        fbP    = &addParam ("feedback", "Feedback", 0, 0.99f, 0.5f);
        src    = &addChoice ("source", "New Delays On", clockSourceNames());
        div    = &addChoice ("div", "Rate", divisionNames(), 3);
        stepP  = &addParam ("step", "Change Amount", 0, 1, 0.2f);
        thresh = &addParam ("thresh", "Thresh", 0.001f, 1, 0.2f, "", 0.4f);
        tiltP  = &addParam ("tilt", "Low/High Tilt", -1, 1, 0);
        linkP  = &addToggle ("link", "Link L/R");
        mixP   = &addParam ("mix", "Mix", 0, 1, 0.5f);
        for (int c = 0; c < 2; ++c) for (int b = 0; b < kBands; ++b) delays[c][b] = 0.5f;
        maxP->desc = "Longest delay any of the 16 frequency bands can get";
        fbP->desc = "Each band feeds back into itself - long smeared trails";
        src->desc = "What makes the 16 band delays change"; div->desc = "How often they change (internal clock)";
        stepP->desc = "How far the band delays wander per change (small = slow drift)";
        thresh->desc = "Input level that triggers a change (Clock = Threshold)";
        tiltP->desc = "Shift delays: negative = lows longer, positive = highs longer";
        linkP->desc = "Same band delays on left and right"; mixP->desc = "Dry / wet";
    }
    float bandDelay (int c, int b) const { return delays[c & 1][b]; }
    static constexpr int numBands() { return kBands; }
    void prepare (double sr, int) override
    {
        frames = (int) (sr * 3.1 / Stft::kHop) + 2;
        for (int c = 0; c < 2; ++c) { ring[c].assign ((size_t) frames * kBins, { 0.f, 0.f }); stft[c].reset(); }
        makeBandMap (bandOf, kBins, kBands, sr, Stft::kSize);
        w[0] = w[1] = 0; trig.reset();
    }
    int tailSamples() const override { return (int) (sampleRate * 8); }

    void process (const Transport& t, int n) override
    {
        trig.run (t, src->effInt(), div->effInt(), thresh->eff(), ins[0].l.data(), n, [&] (int) { randomise(); });
        const float maxFrames = std::min ((float) frames - 2, maxP->eff() * 0.001f * (float) sampleRate / Stft::kHop);
        const float fb = fbP->eff(), tilt = tiltP->eff();
        for (int c = 0; c < 2; ++c)
        {
            const float* in = c == 0 ? ins[0].l.data() : ins[0].r.data();
            float* out = c == 0 ? outs[0].l.data() : outs[0].r.data();
            for (int i = 0; i < n; ++i)
                out[i] = stft[c].process (in[i], [&] (std::complex<float>* s, int)
                {
                    auto* row = &ring[c][(size_t) w[c] * kBins];
                    for (int k = 0; k < kBins; ++k)
                    {
                        const int b = bandOf[(size_t) k];
                        const float tiltF = clampf (delays[linkP->get() > 0.5f ? 0 : c][b] + tilt * ((float) b / kBands - 0.5f), 0.f, 1.f);
                        const int d = 1 + (int) (tiltF * maxFrames);
                        const int rIdx = ((w[c] - d) % frames + frames) % frames;
                        const auto delayed = ring[c][(size_t) rIdx * kBins + (size_t) k];
                        row[k] = s[k] + delayed * fb;
                        s[k] = delayed;
                    }
                    w[c] = (w[c] + 1) % frames;
                });
        }
        dryWet (*this, n, mixP->eff());
        peakMeter (*this, n);
    }
    void randomise() { for (int c = 0; c < 2; ++c) for (int b = 0; b < kBands; ++b) delays[c][b] = walks[c][b].step (rng, stepP->eff()); }
private:
    static constexpr int kBands = 16, kBins = Stft::kSize / 2 + 1;
    Stft stft[2]; std::vector<std::complex<float>> ring[2]; std::vector<int> bandOf; int frames = 1, w[2] { 0, 0 };
    float delays[2][kBands]; DrunkWalk walks[2][kBands]; TriggerGen trig;
    Param *maxP, *fbP, *src, *div, *stepP, *thresh, *tiltP, *linkP, *mixP;
};

// =============================================================================
//  SPECTRAL BEAUTY — 256-band spectral EQ with random automation (modes A-D)
// =============================================================================
class SpectralBeauty : public Module
{
public:
    SpectralBeauty() : Module ("specbeauty", "Spectral Beauty", Category::Spectral, 1, 1)
    {
        modeP  = &addChoice ("mode", "Pattern", { "Wander some", "Jump all", "Wander all", "Sparse peaks" });
        src    = &addChoice ("source", "Change On", clockSourceNames());
        div    = &addChoice ("div", "Rate", divisionNames(), 5);
        prob   = &addParam ("prob", "Bands Changed", 0, 100, 30, "%");
        stepP  = &addParam ("step", "Wander Step", 0, 1, 0.15f);
        rangeP = &addParam ("range", "Depth", 0, 60, 36, "dB");
        glideP = &addParam ("glide", "Smoothness", 0, 0.999f, 0.9f);
        thresh = &addParam ("thresh", "Thresh", 0.001f, 1, 0.2f, "", 0.4f);
        mixP   = &addParam ("mix", "Mix", 0, 1, 1);
        resetP = &addTrigger ("flat", "Reset Flat");
        for (int b = 0; b < kBands; ++b) { target[b] = 1.f; cur[b] = 1.f; walk[b].value = 1.f; }
        modeP->desc = "How the 256-band EQ curve changes: wander a few bands, jump all, wander all, or sparse peaks";
        src->desc = "What makes the EQ curve change"; div->desc = "How often it changes (internal clock)";
        prob->desc = "Share of bands that change each time"; stepP->desc = "Size of each wander step";
        rangeP->desc = "How deep the bands can be cut"; glideP->desc = "How softly the curve moves to its new shape";
        thresh->desc = "Input level that triggers a change (Clock = Threshold)"; resetP->desc = "Set all bands back to flat";
    }
    void prepare (double, int) override { for (auto& s : stft) s.reset(); trig.reset(); }
    int tailSamples() const override { return Stft::kSize * 2; }
    // UI: band curve (0..1 per band)
    float bandValue (int b) const { return cur[b]; }
    static constexpr int kBands = 256;

    void process (const Transport& t, int n) override
    {
        if (resetP->consumeTrigger()) for (int b = 0; b < kBands; ++b) { target[b] = 1.f; walk[b].value = 1.f; }
        trig.run (t, src->effInt(), div->effInt(), thresh->eff(), ins[0].l.data(), n, [&] (int)
        {
            const int m = modeP->effInt(); const float p = prob->eff() * 0.01f;
            for (int b = 0; b < kBands; ++b)
                switch (m)
                {
                    case 0: if (rng.chance (p)) target[b] = walk[b].step (rng, 0.25f); break;
                    case 1: target[b] = rng.uni(); break;
                    case 2: target[b] = walk[b].step (rng, stepP->eff()); break;
                    default: target[b] = rng.chance (p) ? rng.uni() : 0.f; break;
                }
        });
        const float glide = glideP->eff(), range = rangeP->eff();
        for (int c = 0; c < 2; ++c)
        {
            const float* in = c == 0 ? ins[0].l.data() : ins[0].r.data();
            float* out = c == 0 ? outs[0].l.data() : outs[0].r.data();
            for (int i = 0; i < n; ++i)
                out[i] = stft[c].process (in[i], [&] (std::complex<float>* s, int)
                {
                    if (c == 0) for (int b = 0; b < kBands; ++b) cur[b] = cur[b] * glide + target[b] * (1 - glide);
                    for (int k = 1; k < Stft::kSize / 2; ++k)
                    {
                        const int b = std::min (kBands - 1, (k - 1) * kBands / (Stft::kSize / 2 - 1));
                        s[k] *= dbToGain ((cur[b] - 1.f) * range);
                    }
                });
        }
        dryWet (*this, n, mixP->eff());
        peakMeter (*this, n);
    }
private:
    Stft stft[2]; TriggerGen trig; float target[kBands], cur[kBands]; DrunkWalk walk[kBands];
    Param *modeP, *src, *div, *prob, *stepP, *rangeP, *glideP, *thresh, *mixP, *resetP;
};

// =============================================================================
//  SPECTRAL PROCESSOR — programmable 16-channel vocoder (Buchla 296e spirit)
//  In 1 = carrier, In 2 = modulator. Band connections are re-patchable.
// =============================================================================
class SpectralProcessor : public Module
{
public:
    static constexpr int kBands = 16;
    SpectralProcessor() : Module ("vocoder", "Spectral Processor", Category::Spectral, 2, 1)
    {
        inNames = { "Carrier", "Modulator" };
        routeP = &addChoice ("routing", "Routing", { "Straight", "Reverse", "Shift +3", "Shift -3", "Odd/Even", "Random" });
        lowP   = &addParam ("lowFreq", "Lowest Band", 40, 400, 100, "Hz", 0.5f);
        highP  = &addParam ("highFreq", "Highest Band", 2000, 16000, 8000, "Hz", 0.5f);
        qP     = &addParam ("q", "Sharpness", 1, 30, 8, "", 0.5f);
        attP   = &addParam ("attack", "Attack", 0.5f, 100, 5, "ms", 0.5f);
        relP   = &addParam ("release", "Release", 5, 1000, 60, "ms", 0.5f);
        shiftP = &addParam ("freqShift", "Carrier Pitch", -12, 12, 0, "st");
        noiseP = &addParam ("noise", "Noise Add", 0, 1, 0.1f);
        rndP   = &addTrigger ("reroll", "New Routing");
        mixP   = &addParam ("mix", "Mix", 0, 1, 1);
        gainP  = &addParam ("gain", "Gain", 0, 4, 1.5f, "", 0.5f);
        for (int b = 0; b < kBands; ++b) perm[b] = b;
        routeP->desc = "Which modulator band opens which carrier band (Straight = classic vocoder)";
        lowP->desc = "Frequency of the lowest of the 16 bands"; highP->desc = "Frequency of the highest band";
        qP->desc = "Band filter sharpness (high = narrow, ringing)"; attP->desc = "How fast a band opens"; relP->desc = "How fast a band closes";
        shiftP->desc = "Move the carrier bands up/down"; noiseP->desc = "Add noise to the carrier (helps consonants)";
        rndP->desc = "Draw a new random band routing (Routing = Random)";
        inNames = { "Carrier", "Modulator" };
    }
    float bandEnv (int b) const { return env[b]; }
    void prepare (double, int) override { lastKey = -1; for (auto& e : env) e = 0; }

    void process (const Transport&, int n) override
    {
        if (rndP->consumeTrigger()) { for (int b = 0; b < kBands; ++b) perm[b] = b; for (int b = kBands - 1; b > 0; --b) std::swap (perm[b], perm[rng.integer (b + 1)]); }
        const float key = lowP->eff() * 3.1f + highP->eff() * 1.7f + qP->eff() * 13.f + shiftP->eff() * 71.f;
        if (key != lastKey)
        {
            lastKey = key;
            const float lo = lowP->eff(), hi = highP->eff(), q = qP->eff(), sh = midiToRatio (shiftP->eff());
            for (int b = 0; b < kBands; ++b)
            {
                const float f = lo * std::pow (hi / lo, (float) b / (kBands - 1));
                for (int s = 0; s < 2; ++s) { mod[b][s].set (Biquad::Type::BandPass, sampleRate, f, q); }
                for (int c = 0; c < 2; ++c) for (int s = 0; s < 2; ++s) car[c][b][s].set (Biquad::Type::BandPass, sampleRate, f * sh, q);
            }
        }
        const float aC = std::exp (-1.f / (attP->eff() * 0.001f * (float) sampleRate)), rC = std::exp (-1.f / (relP->eff() * 0.001f * (float) sampleRate));
        const int route = routeP->effInt(); const float nz = noiseP->eff(), g = gainP->eff();
        auto target = [&] (int b) -> int {
            switch (route) { case 1: return kBands - 1 - b; case 2: return (b + 3) % kBands; case 3: return (b + kBands - 3) % kBands;
                             case 4: return (b % 2) ? b - 1 : std::min (kBands - 1, b + 1); case 5: return perm[b]; default: return b; } };
        for (int i = 0; i < n; ++i)
        {
            const float m = 0.5f * (ins[1].l[(size_t) i] + ins[1].r[(size_t) i]);
            const float cl = ins[0].l[(size_t) i] + rng.bi() * nz * 0.3f, cr = ins[0].r[(size_t) i] + rng.bi() * nz * 0.3f;
            float ol = 0, orr = 0;
            for (int b = 0; b < kBands; ++b)
            {
                const float a = std::fabs (mod[b][1].process (mod[b][0].process (m)));
                env[b] = a > env[b] ? a + aC * (env[b] - a) : a + rC * (env[b] - a);
                const int tb = target (b);
                ol  += car[0][tb][1].process (car[0][tb][0].process (cl)) * env[b];
                orr += car[1][tb][1].process (car[1][tb][0].process (cr)) * env[b];
            }
            outs[0].l[(size_t) i] = ol * g * 8.f; outs[0].r[(size_t) i] = orr * g * 8.f;
        }
        dryWet (*this, n, mixP->eff());
        peakMeter (*this, n);
    }
private:
    Biquad mod[kBands][2], car[2][kBands][2]; float env[kBands] {}; int perm[kBands]; float lastKey = -1;
    Param *routeP, *lowP, *highP, *qP, *attP, *relP, *shiftP, *noiseP, *rndP, *mixP, *gainP;
};

// =============================================================================
//  TROPICAL MIXER — out = min_i (A_i + CH_i)   (tropical algebra: * -> +, + -> min)
// =============================================================================
class TropicalMixer : public Module
{
public:
    TropicalMixer() : Module ("tropical", "Tropical Mixer", Category::Mixing, 5, 1)
    {
        for (int k = 0; k < 5; ++k)
        {
            a[k]  = &addParam ("a" + std::to_string (k + 1), "A" + std::to_string (k + 1), -1, 1, 0);
            on[k] = &addToggle ("on" + std::to_string (k + 1), "Ch" + std::to_string (k + 1), k < 2);
        }
        outP = &addParam ("output", "Output", 0, 2, 1, "", 0.5f);
        modeP = &addChoice ("op", "Operation", { "min (tropical)", "max (arctic)" });
    }
    void prepare (double sr, int) override { for (auto& d : dc) d = 0; for (auto& d : dcx) d = 0; (void) sr; }
    void process (const Transport&, int n) override
    {
        const bool useMax = modeP->effInt() == 1; const float og = outP->eff();
        for (int i = 0; i < n; ++i)
        {
            float l = useMax ? -1e9f : 1e9f, r = l; bool any = false;
            for (int k = 0; k < 5; ++k)
            {
                if (on[k]->get() < 0.5f) continue; any = true;
                const float vl = a[k]->eff() + ins[(size_t) k].l[(size_t) i], vr = a[k]->eff() + ins[(size_t) k].r[(size_t) i];
                l = useMax ? std::max (l, vl) : std::min (l, vl); r = useMax ? std::max (r, vr) : std::min (r, vr);
            }
            if (! any) l = r = 0;
            // DC blocker (the A offsets are pure DC)
            dc[0] = l - dcx[0] + 0.999f * dc[0]; dcx[0] = l;
            dc[1] = r - dcx[1] + 0.999f * dc[1]; dcx[1] = r;
            outs[0].l[(size_t) i] = clampf (dc[0] * og, -2, 2); outs[0].r[(size_t) i] = clampf (dc[1] * og, -2, 2);
        }
        peakMeter (*this, n);
    }
private:
    Param *a[5], *on[5], *outP, *modeP; float dc[2] {}, dcx[2] {};
};
} // namespace gx
