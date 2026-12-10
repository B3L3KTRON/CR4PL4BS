// =============================================================================
//  FxGrain.h  —  granular & buffer-based processors
//  Grainy · Fluffy Clouds · Lazy DJ · Disgregator (GL2) · Skipper (GL2)
// =============================================================================
#pragma once
#include "Looper.h"

namespace gx
{
// Shared access to the six looper buffers (set by the engine)
struct LooperBank { std::array<Looper*, 6> loopers {}; };

inline void dryWet (Module& m, int n, float wet)
{
    auto& in = m.ins[0]; auto& out = m.outs[0];
    const float dry = 1.f - wet;
    for (int i = 0; i < n; ++i)
    {
        out.l[(size_t) i] = in.l[(size_t) i] * dry + out.l[(size_t) i] * wet;
        out.r[(size_t) i] = in.r[(size_t) i] * dry + out.r[(size_t) i] * wet;
    }
}
inline void peakMeter (Module& m, int n)
{
    float pl = 0, pr = 0;
    for (int i = 0; i < n; ++i) { pl = std::max (pl, std::fabs (m.outs[0].l[(size_t) i])); pr = std::max (pr, std::fabs (m.outs[0].r[(size_t) i])); }
    m.meter[0] = std::max (pl, m.meter[0] * 0.9f); m.meter[1] = std::max (pr, m.meter[1] * 0.9f);
}

// Live capture ring (used where the original needed a looper as source)
struct CaptureRing
{
    std::vector<float> l, r; int w = 0, filled = 0;
    void allocate (int n) { l.assign ((size_t) n, 0.f); r.assign ((size_t) n, 0.f); w = 0; filled = 0; }
    void push (float a, float b) { l[(size_t) w] = a; r[(size_t) w] = b; if (++w >= (int) l.size()) w = 0; filled = std::min (filled + 1, (int) l.size()); }
    int size() const { return (int) l.size(); }
};

// =============================================================================
//  GRAINY  — granulator (after T-Grain). 7 sources: Live input, Looper 1-6
// =============================================================================
class Grainy : public Module
{
public:
    explicit Grainy (LooperBank& b) : Module ("grainy", "Grainy", Category::Processor, 1, 1), bank (b)
    {
        source  = &addChoice ("source", "Source", { "Live In", "Looper 1", "Looper 2", "Looper 3", "Looper 4", "Looper 5", "Looper 6" }, 1);
        mode    = &addChoice ("mode", "Mode", { "Manual", "Auto" }, 1);
        posP    = &addParam ("pos", "Position", 0, 1, 0.3f);
        loopS   = &addParam ("loopStart", "Zone From", 0, 1, 0.f);
        loopE   = &addParam ("loopEnd", "Zone To", 0, 1, 1.f);
        speedP  = &addParam ("speed", "Speed", -4, 4, 0.25f, "x");
        sizeP   = &addParam ("size", "Size", 5, 1000, 90, "ms", 0.4f);
        transP  = &addParam ("transpose", "Transpose", -24, 24, 0, "st");
        rpP     = &addParam ("rp", "Rnd Pos", 0, 1, 0.1f);
        rpitch  = &addParam ("rpitch", "Rnd Pitch", 0, 12, 0, "st");
        grainsP = &addParam ("grains", "Grains", 1, 40, 8);
        spreadP = &addParam ("spread", "Pan Spread", 0, 1, 0.6f);
        shapeP  = &addParam ("shape", "Envelope", 0, 1, 0.5f);
        revP    = &addParam ("reverb", "Reverb", 0, 1, 0.15f);
        lowP    = &addParam ("low", "Low", -24, 12, 0, "dB");
        highP   = &addParam ("high", "High", -24, 12, 0, "dB");
        gainP   = &addParam ("gain", "Gain", 0, 2, 0.8f, "", 0.5f);
        rndMode = &addChoice ("rndMode", "Random Zone", { "Off", "Drunk", "Random" });
        rndDiv  = &addChoice ("rndDiv", "Rate", divisionNames(), 5);
        rndProb = &addParam ("rndProb", "Prob", 0, 100, 60, "%");
        rndStep = &addParam ("rndStep", "Step", 0, 1, 0.1f);
    }
    void prepare (double sr, int) override { live.allocate ((int) (sr * 10)); reverb.prepare (sr); for (auto& g : grains) g.on = false; trig.reset(); }
    int tailSamples() const override { return (int) (sampleRate * 3); }
    bool alwaysRun() const override { return source->effInt() > 0; } // looper sources play without input

