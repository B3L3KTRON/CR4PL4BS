// =============================================================================
//  FxTime.h  —  delay/pitch/stutter processors
//  Harmony · Echogeek · Superlooper · Electronic Dysphemia · Flicker (GL2)
// =============================================================================
#pragma once
#include "FxGrain.h"

namespace gx
{
// Delay-line pitch shifter (two crossfaded taps on a sawtooth phasor)
class PitchShifter
{
public:
    void prepare (double sr, float windowMs) { line.allocate ((int) (sr * 0.25)); setWindow (sr, windowMs); }
    void setWindow (double sr, float windowMs) { win = std::max (64.f, windowMs * 0.001f * (float) sr); }
    float process (float x, float ratio)
    {
        line.push (x);
        phase += (1.f - ratio) / win;
        phase -= std::floor (phase);
        const float p2 = phase + 0.5f - std::floor (phase + 0.5f);
        const float a = line.read (1.f + phase * win), b = line.read (1.f + p2 * win);
        const float ga = std::sin (kPi * phase), gb = std::sin (kPi * p2);
        return a * ga + b * gb;
    }
private:
    DelayLine line; float phase = 0.f, win = 2048.f;
};

// =============================================================================
//  HARMONY — 4 parallel pitch shifters, each with its own delay + feedback
// =============================================================================
class Harmony : public Module
{
public:
    Harmony() : Module ("harmony", "Harmony", Category::Processor, 1, 1)
    {
        quality = &addChoice ("quality", "Quality", { "Grainy 20ms", "Normal 60ms", "Smooth 120ms" }, 1);
        static const float defP[4] = { -12, 7, 12, 19 };
        for (int k = 0; k < 4; ++k)
        {
            const std::string s = std::to_string (k + 1);
            sh[k].pitch = &addParam ("pitch" + s, "Pitch " + s, -24, 24, defP[k], "st");
            sh[k].fine  = &addParam ("fine" + s, "Fine " + s, -100, 100, 0, "ct");
            sh[k].delay = &addParam ("delay" + s, "Delay " + s, 0, 2000, 80.f * (float) k, "ms", 0.5f);
            sh[k].fb    = &addParam ("fb" + s, "Feedback " + s, 0, 0.95f, 0.2f);
            sh[k].level = &addParam ("level" + s, "Level " + s, 0, 1, k < 2 ? 0.7f : 0.0f);
            sh[k].pan   = &addParam ("pan" + s, "Pan " + s, -1, 1, k % 2 ? 0.6f : -0.6f);
        }
        mixP = &addParam ("mix", "Mix", 0, 1, 0.6f);
    }
    void prepare (double sr, int) override
    {
        for (auto& s : sh) { s.ps.prepare (sr, 60); s.dl.allocate ((int) (sr * 2.1)); s.fbv = 0; }
        lastQ = -1;
    }
    int tailSamples() const override { return (int) (sampleRate * 6); }

