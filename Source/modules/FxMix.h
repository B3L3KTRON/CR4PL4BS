// =============================================================================
//  FxMix.h  —  Mixer (10 ch + 4 bus), Orbit surround panner, Generators,
//  Modal Resonator (TAMS spirit, playable by audio *and* MIDI)
// =============================================================================
#pragma once
#include "FxSpectral.h"

namespace gx
{
// =============================================================================
//  MIXER — 10 stereo channels, 4 busses. Channel inputs are matrix
//  destinations, Master + Bus 1-4 are matrix sources (one matrix, no separate
//  patchbay).
// =============================================================================
class Mixer : public Module
{
public:
    static constexpr int kCh = 10, kBus = 4;
    Mixer() : Module ("mixer", "Mixer", Category::Mixing, kCh, 1 + kBus)
    {
        for (int c = 0; c < kCh; ++c) inNames[(size_t) c] = "Ch " + std::to_string (c + 1);
        outNames = { "Master", "Bus 1", "Bus 2", "Bus 3", "Bus 4" };
        for (int c = 0; c < kCh; ++c)
        {
            const std::string s = std::to_string (c + 1);
            ch[c].gain = &addParam ("gain" + s, "Ch " + s, 0, 2, 0.8f, "", 0.5f);
            ch[c].pan  = &addParam ("pan" + s, "Pan " + s, -1, 1, 0);
            ch[c].mute = &addToggle ("mute" + s, "Mute " + s);
            ch[c].solo = &addToggle ("solo" + s, "Solo " + s);
            ch[c].dest = &addChoice ("dest" + s, "Out " + s, { "Master", "Bus 1", "Bus 2", "Bus 3", "Bus 4" });
            ch[c].send = &addParam ("send" + s, "Send " + s, 0, 1, 0);
        }
        for (int b = 0; b < kBus; ++b)
        {
            const std::string s = std::to_string (b + 1);
            bus[b].gain   = &addParam ("busGain" + s, "Bus " + s, 0, 2, 0.8f, "", 0.5f);
            bus[b].toMain = &addToggle ("busToMaster" + s, "Bus " + s + " > Master", true);
        }
        master = &addParam ("master", "Master", 0, 2, 0.8f, "", 0.5f);
    }
    void prepare (double, int) override {}
    float channelMeter[kCh][2] {};
    bool alwaysRun() const override { return true; }

    void process (const Transport&, int n) override
    {
        for (auto& o : outs) o.clear (n);
        bool anySolo = false; for (auto& c : ch) if (c.solo->get() > 0.5f) anySolo = true;
        for (int c = 0; c < kCh; ++c)
        {
            auto& C = ch[c];
            const bool audible = C.mute->get() < 0.5f && (! anySolo || C.solo->get() > 0.5f);
            C.g.set (audible ? C.gain->eff() : 0.f, n);
            const float p = C.pan->eff(), pl = std::sqrt (0.5f * (1 - p)) * 1.41421f, pr = std::sqrt (0.5f * (1 + p)) * 1.41421f;
            const int dest = C.dest->effInt(); const float send = C.send->eff();
            auto& D = outs[(size_t) dest];
            float mL = 0, mR = 0;
            for (int i = 0; i < n; ++i)
            {
                const float g = C.g.next();
                const float l = ins[(size_t) c].l[(size_t) i] * g * pl, r = ins[(size_t) c].r[(size_t) i] * g * pr;
                D.l[(size_t) i] += l; D.r[(size_t) i] += r;
                if (send > 0 && dest == 0) { outs[1].l[(size_t) i] += l * send; outs[1].r[(size_t) i] += r * send; } // aux send -> Bus 1
                mL = std::max (mL, std::fabs (l)); mR = std::max (mR, std::fabs (r));
            }
            channelMeter[c][0] = std::max (mL, channelMeter[c][0] * 0.9f); channelMeter[c][1] = std::max (mR, channelMeter[c][1] * 0.9f);
        }
        for (int b = 0; b < kBus; ++b)
        {
            auto& B = outs[(size_t) (b + 1)]; const float g = bus[b].gain->eff();
            for (int i = 0; i < n; ++i) { B.l[(size_t) i] *= g; B.r[(size_t) i] *= g; }
            if (bus[b].toMain->get() > 0.5f)
                for (int i = 0; i < n; ++i) { outs[0].l[(size_t) i] += B.l[(size_t) i]; outs[0].r[(size_t) i] += B.r[(size_t) i]; }
        }
        const float mg = master->eff();
        for (int i = 0; i < n; ++i) { outs[0].l[(size_t) i] *= mg; outs[0].r[(size_t) i] *= mg; }
        peakMeter (*this, n);
    }
private:
    struct Ch { Param *gain, *pan, *mute, *solo, *dest, *send; LinearRamp g; };
    struct Bus { Param *gain, *toMain; };
    Ch ch[kCh]; Bus bus[kBus]; Param* master;
};

// =============================================================================
//  ORBIT — surround panner: 2 mono sources orbit over 4 or 8 speakers.
//  Outputs are 4 stereo ports = speakers 1..8 (route them to hardware outs).
// =============================================================================
class Orbit : public Module
{
public:
    Orbit() : Module ("orbit", "Orbit Surround", Category::Utility, 1, 4)
    {
        outNames = { "Spk 1/2", "Spk 3/4", "Spk 5/6", "Spk 7/8" };
        layout = &addChoice ("layout", "Layout", { "Quad", "Octo" }, 0);
        for (int s = 0; s < 2; ++s)
        {
            const std::string k = s == 0 ? "A" : "B";
            src[s].motion = &addChoice ("motion" + k, "Motion " + k, { "Fixed", "Orbit FWD", "Orbit REW", "Random Jump", "Drunk" }, 1);
            src[s].pos    = &addParam ("pos" + k, "Position " + k, 0, 1, s * 0.5f);
            src[s].speed  = &addParam ("speed" + k, "Speed " + k, 0.01f, 4, 0.2f, "Hz", 0.4f);
            src[s].width  = &addParam ("width" + k, "Focus " + k, 0.5f, 4, 1.5f);
        }
        rndDiv = &addChoice ("rndDiv", "Jump Rate", divisionNames(), 5);
        rndSrc = &addChoice ("rndSource", "Clock", clockSourceNames());
    }
    void prepare (double sr, int) override { trig.reset(); for (auto& s : src) s.glide.setTime (0.08f, sr); }
    float sourceAngle (int s) const { return src[s].display; }