    void process (const Transport& t, int n) override
    {
        const int src = source->effInt();
        const float* bl = nullptr; const float* br = nullptr; int len = 0; double srcRate = sampleRate;
        for (int i = 0; i < n; ++i) live.push (ins[0].l[(size_t) i], ins[0].r[(size_t) i]);
        if (src == 0) { bl = live.l.data(); br = live.r.data(); len = live.size(); }
        else if (auto* lp = bank.loopers[(size_t) (src - 1)]) { if (auto* b = lp->buffer(); b && b->length > 1) { bl = b->l.data(); br = b->r.data(); len = b->length; srcRate = b->sourceRate; } }

        auto& oL = outs[0].l; auto& oR = outs[0].r;
        std::fill_n (oL.data(), n, 0.f); std::fill_n (oR.data(), n, 0.f);
        if (! bl) { peakMeter (*this, n); return; }

        // random zone
        if (rndMode->effInt() > 0 && mode->effInt() == 1)
            trig.run (t, 0, rndDiv->effInt(), 0, nullptr, n, [&] (int)
            {
                if (! rng.chance (rndProb->eff() * 0.01f)) return;
                const float w = std::fabs (loopE->get() - loopS->get());
                float c = rndMode->effInt() == 1 ? drunk.step (rng, rndStep->eff()) : rng.uni();
                zoneOffset = c * (1.f - w) - std::min (loopS->get(), loopE->get());
            });

        const float sizeS  = sizeP->eff() * 0.001f * (float) sampleRate;
        const int   count  = std::max (1, (int) grainsP->eff());
        const float interval = std::max (1.f, sizeS / (float) count);
        const float trans  = transP->eff(), rp = rpP->eff(), rpit = rpitch->eff(), spread = spreadP->eff();
        const double rateComp = srcRate / sampleRate;
        float zs = std::min (loopS->get(), loopE->get()), ze = std::max (loopS->get(), loopE->get());
        zs = clampf (zs + zoneOffset, 0, 1); ze = clampf (ze + zoneOffset, zs + 0.001f, 1);

        for (int i = 0; i < n; ++i)
        {
            // scan head
            if (mode->effInt() == 0) scan = posP->eff();
            else
            {
                scan += speedP->eff() * rateComp / (double) len;
                if (scan > ze) scan = zs + (scan - ze);
                if (scan < zs) scan = ze - (zs - scan);
                if (scan < zs || scan > ze) scan = zs;
            }
            // spawn
            if (--spawnCountdown <= 0)
            {
                spawnCountdown = (int) (interval * (0.75f + 0.5f * rng.uni()));
                for (auto& g : grains)
                    if (! g.on)
                    {
                        g.on = true; g.age = 0; g.len = std::max (32, (int) sizeS);
                        double p = scan + rng.bi() * rp * 0.25;
                        if (src == 0) // live: positions relative to the write head, always in the past
                            p = (double) live.w / len - (0.05 + rng.uni() * rp * 0.5 + (1.0 - scan) * 0.4);
                        g.pos = p * len;
                        g.inc = midiToRatio (trans + rng.bi() * rpit) * rateComp;
                        const float pn = clampf (rng.bi() * spread, -1, 1);
                        g.gl = std::sqrt (0.5f * (1 - pn)); g.gr = std::sqrt (0.5f * (1 + pn));
                        break;
                    }
            }
            float l = 0, r = 0;
            const float shape = shapeP->eff();
            for (auto& g : grains)
            {
                if (! g.on) continue;
                const float ph = (float) g.age / (float) g.len;
                // shape: 0 = percussive, 0.5 = hann, 1 = reversed swell
                const float peak = clampf (0.05f + shape * 0.9f, 0.05f, 0.95f);
                float env = ph < peak ? ph / peak : (1.f - ph) / (1.f - peak);
                env = env * env * (3 - 2 * env);
                l += readWrap (bl, len, g.pos) * env * g.gl;
                r += readWrap (br, len, g.pos) * env * g.gr;
                g.pos += g.inc;
                if (++g.age >= g.len) g.on = false;
            }
            const float norm = 1.f / std::sqrt ((float) count * 0.5f + 0.5f);
            l *= norm; r *= norm;
            float wl = l, wr = r; reverb.process (wl, wr, 0.8f, 0.4f);
            const float rv = revP->eff();
            oL[(size_t) i] = l + wl * rv; oR[(size_t) i] = r + wr * rv;
        }
        eq.update (sampleRate, lowP->eff(), 0, 500, 0, 3000, highP->eff());
        eq.process (oL.data(), oR.data(), n);
        const float g = gainP->eff();
        for (int i = 0; i < n; ++i) { oL[(size_t) i] *= g; oR[(size_t) i] *= g; }
        peakMeter (*this, n);
    }
private:
    struct Grain { bool on = false; double pos = 0, inc = 1; int age = 0, len = 1; float gl = 0.7f, gr = 0.7f; };
    LooperBank& bank;
    std::array<Grain, 64> grains {};
    CaptureRing live; SmallReverb reverb; FourBandEq eq; TriggerGen trig; DrunkWalk drunk;
    double scan = 0; int spawnCountdown = 0; float zoneOffset = 0;
    Param *source, *mode, *posP, *loopS, *loopE, *speedP, *sizeP, *transP, *rpP, *rpitch, *grainsP, *spreadP, *shapeP, *revP, *lowP, *highP, *gainP,
          *rndMode, *rndDiv, *rndProb, *rndStep;
};

// =============================================================================
//  FLUFFY CLOUDS — record into a buffer and play it with n detuned voices
// =============================================================================
class FluffyClouds : public Module
{
public:
    FluffyClouds() : Module ("clouds", "Fluffy Clouds", Category::Processor, 1, 1)
    {
        recP    = &addToggle ("rec", "Rec");
        voicesP = &addParam ("voices", "Voices", 1, 16, 6);
        pitchP  = &addParam ("pitch", "Pitch", -24, 24, 0, "st");
        devP    = &addParam ("deviation", "Deviation", 0, 1, 0.15f, "st");
        startP  = &addParam ("start", "Start", 0, 1, 0);
        endP    = &addParam ("end", "End", 0, 1, 1);
        drift   = &addParam ("drift", "Drift", 0, 1, 0.3f);
        spreadP = &addParam ("spread", "Spread", 0, 1, 0.8f);
        mixP    = &addParam ("mix", "Mix", 0, 1, 1);
        gainP   = &addParam ("gain", "Gain", 0, 2, 0.8f, "", 0.5f);
    }
    void prepare (double sr, int) override { bufL.assign ((size_t) (sr * 20), 0.f); bufR = bufL; len = 0; }
    int tailSamples() const override { return 1 << 30; } // keeps playing what it recorded
    bool alwaysRun() const override { return len > 0; }

