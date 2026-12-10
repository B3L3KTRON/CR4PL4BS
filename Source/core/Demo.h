// =============================================================================
//  Demo.h  —  built-in demo: six synthesised loops (no external files) and ten
//  scenes that each show off a part of CR4PL4BS. JUCE-free.
// =============================================================================
#pragma once
#include "Randomize.h"

namespace gx::demo
{
constexpr double kBpm = 120.0;

struct Scene { const char* name; const char* text; };
inline const std::array<Scene, 10>& scenes()
{
    static const std::array<Scene, 10> s { {
        { "BASE GROOVE",        "Drums, bass and pad play in sync (SYNC on, 2-4 bars). Drag a loop edge or the loop body to play with it." },
        { "RANDOM LOOP POINTS", "Looper 1 jumps between grid parts (Random = Grid), Looper 2 drunk-walks, Looper 4 jumps randomly." },
        { "GRAINY CLOUDS",      "The pad is frozen into a grain cloud by GRAINY (source = Looper 3, slow scan, reverb)." },
        { "SPECTRAL",           "Bells through DUAL SPECTRAL DELAY (16 bands, own delay each), pad through SPECTRAL BEAUTY (256-band EQ)." },
        { "DUB ECHO",           "Drums + voice into ECHOGEEK (4-head drum echo), then MUUG filter with random cutoff on 1/8." },
        { "STUTTER & SKIP",     "Drums into ELECTRONIC DYSPHEMIA (stutter) and CD SKIPPER, bass through FLICKER gate." },
        { "VOCODER",            "SPECTRAL PROCESSOR: pad = carrier, voice = modulator, 16 bands, re-patchable routing." },
        { "RESONATOR",          "GENERATORS fire notes into the MODAL RESONATOR (bell), texture torn apart by the DISGREGATOR." },
        { "LAZY DJ",            "LAZY DJ auto-mixes parts of the texture, the pad is stretched to half speed (STRETCH keeps the pitch)." },
        { "CHAOS",              "Random patch, random loop modes and the stochastic clocks driving everything. Press 0 again for a new one." },
    } };
    return s;
}

// ------------------------------------------------------------- sample synthesis
inline void normalise (SampleBuffer& b, float peak = 0.8f)
{
    float m = 1e-6f; for (int i = 0; i < b.length; ++i) m = std::max ({ m, std::fabs (b.l[(size_t) i]), std::fabs (b.r[(size_t) i]) });
    const float g = peak / m; for (int i = 0; i < b.length; ++i) { b.l[(size_t) i] *= g; b.r[(size_t) i] *= g; }
}
inline std::unique_ptr<SampleBuffer> make (double sr, double beats, const char* name)
{
    const int len = (int) std::lround (beats * 60.0 / kBpm * sr);
    auto b = SampleBuffer::makeEmpty (len, sr); b->length = len; b->name = name; return b;
}
inline float noteHz (float midi) { return 440.f * std::pow (2.f, (midi - 69.f) / 12.f); }

inline std::unique_ptr<SampleBuffer> drums (double sr)
{
    auto b = make (sr, 8, "demo drums"); Rng r (11);
    const double spb = 60.0 / kBpm * sr; Biquad hp; hp.set (Biquad::Type::HighPass, sr, 7000, 0.7f); Biquad sn; sn.set (Biquad::Type::BandPass, sr, 1800, 0.8f);
    for (int i = 0; i < b->length; ++i)
    {
        const double beat = i / spb; const double t16 = beat * 4.0; const int step = (int) t16 % 32; const double ph16 = (t16 - std::floor (t16)) * spb / 4.0 / sr; // seconds into 16th
        float v = 0, vr = 0;
        const bool kick = step == 0 || step == 8 || step == 10 || step == 16 || step == 24 || step == 30;
        const double kStart = std::floor (t16) * spb / 4.0;
        if (kick) { const double t = (i - kStart) / sr; v += (float) (std::sin (kTwoPi * (45.0 * t + 120.0 * (1 - std::exp (-t * 30)) / 30.0)) * std::exp (-t * 7)) * 1.0f; }
        if (step % 8 == 4) { const double t = ph16; const float n = sn.process (r.bi()); v += (float) (n * std::exp (-t * 18) * 1.6 + std::sin (kTwoPi * 190 * t) * std::exp (-t * 30) * 0.4); }
        const float hat = hp.process (r.bi());
        const float acc = (step % 4 == 2) ? 0.5f : 0.22f;
        const float h = hat * (float) std::exp (-ph16 * (step % 4 == 2 ? 14 : 45)) * acc;
        b->l[(size_t) i] = v + h * 0.8f; vr = v + h * 1.1f; b->r[(size_t) i] = vr;
    }
    normalise (*b); return b;
}

inline std::unique_ptr<SampleBuffer> bass (double sr)
{
    auto b = make (sr, 8, "demo bass");
    const double spb = 60.0 / kBpm * sr;
    static const int notes[16] = { 33, -1, 33, 45, -1, 33, 40, -1, 29, -1, 29, 41, -1, 31, 43, 36 }; // A1 .. (A minor)
    double ph = 0; float lp1 = 0, lp2 = 0;
    for (int i = 0; i < b->length; ++i)
    {
        const double e8 = i / spb * 2.0; const int step = (int) e8 % 16; const double t = (e8 - std::floor (e8)) * spb / 2.0 / sr;
        const int n = notes[step]; float v = 0;
        if (n >= 0)
        {
            ph += noteHz ((float) n) / sr; ph -= std::floor (ph);
            const float saw = (float) (2 * ph - 1);
            const float env = (float) std::exp (-t * 6), cut = 0.02f + 0.25f * (float) std::exp (-t * 14);
            lp1 += cut * (saw - lp1); lp2 += cut * (lp1 - lp2);
            v = fastTanh (lp2 * 2.5f) * env * (t < 0.2 ? 1.f : 0.7f);
        }
        b->l[(size_t) i] = b->r[(size_t) i] = v;
    }
    normalise (*b, 0.75f); return b;
}

inline std::unique_ptr<SampleBuffer> pad (double sr)
{
    auto b = make (sr, 16, "demo pad");
    const double spb = 60.0 / kBpm * sr;
    static const int chords[4][4] = { { 57, 60, 64, 69 }, { 53, 57, 60, 65 }, { 48, 55, 60, 64 }, { 55, 59, 62, 67 } }; // Am F C G
    double ph[4][3] {}; float lpL = 0, lpR = 0;
    for (int i = 0; i < b->length; ++i)
    {
        const double beat = i / spb; const int bar = ((int) beat / 4) % 4; const double inBar = std::fmod (beat, 4.0) / 4.0;
        const float env = (float) std::min (1.0, inBar * 6.0) * (float) std::min (1.0, (1.0 - inBar) * 10.0 + 0.15);
        float l = 0, r = 0;
        for (int v = 0; v < 4; ++v)
            for (int d = 0; d < 3; ++d)
            {
                ph[v][d] += noteHz ((float) chords[bar][v]) * (1.0 + (d - 1) * 0.004) / sr; ph[v][d] -= std::floor (ph[v][d]);
                const float s = (float) (2 * ph[v][d] - 1);
                (d == 0 ? l : d == 2 ? r : l) += s * (d == 1 ? 0.5f : 1.f); if (d == 1) r += s * 0.5f;
            }
        lpL += 0.06f * (l - lpL); lpR += 0.06f * (r - lpR);
        b->l[(size_t) i] = lpL * env; b->r[(size_t) i] = lpR * env;
    }
    normalise (*b, 0.7f); return b;
}

inline std::unique_ptr<SampleBuffer> bells (double sr)
{
    auto b = make (sr, 8, "demo bells");
    const double spb = 60.0 / kBpm * sr;
    static const int arp[16] = { 69, 72, 76, 81, 76, 72, 69, 64, 65, 69, 72, 77, 72, 69, 67, 71 };
    for (int i = 0; i < b->length; ++i)
    {
        const double s16 = i / spb * 4.0; const int step = (int) s16 % 16; const double t = (s16 - std::floor (s16)) * spb / 4.0 / sr;
        const double tPrev = t + spb / 4.0 / sr; const int prev = (step + 15) % 16;
        auto bell = [&] (int note, double tt) {
            const double f = noteHz ((float) note);
            const double mod = std::sin (kTwoPi * f * 3.5 * tt) * 2.0 * std::exp (-tt * 9);
            return std::sin (kTwoPi * f * tt + mod) * std::exp (-tt * 3.5); };
        const float v = (float) (bell (arp[step], t) + 0.6 * bell (arp[prev], tPrev));
        const float pan = (step % 2) ? 0.7f : 0.3f;
        b->l[(size_t) i] = v * (1 - pan); b->r[(size_t) i] = v * pan;
    }
    normalise (*b, 0.7f); return b;
}

inline std::unique_ptr<SampleBuffer> voice (double sr)
{
    auto b = make (sr, 8, "demo voice");
    const double spb = 60.0 / kBpm * sr;
    static const float vowels[5][3] = { { 800, 1150, 2900 }, { 400, 1600, 2700 }, { 350, 1700, 2700 }, { 450, 800, 2830 }, { 325, 700, 2530 } }; // a e i o u
    static const int mel[8] = { 57, 60, 62, 60, 64, 62, 60, 55 };
    Biquad f[3]; double ph = 0; Rng r (5); int lastSyl = -1;
    for (int i = 0; i < b->length; ++i)
    {
        const double beat = i / spb; const int syl = (int) (beat * 2.0) % 16; const double t = (beat * 2.0 - std::floor (beat * 2.0)) * spb / 2.0 / sr;
        if (syl != lastSyl) { lastSyl = syl; const auto& v = vowels[(syl * 3) % 5]; for (int k = 0; k < 3; ++k) f[k].set (Biquad::Type::BandPass, sr, v[k], 8.f); }
        const bool on = (syl % 4) != 3;
        const float hz = noteHz ((float) mel[syl % 8]) * (1.f + 0.006f * (float) std::sin (kTwoPi * 5.5 * t));
        ph += hz / sr; ph -= std::floor (ph);
        const float src = (ph < 0.08 ? 1.f : -0.087f) + r.bi() * 0.05f;
        const float env = on ? (float) (std::min (1.0, t * 40) * std::exp (-t * 2.5)) : 0.f;
        const float v = (f[0].process (src) * 1.0f + f[1].process (src) * 0.6f + f[2].process (src) * 0.35f) * env;
        b->l[(size_t) i] = v; b->r[(size_t) i] = v;
    }
    normalise (*b, 0.75f); return b;
}

inline std::unique_ptr<SampleBuffer> texture (double sr)
{
    auto b = make (sr, 16, "demo texture"); Rng r (99); NoiseBank nb, nb2;
    Biquad wind[2]; float chirpPh = 0, chirpF = 0, chirpEnv = 0;
    for (int i = 0; i < b->length; ++i)
    {
        const float t = (float) (i / sr);
        if (i % 512 == 0) for (int c = 0; c < 2; ++c) wind[c].set (Biquad::Type::BandPass, sr, 300.f + 900.f * (0.5f + 0.5f * std::sin (t * 0.7f + (float) c)), 2.f);
        if (chirpEnv < 0.001f && r.chance (0.00008f)) { chirpEnv = 1.f; chirpF = r.range (1500, 4500); }
        chirpEnv *= 0.9996f; chirpF *= 0.99997f; chirpPh += chirpF / (float) sr; chirpPh -= std::floor (chirpPh);
        const float chirp = std::sin (kTwoPi * chirpPh) * chirpEnv * 0.4f;
        const float cr = nb.next (r, 4, sr) * 0.5f;
        b->l[(size_t) i] = wind[0].process (nb2.next (r, 2, sr)) * 1.5f + cr + chirp;
        b->r[(size_t) i] = wind[1].process (nb2.next (r, 2, sr)) * 1.5f + cr * 0.7f + chirp * 0.6f;
    }
    normalise (*b, 0.7f); return b;
}

inline std::array<std::unique_ptr<SampleBuffer>, 6> makeSamples (double sr)
{
    return { drums (sr), bass (sr), pad (sr), bells (sr), voice (sr), texture (sr) };
}
inline float beatsOf (int looper) { static const float b[6] = { 8, 8, 16, 8, 8, 16 }; return b[looper]; }

// --------------------------------------------------------------------- scenes
inline void P (Engine& e, const char* module, const char* id, float v)
{
    for (auto& m : e.modules) if (m->name == module || m->type == module) if (auto* p = m->findParam (id)) { p->set (v); return; }
}
inline void C (Engine& e, const char* from, const char* to, float g = 1.f) { e.setConnection (e.findSource (from), e.findDest (to), g); }

inline void resetAll (Engine& e)
{
    for (auto& m : e.modules) { for (auto& p : m->params) if (p->kind != Param::Kind::Trigger && p->id != "rec") p->set (p->defV); m->enabled = true; }
    e.clearMatrix();
    for (int i = 0; i < 6; ++i)
    {
        auto& lp = *e.bank.loopers[(size_t) i];
        lp.findParam ("sync")->set (1); lp.findParam ("beats")->set (beatsOf (i)); lp.findParam ("play")->set (0);
        lp.findParam ("volume")->set (0.55f);
        C (e, ("Looper " + std::to_string (i + 1)).c_str(), ("Mixer Ch " + std::to_string (i + 1)).c_str());
    }
    C (e, "Mixer Master", "MASTER");
}
inline void play (Engine& e, std::initializer_list<int> loopers) { for (int i : loopers) e.bank.loopers[(size_t) (i - 1)]->findParam ("play")->set (1); }

// Configure the engine for scene k (0..9). The caller stores it as a snapshot.
inline void setupScene (Engine& e, int k, Rng& r)
{
    resetAll (e);
    switch (k)
    {
        case 0: play (e, { 1, 2, 3 }); break;
        case 1:
            play (e, { 1, 2, 3, 4 });
            P (e, "Looper 1", "grid", 4); P (e, "Looper 1", "rndMode", 4); P (e, "Looper 1", "rndDiv", 9); P (e, "Looper 1", "rndProb", 70); P (e, "Looper 1", "rndSmooth", 6);
            P (e, "Looper 2", "rndMode", 1); P (e, "Looper 2", "rndDiv", 7); P (e, "Looper 2", "rndSize", 250); P (e, "Looper 2", "rndStep", 0.15f);
            P (e, "Looper 4", "rndMode", 2); P (e, "Looper 4", "rndDiv", 9); P (e, "Looper 4", "rndSize", 120); P (e, "Looper 4", "rndProb", 50);
            break;
        case 2:
            play (e, { 1, 3 }); P (e, "Looper 1", "volume", 0.45f);
            C (e, "Looper 3", "Mixer Ch 3", 0); C (e, "Grainy", "Mixer Ch 3");
            P (e, "grainy", "source", 3); P (e, "grainy", "mode", 1); P (e, "grainy", "speed", 0.08f); P (e, "grainy", "size", 220);
            P (e, "grainy", "grains", 22); P (e, "grainy", "rp", 0.25f); P (e, "grainy", "reverb", 0.55f); P (e, "grainy", "transpose", 12); P (e, "grainy", "rpitch", 0.2f);
            break;
        case 3:
            play (e, { 1, 3, 4 }); P (e, "Looper 1", "volume", 0.5f);
            C (e, "Looper 4", "Mixer Ch 4", 0); C (e, "Looper 4", "Dual Spectral Delay"); C (e, "Dual Spectral Delay", "Mixer Ch 4");
            P (e, "specdelay", "feedback", 0.6f); P (e, "specdelay", "maxTime", 1500); P (e, "specdelay", "div", 3); P (e, "specdelay", "mix", 0.7f);
            C (e, "Looper 3", "Mixer Ch 3", 0); C (e, "Looper 3", "Spectral Beauty"); C (e, "Spectral Beauty", "Mixer Ch 3");
            P (e, "specbeauty", "mode", 2); P (e, "specbeauty", "div", 5); P (e, "specbeauty", "range", 42);
            break;
        case 4:
            play (e, { 1, 2, 5 });
            C (e, "Looper 1", "Echogeek", 0.8f); C (e, "Looper 5", "Echogeek"); C (e, "Looper 5", "Mixer Ch 5", 0);
            C (e, "Echogeek", "Muug Filter"); C (e, "Muug Filter", "Mixer Ch 7");
            P (e, "echogeek", "feedback", 0.7f); P (e, "echogeek", "wow", 0.45f); P (e, "echogeek", "heads", 7); P (e, "echogeek", "mix", 1);
            P (e, "muug", "rndMode", 1); P (e, "muug", "rndDiv", 7); P (e, "muug", "emphasis", 0.65f); P (e, "muug", "cutoff", 900);
            break;
        case 5:
            play (e, { 1, 2 });
            C (e, "Looper 1", "Mixer Ch 1", 0); C (e, "Looper 1", "Electronic Dysphemia"); C (e, "Electronic Dysphemia", "CD Skipper"); C (e, "CD Skipper", "Mixer Ch 1");
            P (e, "dysphemia", "prob", 55); P (e, "dysphemia", "div", 9); P (e, "dysphemia", "pitchDrop", 0.3f);
            P (e, "skipper", "prob", 25); P (e, "skipper", "div", 9);
            C (e, "Looper 2", "Mixer Ch 2", 0); C (e, "Looper 2", "Flicker"); C (e, "Flicker", "Mixer Ch 2");
            P (e, "flicker", "div", 9); P (e, "flicker", "prob", 65);
            break;
        case 6:
            play (e, { 1, 3, 5 }); P (e, "Looper 1", "volume", 0.5f);
            C (e, "Looper 3", "Mixer Ch 3", 0); C (e, "Looper 5", "Mixer Ch 5", 0);
            C (e, "Looper 3", "Spectral Processor Carrier"); C (e, "Looper 5", "Spectral Processor Modulator"); C (e, "Spectral Processor", "Mixer Ch 3");
            P (e, "vocoder", "q", 12); P (e, "vocoder", "gain", 4.f);
            break;
        case 7:
            play (e, { 6 });
            P (e, "generators", "run", 1); P (e, "generators", "gate", 1); P (e, "generators", "div", 7); P (e, "generators", "rndPitch", 12);
            P (e, "generators", "wave", 1); P (e, "generators", "freq", 220); P (e, "generators", "release", 120);
            C (e, "Generators", "Modal Resonator"); C (e, "Modal Resonator", "Echogeek", 0.6f); C (e, "Modal Resonator", "Mixer Ch 7"); C (e, "Echogeek", "Mixer Ch 8", 0.6f);
            P (e, "resonator", "model", 2); P (e, "resonator", "decay", 3); P (e, "resonator", "mix", 1);
            C (e, "Looper 6", "Mixer Ch 6", 0.3f); C (e, "Looper 6", "Disgregator"); C (e, "Disgregator", "Mixer Ch 6");
            break;
        case 8:
            play (e, { 3, 6 });
            P (e, "lazydj", "source", 5); P (e, "lazydj", "run", 1); P (e, "lazydj", "layers", 2); C (e, "Lazy DJ", "Mixer Ch 7");
            C (e, "Looper 6", "Mixer Ch 6", 0);
            P (e, "Looper 3", "ts", 1); P (e, "Looper 3", "speed", 0.5f);
            break;
        default:
        {
            play (e, { 1, 2, 3, 4, 5, 6 });
            for (int i = 0; i < 6; ++i) { auto& lp = *e.bank.loopers[(size_t) i]; randomizeModule (lp, r, 0.6f); lp.findParam ("rndSource")->set (2 + r.integer (2)); lp.findParam ("volume")->set (0.6f); }
            for (auto& m : e.modules) if (m->type != "looper" && m->type != "mixer") randomizeModule (*m, r);
            randomPatch (e, r);
            break;
        }
    }
}
} // namespace gx::demo