    void process (const Transport&, int n) override
    {
        const int q = quality->effInt();
        if (q != lastQ) { lastQ = q; const float w[] = { 20, 60, 120 }; for (auto& s : sh) s.ps.setWindow (sampleRate, w[q]); }
        auto& oL = outs[0].l; auto& oR = outs[0].r;
        std::fill_n (oL.data(), n, 0.f); std::fill_n (oR.data(), n, 0.f);
        for (auto& s : sh)
        {
            const float lev = s.level->eff(); if (lev < 0.0005f && s.fbv == 0.f) continue;
            const float ratio = midiToRatio (s.pitch->eff() + s.fine->eff() * 0.01f);
            const float d = std::max (1.f, s.delay->eff() * 0.001f * (float) sampleRate), fb = s.fb->eff();
            const float pn = s.pan->eff(), gl = std::sqrt (0.5f * (1 - pn)) * lev, gr = std::sqrt (0.5f * (1 + pn)) * lev;
            for (int i = 0; i < n; ++i)
            {
                const float x = 0.5f * (ins[0].l[(size_t) i] + ins[0].r[(size_t) i]);
                const float shifted = s.ps.process (x, ratio);
                const float y = s.dl.read (d);
                s.dl.push (shifted + fastTanh (y * fb));
                s.fbv = flushDenormal (y);
                const float o = d <= 1.5f ? shifted : y;
                oL[(size_t) i] += o * gl; oR[(size_t) i] += o * gr;
            }
        }
        dryWet (*this, n, mixP->eff());
        peakMeter (*this, n);
    }
private:
    struct Shifter { Param *pitch, *fine, *delay, *fb, *level, *pan; PitchShifter ps; DelayLine dl; float fbv = 0; };
    Shifter sh[4]; Param *quality, *mixP; int lastQ = -1;
};

// =============================================================================
//  ECHOGEEK — magnetic-drum echo in the spirit of the Binson Echorec:
//  4 playback heads at 1x..4x spacing, 12 head-combination modes ("swell"),
//  wow/flutter, tape-ish saturation and tone in the feedback path.
// =============================================================================
class Echogeek : public Module
{
public:
    Echogeek() : Module ("echogeek", "Echogeek", Category::Processor, 1, 1)
    {
        timeP  = &addParam ("time", "Head Spacing", 20, 600, 150, "ms", 0.6f);
        modeP  = &addChoice ("heads", "Heads", { "1", "2", "3", "4", "1+2", "2+3", "3+4", "1+3", "2+4", "1+2+3", "2+3+4", "1+2+3+4" }, 11);
        fbP    = &addParam ("feedback", "Swell", 0, 1.05f, 0.45f);
        toneP  = &addParam ("tone", "Tone", 500, 12000, 3500, "Hz", 0.4f);
        wowP   = &addParam ("wow", "Wow/Flutter", 0, 1, 0.25f);
        satP   = &addParam ("drive", "Drive", 0, 1, 0.3f);
        spreadP= &addParam ("spread", "Stereo", 0, 1, 0.6f);
        mixP   = &addParam ("mix", "Mix", 0, 1, 0.45f);
    }
    void prepare (double sr, int) override { drum.allocate ((int) (sr * 2.6)); for (auto& f : tone) f.reset(); lastTone = -1; wowPh = flutPh = 0; fbState = 0; }
    int tailSamples() const override { return (int) (sampleRate * 10); }