    void process (const Transport&, int n) override
    {
        const bool rec = recP->get() > 0.5f;
        if (rec && ! wasRec) { len = 0; }
        wasRec = rec;
        for (int i = 0; rec && i < n && len < (int) bufL.size(); ++i) { bufL[(size_t) len] = ins[0].l[(size_t) i]; bufR[(size_t) len] = ins[0].r[(size_t) i]; ++len; }
        if (rec && len >= (int) bufL.size()) recP->set (0);

        auto& oL = outs[0].l; auto& oR = outs[0].r;
        std::fill_n (oL.data(), n, 0.f); std::fill_n (oR.data(), n, 0.f);
        if (len < 512 || rec) { dryWet (*this, n, 0); peakMeter (*this, n); return; }

        const int nv = (int) voicesP->eff();
        double s = std::min (startP->get(), endP->get()) * len, e = std::max (startP->get(), endP->get()) * len;
        if (e - s < 256) e = s + 256;
        const float base = pitchP->eff(), dev = devP->eff() * 12.f, dr = drift->eff(), sp = spreadP->eff();
        for (int v = 0; v < nv; ++v)
        {
            auto& vc = voices[(size_t) v];
            if (! vc.init) { vc.init = true; vc.pos = s + rng.uni() * (e - s); vc.dev = rng.bi(); vc.pan = rng.bi(); }
            vc.dev = clampf (vc.dev + rng.bi() * 0.002f * dr, -1, 1);
            const double inc = midiToRatio (base + vc.dev * dev);
            const float pn = vc.pan * sp, gl = std::sqrt (0.5f * (1 - pn)), gr = std::sqrt (0.5f * (1 + pn));
            const double L = e - s; const int fade = std::min (2048, (int) (L * 0.25));
            for (int i = 0; i < n; ++i)
            {
                double rel = vc.pos - s; if (rel < 0 || rel >= L) { rel = std::fmod (rel, L); if (rel < 0) rel += L; vc.pos = s + rel; }
                float env = 1.f;
                if (rel < fade) env = (float) (rel / fade); else if (rel > L - fade) env = (float) ((L - rel) / fade);
                oL[(size_t) i] += readWrap (bufL.data(), len, vc.pos) * env * gl;
                oR[(size_t) i] += readWrap (bufR.data(), len, vc.pos) * env * gr;
                vc.pos += inc;
            }
        }
        const float norm = gainP->eff() / std::sqrt ((float) nv);
        for (int i = 0; i < n; ++i) { oL[(size_t) i] *= norm; oR[(size_t) i] *= norm; }
        dryWet (*this, n, mixP->eff());
        peakMeter (*this, n);
    }
private:
    struct V { bool init = false; double pos = 0; float dev = 0, pan = 0; };
    std::array<V, 16> voices {};
    std::vector<float> bufL, bufR; int len = 0; bool wasRec = false;
    Param *recP, *voicesP, *pitchP, *devP, *startP, *endP, *drift, *spreadP, *mixP, *gainP;
};

// =============================================================================
//  LAZY DJ — automix: crossfading layers taken from one looper buffer
// =============================================================================
class LazyDJ : public Module
{
public:
    explicit LazyDJ (LooperBank& b) : Module ("lazydj", "Lazy DJ", Category::Source, 1, 1), bank (b)
    {
        source = &addChoice ("source", "Looper", { "Looper 1", "Looper 2", "Looper 3", "Looper 4", "Looper 5", "Looper 6" });
        layers = &addChoice ("layers", "Layers", { "2", "4", "8", "16", "32" }, 1);
        fadeP  = &addParam ("fade", "Fade", 0.05f, 10, 2, "s", 0.5f);
        holdP  = &addParam ("hold", "Hold", 0.1f, 20, 3, "s", 0.5f);
        lenP   = &addParam ("length", "Segment", 0.02f, 4, 0.8f, "s", 0.4f);
        speedP = &addParam ("speed", "Speed", -2, 2, 1, "x");
        bitsP  = &addParam ("bits", "Bits", 1, 24, 24);
        srP    = &addParam ("srate", "S.Rate", 0.01f, 1, 1, "", 0.4f);
        loP    = &addParam ("loCut", "Lo Cut", 10, 4000, 10, "Hz", 0.3f);
        hiP    = &addParam ("hiCut", "Hi Cut", 200, 20000, 20000, "Hz", 0.3f);
        distP  = &addParam ("drive", "Distortion", 0, 1, 0);
        gainP  = &addParam ("gain", "Gain", 0, 2, 0.8f, "", 0.5f);
        onP    = &addToggle ("run", "Run", false);
    }
    void prepare (double, int) override { for (auto& l : lay) l = {}; }
    bool alwaysRun() const override { return onP->get() > 0.5f; }