    void process (const Transport& t, int n) override
    {
        for (auto& o : outs) o.clear (n);
        const int spk = layout->effInt() == 0 ? 4 : 8;
        bool jumped = false;
        trig.run (t, rndSrc->effInt(), rndDiv->effInt(), 0.2f, ins[0].l.data(), n, [&] (int) { jumped = true; });
        for (int s = 0; s < 2; ++s)
        {
            auto& S = src[s];
            const int motion = S.motion->effInt();
            if (motion == 0) S.phase = S.pos->eff();
            if (jumped && motion == 3) S.target = rng.uni();
            if (jumped && motion == 4) S.target = drunk[s].step (rng, 0.15f);
            const float* in = s == 0 ? ins[0].l.data() : ins[0].r.data();
            const float inc = S.speed->eff() / (float) sampleRate, foc = S.width->eff();
            for (int i = 0; i < n; ++i)
            {
                if (motion == 1) S.phase += inc; else if (motion == 2) S.phase -= inc;
                else if (motion >= 3) S.phase = S.glide.process (S.target);
                S.phase -= std::floor (S.phase);
                const float x = in[i];
                for (int k = 0; k < spk; ++k)
                {
                    float d = std::fabs (S.phase * spk - (float) k); d = std::min (d, (float) spk - d);
                    const float g = std::pow (std::max (0.f, std::cos (clampf (d / foc, 0.f, 1.f) * kPi * 0.5f)), 1.f);
                    auto& port = outs[(size_t) (k / 2)];
                    (k % 2 ? port.r : port.l)[(size_t) i] += x * g;
                }
            }
            S.display = S.phase;
        }
        peakMeter (*this, n);
    }
private:
    struct Src { Param *motion, *pos, *speed, *width; float phase = 0, target = 0, display = 0; OnePoleSmoother glide; };
    Src src[2]; DrunkWalk drunk[2]; TriggerGen trig; Param *layout, *rndDiv, *rndSrc;
};

// =============================================================================
//  GENERATORS — 4 drifting oscillators + noise, AR-gated by a clock
//  (Gleetchlab 2021: oscillators/VCAs/AR envelopes; GL2 "Generators")
// =============================================================================
class Generators : public Module
{
public:
    Generators() : Module ("generators", "Generators", Category::Source, 1, 1)
    {
        runP   = &addToggle ("run", "Run");
        waveP  = &addChoice ("wave", "Wave", { "Sine", "Triangle", "Saw", "Pulse", "Fold" });
        baseP  = &addParam ("freq", "Freq", 20, 4000, 110, "Hz", 0.3f);
        spreadP= &addParam ("spread", "Interval", 0, 24, 7, "st");
        driftP = &addParam ("drift", "Drift", 0, 1, 0.2f);
        noiseF = &addChoice ("noise", "Noise", { "White", "Pink", "Brown", "Vinyl", "Crackle", "Hum", "S&H", "Bits", "Buzz", "Static" }, 1);
        noiseL = &addParam ("noiseLevel", "Noise", 0, 1, 0.0f, "", 0.5f);
        gateSrc= &addChoice ("gate", "Gate", { "Drone", "Internal", "External", "Stoch A", "Stoch B" });
        div    = &addChoice ("div", "Rate", divisionNames(), 5);
        att    = &addParam ("attack", "Attack", 0.5f, 2000, 5, "ms", 0.4f);
        rel    = &addParam ("release", "Release", 5, 5000, 300, "ms", 0.4f);
        rndPitch = &addParam ("rndPitch", "Rnd Pitch", 0, 24, 0, "st");
        level  = &addParam ("level", "Level", 0, 1, 0.4f, "", 0.5f);
    }
    void prepare (double, int) override { trig.reset(); envv = 0; }
    bool alwaysRun() const override { return runP->get() > 0.5f; }