    void process (const Transport&, int n) override
    {
        static const int masks[12] = { 1, 2, 4, 8, 3, 6, 12, 5, 10, 7, 14, 15 };
        const int mask = masks[modeP->effInt()];
        const float spacing = timeP->eff() * 0.001f * (float) sampleRate;
        const float fb = fbP->eff(), drive = 1.f + satP->eff() * 6.f, wow = wowP->eff(), sp = spreadP->eff();
        if (toneP->eff() != lastTone) { lastTone = toneP->eff(); for (auto& f : tone) f.set (Biquad::Type::LowPass, sampleRate, lastTone, 0.6f); }
        auto& oL = outs[0].l; auto& oR = outs[0].r;
        int heads = 0; for (int h = 0; h < 4; ++h) if (mask & (1 << h)) ++heads;
        const float hnorm = 1.f / std::sqrt ((float) std::max (1, heads));
        for (int i = 0; i < n; ++i)
        {
            wowPh += 0.6f / (float) sampleRate; flutPh += 7.3f / (float) sampleRate;
            wowPh -= std::floor (wowPh); flutPh -= std::floor (flutPh);
            const float mod = 1.f + wow * (0.004f * std::sin (kTwoPi * wowPh) + 0.0012f * std::sin (kTwoPi * flutPh));
            const float x = 0.5f * (ins[0].l[(size_t) i] + ins[0].r[(size_t) i]);
            float l = 0, r = 0, sum = 0;
            for (int h = 0; h < 4; ++h)
            {
                if (! (mask & (1 << h))) continue;
                const float y = drum.read (spacing * (float) (h + 1) * mod);
                sum += y;
                const float pn = ((h % 2) ? 1.f : -1.f) * sp * (0.4f + 0.2f * h);
                l += y * std::sqrt (0.5f * (1 - pn)); r += y * std::sqrt (0.5f * (1 + pn));
            }
            fbState = tone[0].process (sum * hnorm);
            const float w = fastTanh ((x + fbState * fb) * drive) / std::min (drive, 3.f);
            drum.push (w);
            oL[(size_t) i] = tone[1].process (l * hnorm); oR[(size_t) i] = tone[2].process (r * hnorm);
        }
        dryWet (*this, n, mixP->eff());
        peakMeter (*this, n);
    }
private:
    DelayLine drum; Biquad tone[3]; float lastTone = -1, wowPh = 0, flutPh = 0, fbState = 0;
    Param *timeP, *modeP, *fbP, *toneP, *wowP, *satP, *spreadP, *mixP;
};

// =============================================================================
//  SUPERLOOPER — stompbox overdub looper, 60 s, with UNDO of the last layer
// =============================================================================
class Superlooper : public Module
{
public:
    Superlooper() : Module ("superlooper", "Superlooper", Category::Processor, 1, 1)
    {
        recP   = &addTrigger ("rec", "Rec/Dub");
        playP  = &addTrigger ("play", "Play");
        stopP  = &addTrigger ("stop", "Stop");
        undoP  = &addTrigger ("undo", "Undo");
        clearP = &addTrigger ("clear", "Clear");
        levelP = &addParam ("level", "Loop Level", 0, 1.5f, 1, "", 0.6f);
        decayP = &addParam ("decay", "Dub Keep", 0.3f, 1, 1);
        thruP  = &addParam ("thru", "Input Thru", 0, 1, 1);
    }
    void prepare (double sr, int) override
    {
        const size_t cap = (size_t) (sr * 60);
        L.assign (cap, 0.f); R.assign (cap, 0.f); uL.assign (cap, 0.f); uR.assign (cap, 0.f);
        len = 0; pos = 0; state = Idle;
    }
    int tailSamples() const override { return state == Playing || state == Dubbing ? 1 << 30 : 0; }
    bool alwaysRun() const override { return state != Idle; }
    int stateCode() const { return (int) state; }
    double positionNorm() const { return len > 0 ? (double) pos / len : 0; }