    void process (const Transport&, int n) override
    {
        auto& oL = outs[0].l; auto& oR = outs[0].r;
        std::fill_n (oL.data(), n, 0.f); std::fill_n (oR.data(), n, 0.f);
        auto* lp = bank.loopers[(size_t) source->effInt()];
        const SampleBuffer* b = lp ? lp->buffer() : nullptr;
        if (onP->get() < 0.5f || ! b || b->length < 1024) { peakMeter (*this, n); return; }
        const int nl = 1 << (layers->effInt() + 1), len = b->length;
        const double comp = b->sourceRate / sampleRate;
        const float fadeS = fadeP->eff() * (float) sampleRate, holdS = holdP->eff() * (float) sampleRate;
        for (int k = 0; k < nl; ++k)
        {
            auto& L = lay[(size_t) k];
            for (int i = 0; i < n; ++i)
            {
                if (L.stage == 0) // idle -> pick new segment with random delay so layers stagger
                {
                    if (--L.wait > 0) continue;
                    L.segLen = std::max (256.0, (double) lenP->eff() * sampleRate);
                    L.segStart = rng.uni() * std::max (1.0, len - L.segLen);
                    L.pos = L.segStart; L.stage = 1; L.g = 0; L.t = 0; L.hold = holdS * (0.5f + rng.uni());
                    const float pn = rng.bi() * 0.8f; L.gl = std::sqrt (0.5f * (1 - pn)); L.gr = std::sqrt (0.5f * (1 + pn));
                }
                // envelope: fade in -> hold -> fade out
                L.t += 1.f;
                if (L.stage == 1) { L.g = std::min (1.f, L.t / fadeS); if (L.t >= fadeS) { L.stage = 2; L.t = 0; } }
                else if (L.stage == 2) { L.g = 1.f; if (L.t >= L.hold) { L.stage = 3; L.t = 0; } }
                else if (L.stage == 3) { L.g = std::max (0.f, 1.f - L.t / fadeS); if (L.t >= fadeS) { L.stage = 0; L.wait = 1 + rng.integer ((int) (holdS * 0.5f) + 1); continue; } }
                const double rel = std::fmod (L.pos - L.segStart, L.segLen);
                const double p = L.segStart + (rel < 0 ? rel + L.segLen : rel);
                const float g = L.g * L.g;
                oL[(size_t) i] += readWrap (b->l.data(), len, p) * g * L.gl;
                oR[(size_t) i] += readWrap (b->r.data(), len, p) * g * L.gr;
                L.pos += speedP->eff() * comp;
            }
        }
        const float norm = 1.f / std::sqrt ((float) nl * 0.5f);
        const float drive = distP->eff();
        for (int i = 0; i < n; ++i)
        {
            float l = oL[(size_t) i] * norm, r = oR[(size_t) i] * norm;
            if (drive > 0.001f) { const float d = 1 + drive * 20; l = fastTanh (l * d) / fastTanh (d) ; r = fastTanh (r * d) / fastTanh (d); }
            oL[(size_t) i] = l; oR[(size_t) i] = r;
        }
        decim.process (oL.data(), oR.data(), n, srP->eff(), bitsP->eff());
        const float lo = loP->eff(), hi = hiP->eff();
        if (lo != lastLo || hi != lastHi) { lastLo = lo; lastHi = hi; for (int c = 0; c < 2; ++c) { hp[c].set (Biquad::Type::HighPass, sampleRate, lo, 0.707f); lpf[c].set (Biquad::Type::LowPass, sampleRate, hi, 0.707f); } }
        const float g = gainP->eff();
        for (int i = 0; i < n; ++i)
        {
            oL[(size_t) i] = lpf[0].process (hp[0].process (oL[(size_t) i])) * g;
            oR[(size_t) i] = lpf[1].process (hp[1].process (oR[(size_t) i])) * g;
        }
        peakMeter (*this, n);
    }
private:
    struct Layer { int stage = 0, wait = 1; double pos = 0, segStart = 0, segLen = 1; float g = 0, t = 0, hold = 1, gl = 0.7f, gr = 0.7f; };
    LooperBank& bank; std::array<Layer, 32> lay {};
    Decimator decim; Biquad hp[2], lpf[2]; float lastLo = -1, lastHi = -1;
    Param *source, *layers, *fadeP, *holdP, *lenP, *speedP, *bitsP, *srP, *loP, *hiP, *distP, *gainP, *onP;
};

// =============================================================================
//  DISGREGATOR (from Gleetchlab 1/2) — tears the incoming signal into fragments
//  and scatters them in time, direction, pitch and space.
// =============================================================================
class Disgregator : public Module
{
public:
    Disgregator() : Module ("disgregator", "Disgregator", Category::Processor, 1, 1)
    {
        sizeMin = &addParam ("sizeMin", "Frag Min", 5, 500, 30, "ms", 0.5f);
        sizeMax = &addParam ("sizeMax", "Frag Max", 5, 2000, 220, "ms", 0.5f);
        scatter = &addParam ("scatter", "Scatter", 0, 4, 1.2f, "s", 0.5f);
        revProb = &addParam ("reverse", "Reverse", 0, 1, 0.35f);
        pitchJ  = &addParam ("pitchJit", "Pitch Jitter", 0, 12, 0, "st");
        density = &addParam ("density", "Density", 0, 1, 0.7f);
        panW    = &addParam ("pan", "Pan Width", 0, 1, 0.9f);
        mixP    = &addParam ("mix", "Mix", 0, 1, 1);
    }
    void prepare (double sr, int) override { ring.allocate ((int) (sr * 6)); for (auto& f : frags) f.on = false; }
    int tailSamples() const override { return (int) (sampleRate * 4); }