    void process (const Transport& t, int n) override
    {
        auto& oL = outs[0].l; auto& oR = outs[0].r;
        if (runP->get() < 0.5f) { outs[0].clear (n); peakMeter (*this, n); return; }
        const int gate = gateSrc->effInt();
        int trigs[64], nt = 0;
        if (gate > 0) trig.run (t, gate - 1, div->effInt(), 0.2f, nullptr, n, [&] (int at) { if (nt < 64) trigs[nt++] = at; });
        const float aC = 1.f / (att->eff() * 0.001f * (float) sampleRate), rC = std::exp (-1.f / (rel->eff() * 0.001f * (float) sampleRate));
        const int wave = waveP->effInt(), nf = noiseF->effInt(); const float nl = noiseL->eff(), dr = driftP->eff(), lv = level->eff();
        int ti = 0;
        for (int i = 0; i < n; ++i)
        {
            if (ti < nt && trigs[ti] == i) { ++ti; attacking = true; pitchOff = rng.bi() * rndPitch->eff(); }
            if (gate == 0) envv = 1.f;
            else if (attacking) { envv += aC; if (envv >= 1.f) { envv = 1.f; attacking = false; } }
            else envv *= rC;
            float l = 0, r = 0;
            for (int k = 0; k < 4; ++k)
            {
                drift[k] = clampf (drift[k] + rng.bi() * 0.00005f * dr, -0.5f, 0.5f);
                const float semis = pitchOff + spreadP->eff() * (float) k * (k % 2 ? 1.f : 0.5f) + drift[k] * 12.f * dr;
                ph[k] += baseP->eff() * midiToRatio (semis) / (float) sampleRate; ph[k] -= std::floor (ph[k]);
                float v;
                switch (wave)
                {
                    case 0: v = std::sin (kTwoPi * ph[k]); break;
                    case 1: v = 4.f * std::fabs (ph[k] - 0.5f) - 1.f; break;
                    case 2: v = 2.f * ph[k] - 1.f; break;
                    case 3: v = ph[k] < 0.5f ? 1.f : -1.f; break;
                    default: { float y = std::sin (kTwoPi * ph[k]) * 2.5f; for (int f = 0; f < 3 && std::fabs (y) > 1; ++f) y = (y > 0 ? 2.f : -2.f) - y; v = y; }
                }
                (k % 2 ? r : l) += v * 0.35f;
            }
            const float nz = noise.next (rng, nf, sampleRate) * nl;
            oL[(size_t) i] = (l + nz) * envv * lv; oR[(size_t) i] = (r + nz) * envv * lv;
        }
        peakMeter (*this, n);
    }
private:
    TriggerGen trig; NoiseBank noise; float ph[4] {}, drift[4] {}, envv = 0, pitchOff = 0; bool attacking = false;
    Param *runP, *waveP, *baseP, *spreadP, *driftP, *noiseF, *noiseL, *gateSrc, *div, *att, *rel, *rndPitch, *level;
};

// =============================================================================
//  RESONATOR — modal resonator bank. Excite with any signal (contact mic,
//  looper, noise) or with internal clicks; the pitch follows MIDI notes.
// =============================================================================
class Resonator : public Module
{
public:
    static constexpr int kModes = 12;
    Resonator() : Module ("resonator", "Modal Resonator", Category::Processor, 1, 1)
    {
        noteP  = &addParam ("note", "Note", 24, 96, 48, "midi");
        modelP = &addChoice ("model", "Material", { "String", "Bar", "Bell", "Plate", "Glass", "Random" });
        decayP = &addParam ("decay", "Decay", 0.05f, 20, 2, "s", 0.4f);
        brightP= &addParam ("bright", "Brightness", 0, 1, 0.6f);
        inharm = &addParam ("inharm", "Inharmonic", 0, 1, 0.1f);
        clickP = &addChoice ("click", "Click", { "Off", "Internal", "Stoch A", "Stoch B" });
        div    = &addChoice ("div", "Click Rate", divisionNames(), 5);
        mixP   = &addParam ("mix", "Mix", 0, 1, 1);
        gainP  = &addParam ("gain", "Gain", 0, 4, 1, "", 0.5f);
    }
    void prepare (double, int) override { for (auto& m : modes) m = {}; lastKey = -1; trig.reset(); }
    int tailSamples() const override { return (int) (decayP->get() * sampleRate) + 1; }
    bool alwaysRun() const override { return clickP->get() > 0.5f; }
    void noteOn (int note) { noteP->set ((float) note); kick = true; }