    void process (const Transport&, int n) override
    {
        if (clearP->consumeTrigger()) { state = Idle; len = 0; pos = 0; }
        if (undoP->consumeTrigger() && hasUndo) { std::swap (L, uL); std::swap (R, uR); hasUndo = false; }
        if (stopP->consumeTrigger()) { if (state == Recording) { len = std::max (1, pos); } state = len > 0 ? Stopped : Idle; pos = 0; }
        if (playP->consumeTrigger())
        {
            if (state == Recording) { len = std::max (1, pos); pos = 0; }  // play = immediately close & trim the loop
            if (len > 0) state = Playing;
        }
        if (recP->consumeTrigger())
        {
            if (state == Idle) { state = Recording; pos = 0; len = 0; }
            else if (state == Recording) { len = std::max (1, pos); pos = 0; state = Playing; }
            else if (state == Playing || state == Stopped) { std::copy (L.begin(), L.begin() + len, uL.begin()); std::copy (R.begin(), R.begin() + len, uR.begin()); hasUndo = true; state = Dubbing; }
            else if (state == Dubbing) state = Playing;
        }
        auto& oL = outs[0].l; auto& oR = outs[0].r;
        const float lev = levelP->eff(), keep = decayP->eff(), thru = thruP->eff();
        const int cap = (int) L.size();
        for (int i = 0; i < n; ++i)
        {
            const float xl = ins[0].l[(size_t) i], xr = ins[0].r[(size_t) i];
            float yl = 0, yr = 0;
            switch (state)
            {
                case Recording:
                    L[(size_t) pos] = xl; R[(size_t) pos] = xr;
                    if (++pos >= cap) { len = cap; pos = 0; state = Playing; }
                    break;
                case Playing: case Dubbing:
                    yl = L[(size_t) pos]; yr = R[(size_t) pos];
                    if (state == Dubbing) { L[(size_t) pos] = yl * keep + xl; R[(size_t) pos] = yr * keep + xr; }
                    if (++pos >= len) pos = 0;
                    break;
                default: break;
            }
            oL[(size_t) i] = xl * thru + yl * lev; oR[(size_t) i] = xr * thru + yr * lev;
        }
        peakMeter (*this, n);
    }
private:
    enum State { Idle, Recording, Playing, Dubbing, Stopped };
    std::vector<float> L, R, uL, uR; int len = 0, pos = 0; State state = Idle; bool hasUndo = false;
    Param *recP, *playP, *stopP, *undoP, *clearP, *levelP, *decayP, *thruP;
};

// =============================================================================
//  ELECTRONIC DYSPHEMIA — stutter. Size randomised per trigger (clock or level).
// =============================================================================
class Dysphemia : public Module
{
public:
    Dysphemia() : Module ("dysphemia", "Electronic Dysphemia", Category::Processor, 1, 1)
    {
        src    = &addChoice ("source", "Trigger", clockSourceNames());
        div    = &addChoice ("div", "Rate", divisionNames(), 7);
        thresh = &addParam ("thresh", "Thresh", 0.001f, 1, 0.25f, "", 0.4f);
        prob   = &addParam ("prob", "Prob", 0, 100, 50, "%");
        sizeMn = &addParam ("sizeMin", "Size Min", 5, 500, 20, "ms", 0.5f);
        sizeMx = &addParam ("sizeMax", "Size Max", 5, 1000, 160, "ms", 0.5f);
        holdP  = &addParam ("hold", "Length", 0.25f, 8, 1, "div", 0.6f);
        decayP = &addParam ("decay", "Repeat Decay", 0, 1, 0.1f);
        pitchP = &addParam ("pitchDrop", "Pitch Drop", 0, 1, 0);
        loP    = &addParam ("loCut", "Wet Lo Cut", 10, 4000, 10, "Hz", 0.3f);
        hiP    = &addParam ("hiCut", "Wet Hi Cut", 200, 20000, 20000, "Hz", 0.3f);
        mixP   = &addParam ("mix", "Mix", 0, 1, 1);
    }
    void prepare (double sr, int) override { ring.allocate ((int) (sr * 2)); active = false; trig.reset(); lastLo = lastHi = -1; }