    void process (const Transport&, int n) override
    {
        auto& oL = outs[0].l; auto& oR = outs[0].r;
        std::fill_n (oL.data(), n, 0.f); std::fill_n (oR.data(), n, 0.f);
        const int len = ring.size();
        for (int i = 0; i < n; ++i)
        {
            ring.push (ins[0].l[(size_t) i], ins[0].r[(size_t) i]);
            if (--next <= 0)
            {
                const float mn = std::min (sizeMin->eff(), sizeMax->eff()), mx = std::max (sizeMin->eff(), sizeMax->eff());
                const int fl = (int) (rng.range (mn, mx) * 0.001f * (float) sampleRate);
                next = std::max (32, (int) (fl * (1.15f - density->eff())));
                for (auto& f : frags)
                    if (! f.on)
                    {
                        const float back = rng.uni() * scatter->eff() * (float) sampleRate + (float) fl;
                        f.on = true; f.age = 0; f.len = fl;
                        f.pos = ring.w - std::min ((double) len - 2, (double) back);
                        f.dir = rng.chance (revProb->eff()) ? -1.0 : 1.0;
                        if (f.dir < 0) f.pos += fl;
                        f.inc = midiToRatio (rng.bi() * pitchJ->eff()) * f.dir;
                        const float pn = rng.bi() * panW->eff(); f.gl = std::sqrt (0.5f * (1 - pn)); f.gr = std::sqrt (0.5f * (1 + pn));
                        break;
                    }
            }
            float l = 0, r = 0;
            for (auto& f : frags)
            {
                if (! f.on) continue;
                const float ph = (float) f.age / (float) f.len;
                const float env = std::min (1.f, std::min (ph, 1.f - ph) * 12.f);
                l += readWrap (ring.l.data(), len, f.pos) * env * f.gl;
                r += readWrap (ring.r.data(), len, f.pos) * env * f.gr;
                f.pos += f.inc;
                if (++f.age >= f.len) f.on = false;
            }
            oL[(size_t) i] = l; oR[(size_t) i] = r;
        }
        dryWet (*this, n, mixP->eff());
        peakMeter (*this, n);
    }
private:
    struct Frag { bool on = false; double pos = 0, inc = 1, dir = 1; int age = 0, len = 1; float gl = 0.7f, gr = 0.7f; };
    std::array<Frag, 24> frags {}; CaptureRing ring; int next = 0;
    Param *sizeMin, *sizeMax, *scatter, *revProb, *pitchJ, *density, *panW, *mixP;
};

// =============================================================================
//  SKIPPER (from Gleetchlab 2 / X "CD skipper") — clock-synced CD skip glitches
// =============================================================================
class Skipper : public Module
{
public:
    Skipper() : Module ("skipper", "CD Skipper", Category::Processor, 1, 1)
    {
        src     = &addChoice ("source", "Clock", clockSourceNames());
        div     = &addChoice ("div", "Rate", divisionNames(), 9);
        prob    = &addParam ("prob", "Prob", 0, 100, 35, "%");
        segMin  = &addParam ("segMin", "Skip Min", 5, 400, 25, "ms", 0.5f);
        segMax  = &addParam ("segMax", "Skip Max", 5, 800, 120, "ms", 0.5f);
        repMax  = &addParam ("repeats", "Repeats", 1, 32, 6);
        thresh  = &addParam ("thresh", "Thresh", 0.001f, 1, 0.2f, "", 0.4f);
        jumpP   = &addParam ("jump", "Jump Back", 0, 1, 0.2f);
        errP    = &addParam ("errors", "Read Errors", 0, 1, 0.1f);
        mixP    = &addParam ("mix", "Mix", 0, 1, 1);
    }
    void prepare (double sr, int) override { ring.allocate ((int) (sr * 4)); active = false; trig.reset(); }