    void process (const Transport& t, int n) override
    {
        const float key = noteP->eff() * 7.f + modelP->eff() * 131.f + decayP->eff() * 17.f + brightP->eff() * 3.f + inharm->eff() * 29.f;
        if (key != lastKey) { lastKey = key; retune(); }
        int trigs[64], nt = 0;
        if (clickP->effInt() > 0) trig.run (t, clickP->effInt() == 1 ? 0 : clickP->effInt(), div->effInt(), 0.2f, nullptr, n, [&] (int at) { if (nt < 64) trigs[nt++] = at; });
        int ti = 0; const float g = gainP->eff();
        for (int i = 0; i < n; ++i)
        {
            float exc = 0.5f * (ins[0].l[(size_t) i] + ins[0].r[(size_t) i]) * 0.2f;
            if ((ti < nt && trigs[ti] == i) || (i == 0 && kick.exchange (false))) { exc += 0.6f; ++ti; }
            float l = 0, r = 0;
            for (int k = 0; k < kModes; ++k)
            {
                auto& m = modes[k];
                const float y = m.b0 * exc - m.a1 * m.y1 - m.a2 * m.y2;
                m.y2 = m.y1; m.y1 = flushDenormal (y);
                l += y * m.gl; r += y * m.gr;
            }
            outs[0].l[(size_t) i] = fastTanh (l * g); outs[0].r[(size_t) i] = fastTanh (r * g);
        }
        dryWet (*this, n, mixP->eff());
        peakMeter (*this, n);
    }
private:
    void retune()
    {
        static const float ratios[5][kModes] = {
            { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 },
            { 1, 2.756f, 5.404f, 8.933f, 13.34f, 18.64f, 24.81f, 31.87f, 39.81f, 48.6f, 58.3f, 68.8f },
            { 0.5f, 1, 1.183f, 1.506f, 2, 2.514f, 2.662f, 3.011f, 4.166f, 5.433f, 6.796f, 8.215f },
            { 1, 1.59f, 2.14f, 2.3f, 2.65f, 2.92f, 3.16f, 3.5f, 3.6f, 4.07f, 4.3f, 4.6f },
            { 1, 2.32f, 4.25f, 6.63f, 9.38f, 12.5f, 13.1f, 16.9f, 19.2f, 22.4f, 24.7f, 28.1f } };
        const int model = modelP->effInt();
        const float f0 = 440.f * midiToRatio (noteP->eff() - 69.f), dec = decayP->eff(), br = brightP->eff(), inh = inharm->eff();
        Rng local ((uint64_t) (noteP->eff() * 1000));
        for (int k = 0; k < kModes; ++k)
        {
            float ratio = model == 5 ? 1.f + local.uni() * 12.f * (float) (k + 1) / kModes : ratios[model][k];
            ratio *= 1.f + inh * 0.03f * (float) (k * k) * 0.1f;
            const float f = f0 * ratio;
            auto& m = modes[k];
            if (f >= (float) sampleRate * 0.45f) { m.b0 = 0; m.a1 = 0; m.a2 = 0; continue; }
            const float t60 = dec / (1.f + (float) k * (1.f - br) * 0.8f);
            const float rad = std::exp (-6.91f / (t60 * (float) sampleRate));
            m.a1 = -2.f * rad * std::cos (kTwoPi * f / (float) sampleRate); m.a2 = rad * rad;
            m.b0 = (1.f - rad) * std::pow (0.75f, (float) k * (1.f - br)) * 4.f;
            const float pn = local.bi() * 0.7f; m.gl = std::sqrt (0.5f * (1 - pn)); m.gr = std::sqrt (0.5f * (1 + pn));
        }
    }
    struct Mode { float b0 = 0, a1 = 0, a2 = 0, y1 = 0, y2 = 0, gl = 0.7f, gr = 0.7f; };
    Mode modes[kModes]; float lastKey = -1; std::atomic<bool> kick { false }; TriggerGen trig;
    Param *noteP, *modelP, *decayP, *brightP, *inharm, *clickP, *div, *mixP, *gainP;
};
} // namespace gx