    void process (const Transport& t, int n) override
    {
        int trigs[64], nt = 0;
        trig.run (t, src->effInt(), div->effInt(), thresh->eff(), ins[0].l.data(), n, [&] (int at) { if (nt < 64) trigs[nt++] = at; });
        const float lo = loP->eff(), hi = hiP->eff();
        if (lo != lastLo || hi != lastHi) { lastLo = lo; lastHi = hi; for (int c = 0; c < 2; ++c) { hp[c].set (Biquad::Type::HighPass, sampleRate, lo, 0.707f); lpf[c].set (Biquad::Type::LowPass, sampleRate, hi, 0.707f); } }
        auto& oL = outs[0].l; auto& oR = outs[0].r;
        int ti = 0; const int len = ring.size();
        for (int i = 0; i < n; ++i)
        {
            ring.push (ins[0].l[(size_t) i], ins[0].r[(size_t) i]);
            if (ti < nt && trigs[ti] == i)
            {
                ++ti;
                if (rng.chance (prob->eff() * 0.01f))
                {
                    const float mn = std::min (sizeMn->eff(), sizeMx->eff()), mx = std::max (sizeMn->eff(), sizeMx->eff());
                    seg = std::max (64, (int) (rng.range (mn, mx) * 0.001f * (float) sampleRate));
                    segStart = ring.w - seg; age = 0; active = true; rate = 1.0;
                    total = (int) (holdP->eff() * divisionBeats (div->effInt()) * t.samplesPerBeat());
                    total = std::max (total, seg);
                }
            }
            float wl = 0, wr = 0;
            if (active)
            {
                const int rep = age / seg, ph = age % seg;
                const float g = std::pow (1.f - decayP->eff() * 0.5f, (float) rep);
                const float env = std::min (1.f, std::min ((float) ph, (float) (seg - ph)) / 32.f);
                const double p = segStart + ph * rate;
                wl = readWrap (ring.l.data(), len, p) * g * env; wr = readWrap (ring.r.data(), len, p) * g * env;
                if (ph == seg - 1) rate *= 1.0 - pitchP->eff() * 0.08;
                if (++age >= total) active = false;
                wl = lpf[0].process (hp[0].process (wl)); wr = lpf[1].process (hp[1].process (wr));
                const float m = mixP->eff();
                oL[(size_t) i] = ins[0].l[(size_t) i] * (1 - m) + wl * m; oR[(size_t) i] = ins[0].r[(size_t) i] * (1 - m) + wr * m;
            }
            else { oL[(size_t) i] = ins[0].l[(size_t) i]; oR[(size_t) i] = ins[0].r[(size_t) i]; }
        }
        peakMeter (*this, n);
    }
private:
    CaptureRing ring; TriggerGen trig; bool active = false; double segStart = 0, rate = 1; int seg = 1, age = 0, total = 1;
    Biquad hp[2], lpf[2]; float lastLo = -1, lastHi = -1;
    Param *src, *div, *thresh, *prob, *sizeMn, *sizeMx, *holdP, *decayP, *pitchP, *loP, *hiP, *mixP;
};

// =============================================================================
//  FLICKER (from Gleetchlab 1/2) — clocked random gate / tremolo / pan flicker
// =============================================================================
class Flicker : public Module
{
public:
    Flicker() : Module ("flicker", "Flicker", Category::Processor, 1, 1)
    {
        src    = &addChoice ("source", "Clock", clockSourceNames());
        div    = &addChoice ("div", "Rate", divisionNames(), 9);
        prob   = &addParam ("prob", "Density", 0, 100, 55, "%");
        depth  = &addParam ("depth", "Depth", 0, 1, 1);
        smooth = &addParam ("smooth", "Smooth", 0.1f, 50, 2, "ms", 0.5f);
        panF   = &addParam ("panFlick", "Pan Flicker", 0, 1, 0.3f);
        thresh = &addParam ("thresh", "Thresh", 0.001f, 1, 0.2f, "", 0.4f);
    }
    void prepare (double sr, int) override { gL.setTime (0.002f, sr); gR.setTime (0.002f, sr); trig.reset(); }

    void process (const Transport& t, int n) override
    {
        int trigs[64], nt = 0;
        trig.run (t, src->effInt(), div->effInt(), thresh->eff(), ins[0].l.data(), n, [&] (int at) { if (nt < 64) trigs[nt++] = at; });
        gL.setTime (smooth->eff() * 0.001f, sampleRate); gR.setTime (smooth->eff() * 0.001f, sampleRate);
        int ti = 0;
        for (int i = 0; i < n; ++i)
        {
            if (ti < nt && trigs[ti] == i)
            {
                ++ti;
                const bool open = rng.chance (prob->eff() * 0.01f);
                const float d = depth->eff(), base = open ? 1.f : 1.f - d;
                const float pn = rng.bi() * panF->eff();
                tL = base * std::min (1.f, 1.f - pn); tR = base * std::min (1.f, 1.f + pn);
            }
            outs[0].l[(size_t) i] = ins[0].l[(size_t) i] * gL.process (tL);
            outs[0].r[(size_t) i] = ins[0].r[(size_t) i] * gR.process (tR);
        }
        peakMeter (*this, n);
    }
private:
    TriggerGen trig; OnePoleSmoother gL, gR; float tL = 1, tR = 1;
    Param *src, *div, *prob, *depth, *smooth, *panF, *thresh;
};
} // namespace gx