    void process (const Transport& t, int n) override
    {
        auto& oL = outs[0].l; auto& oR = outs[0].r;
        int nextTrig = -1;
        int trigs[64]; int nt = 0;
        trig.run (t, src->effInt(), div->effInt(), thresh->eff(), ins[0].l.data(), n, [&] (int at) { if (nt < 64) trigs[nt++] = at; });
        int ti = 0; nextTrig = nt > 0 ? trigs[0] : -1;
        const int len = ring.size();
        for (int i = 0; i < n; ++i)
        {
            ring.push (ins[0].l[(size_t) i], ins[0].r[(size_t) i]);
            if (i == nextTrig)
            {
                if (! active && rng.chance (prob->eff() * 0.01f))
                {
                    const float mn = std::min (segMin->eff(), segMax->eff()), mx = std::max (segMin->eff(), segMax->eff());
                    segLen = std::max (64, (int) (rng.range (mn, mx) * 0.001f * (float) sampleRate));
                    const double back = segLen + rng.uni() * jumpP->eff() * sampleRate;
                    segStart = ring.w - back; reps = 1 + rng.integer ((int) repMax->eff()); age = 0; active = true;
                }
                nextTrig = ++ti < nt ? trigs[ti] : -1;
            }
            float l = ins[0].l[(size_t) i], r = ins[0].r[(size_t) i];
            if (active)
            {
                const double p = segStart + (age % segLen);
                const int ph = age % segLen;
                const float env = std::min (1.f, std::min ((float) ph, (float) (segLen - ph)) / 48.f);
                float wl = readWrap (ring.l.data(), len, p) * env, wr = readWrap (ring.r.data(), len, p) * env;
                if (rng.chance (errP->eff() * 0.0005f)) { wl = rng.bi(); wr = wl; } // digital read error spikes
                const float m = mixP->eff();
                l = l * (1 - m) + wl * m; r = r * (1 - m) + wr * m;
                if (++age >= segLen * reps) active = false;
            }
            oL[(size_t) i] = l; oR[(size_t) i] = r;
        }
        peakMeter (*this, n);
    }
private:
    CaptureRing ring; TriggerGen trig; bool active = false;
    double segStart = 0; int segLen = 1, reps = 1, age = 0;
    Param *src, *div, *prob, *segMin, *segMax, *repMax, *thresh, *jumpP, *errP, *mixP;
};
} // namespace gx
