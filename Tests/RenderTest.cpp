// Offline render test for every module of the engine.
// Builds a test loop in Looper 1, patches Looper 1 -> <module> -> MASTER,
// renders a few seconds and checks for NaN/Inf, silence and clipping.
#include "../Source/core/Engine.h"
#include "../Source/core/Demo.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>
#include <set>

using namespace gx;

static void writeWav (const std::string& path, const std::vector<float>& l, const std::vector<float>& r, int sr)
{
    std::ofstream f (path, std::ios::binary);
    const uint32_t n = (uint32_t) l.size(), dataBytes = n * 4;
    auto w32 = [&] (uint32_t v) { f.write ((const char*) &v, 4); };
    auto w16 = [&] (uint16_t v) { f.write ((const char*) &v, 2); };
    f.write ("RIFF", 4); w32 (36 + dataBytes); f.write ("WAVEfmt ", 8); w32 (16); w16 (1); w16 (2); w32 ((uint32_t) sr); w32 ((uint32_t) sr * 4); w16 (4); w16 (16);
    f.write ("data", 4); w32 (dataBytes);
    for (uint32_t i = 0; i < n; ++i) { w16 ((uint16_t) (int16_t) (clampf (l[i], -1, 1) * 32767)); w16 ((uint16_t) (int16_t) (clampf (r[i], -1, 1) * 32767)); }
}

static std::unique_ptr<SampleBuffer> makeTestLoop (double sr)
{
    const int len = (int) (sr * 2.0); // 2 s, 120 bpm, 1 bar
    auto b = SampleBuffer::makeEmpty (len, sr); b->length = len; b->name = "test loop";
    Rng r (7);
    for (int i = 0; i < len; ++i)
    {
        const double t = i / sr; const double beat = t * 2.0; const double ph = beat - std::floor (beat);
        float kick = (float) (std::sin (kTwoPi * 55.0 * t * (1 + 2 * std::exp (-ph * 30))) * std::exp (-ph * 8));
        const double eighth = t * 4.0 - std::floor (t * 4.0);
        float hat = r.bi() * (float) std::exp (-eighth * 60) * 0.3f;
        float pad = 0.15f * (float) (std::sin (kTwoPi * 220 * t) + 0.5 * std::sin (kTwoPi * 330.5 * t) + 0.3 * std::sin (kTwoPi * 440.7 * t));
        b->l[(size_t) i] = 0.6f * kick + hat + pad; b->r[(size_t) i] = 0.6f * kick + hat * 0.7f + pad;
    }
    return b;
}

struct Stats { bool nan = false; float peak = 0; double rms = 0; };

static Stats render (Engine& e, int seconds, const std::string& wavName, double sr, const std::vector<float>* liveIn = nullptr)
{
    const int block = 256, total = (int) (sr * seconds);
    std::vector<float> L, R; L.reserve ((size_t) total); R.reserve ((size_t) total);
    std::vector<float> ol (block), orr (block), il (block, 0.f), ir (block, 0.f);
    Stats s;
    for (int pos = 0; pos < total; pos += block)
    {
        for (int i = 0; i < block; ++i) { const float v = liveIn ? (*liveIn)[(size_t) ((pos + i) % liveIn->size())] : 0.f; il[(size_t) i] = v; ir[(size_t) i] = v; }
        const float* in[2] = { il.data(), ir.data() }; float* out[2] = { ol.data(), orr.data() };
        e.process (in, 2, out, 2, block);
        for (int i = 0; i < block; ++i)
        {
            const float a = ol[(size_t) i], b = orr[(size_t) i];
            if (! std::isfinite (a) || ! std::isfinite (b)) s.nan = true;
            s.peak = std::max ({ s.peak, std::fabs (a), std::fabs (b) }); s.rms += (double) a * a + (double) b * b;
            L.push_back (a); R.push_back (b);
        }
    }
    s.rms = std::sqrt (s.rms / (2.0 * L.size()));
    if (! wavName.empty()) writeWav ("out/" + wavName + ".wav", L, R, (int) sr);
    return s;
}

static int failures = 0;
static void report (const std::string& name, const Stats& s, bool expectSound = true)
{
    const bool ok = ! s.nan && s.peak <= 1.0001f && (! expectSound || s.rms > 1e-4);
    if (! ok) ++failures;
    std::printf ("%-28s %s  peak %.3f  rms %.4f%s\n", name.c_str(), ok ? "OK  " : "FAIL", s.peak, s.rms, s.nan ? "  NaN!" : "");
}

int main()
{
    const double sr = 48000;
    auto setP = [] (Module* m, const char* id, float v) { if (auto* p = m->findParam (id)) p->set (v); else std::printf ("  !! missing param %s.%s\n", m->type.c_str(), id); };

    // ---- 1) every processor fed by Looper 1
    const char* fx[] = { "grainy", "harmony", "specdelay", "specbeauty", "clouds", "muug", "echogeek", "superlooper", "dysphemia", "dirty",
                         "disgregator", "skipper", "flicker", "resonator", "tropical", "orbit", "mixer", "vocoder" };
    for (const char* type : fx)
    {
        Engine e; e.prepare (sr, 256);
        e.bank.loopers[0]->slot().post (makeTestLoop (sr));
        auto* m = e.findModule (type);
        const int L1 = e.findSource ("Looper 1");
        // connect looper 1 to every input port of the module, module outputs to master
        for (int d = 0; d < e.numDests(); ++d) if (e.destModule (d) == e.indexOf (m)) e.setConnection (L1, d, 1);
        for (int s = 0; s < e.numSources(); ++s) if (e.sourceModule (s) == e.indexOf (m)) e.setConnection (s, 0, 1);
        if (std::string (type) == "clouds") { setP (m, "rec", 1); render (e, 2, "", sr); setP (m, "rec", 0); }
        if (std::string (type) == "superlooper") { setP (m, "rec", 1); render (e, 1, "", sr); setP (m, "rec", 1); }
        if (std::string (type) == "resonator") setP (m, "click", 1);
        if (std::string (type) == "tropical") { setP (m, "a1", 0.2f); setP (m, "a2", -0.1f); }
        if (std::string (type) == "skipper") setP (m, "prob", 90);
        if (std::string (type) == "dysphemia") setP (m, "prob", 90);
        report (type, render (e, 6, type, sr));
    }

    // ---- 2) Looper features
    {
        Engine e; e.prepare (sr, 256);
        auto* lp = e.bank.loopers[0]; lp->slot().post (makeTestLoop (sr));
        e.setConnection (e.findSource ("Looper 1"), 0, 1);
        setP (lp, "rndMode", 1); setP (lp, "rndProb", 80); setP (lp, "rndSize", 180);
        report ("looper random drunk", render (e, 6, "looper_random", sr));
        setP (lp, "rndMode", 0); setP (lp, "speed", -0.75f);
        report ("looper reverse 0.75", render (e, 4, "looper_reverse", sr));
        setP (lp, "speed", 0.5f); setP (lp, "ts", 1); setP (lp, "pitch", 7);
        report ("looper stretch+pitch", render (e, 4, "looper_stretch", sr));
        setP (lp, "ts", 0); setP (lp, "speed", 1); setP (lp, "bits", 6); setP (lp, "srate", 0.15f); setP (lp, "hiCut", 3000);
        report ("looper crush+gate", render (e, 3, "looper_crush", sr));
    }
    // ---- 3) live recording: first take sets the loop length, then autoplay
    {
        Engine e; e.prepare (sr, 256);
        auto* lp = e.bank.loopers[1];
        e.setConnection (e.findSource ("Audio In 1/2"), e.findDest ("Looper 2"), 1);
        e.setConnection (e.findSource ("Looper 2"), 0, 1);
        std::vector<float> sine ((size_t) sr); for (size_t i = 0; i < sine.size(); ++i) sine[i] = 0.3f * std::sin (kTwoPi * 330.f * (float) i / (float) sr) * (i % 24000 < 12000 ? 1.f : 0.2f);
        setP (lp, "rec", 1); render (e, 2, "", sr, &sine); setP (lp, "rec", 0);
        e.setConnection (e.findSource ("Audio In 1/2"), e.findDest ("Looper 2"), 0);
        auto st = render (e, 3, "looper_livetake", sr);
        report ("looper live take", st);
        std::printf ("  take length %.2f s\n", lp->buffer()->length / sr);
    }
    // ---- 3b) bars: REC 2 bars starts on the next bar, stops itself, syncs
    {
        Engine e; e.prepare (sr, 256); e.bpm = 100.f;
        auto* lp = e.bank.loopers[2];
        e.setConnection (e.findSource ("Audio In 1/2"), e.findDest ("Looper 3"), 1);
        e.setConnection (e.findSource ("Looper 3"), 0, 1);
        std::vector<float> sine ((size_t) sr); for (size_t i = 0; i < sine.size(); ++i) sine[i] = 0.3f * std::sin (kTwoPi * 220.f * (float) i / (float) sr);
        render (e, 1, "", sr, &sine);                 // move the clock off the bar line
        setP (lp, "recBars", 2); setP (lp, "rec", 1);
        render (e, 7, "", sr, &sine);                 // 2 bars @100 = 4.8 s (+ wait for bar)
        const double expect = 2 * 4 * 60.0 / 100.0 * sr;
        const int got = lp->buffer()->length;
        const bool ok = std::abs (got - expect) < 2 && lp->findParam ("rec")->get() < 0.5f && lp->findParam ("sync")->get() > 0.5f && lp->findParam ("beats")->get() == 8.f;
        std::printf ("%-28s %s  length %d (expected %.0f), beats %.0f, sync %d\n", "rec 2 bars + auto sync", ok ? "OK  " : "FAIL", got, expect, lp->findParam ("beats")->get(), (int) lp->findParam ("sync")->get());
        if (! ok) ++failures;
    }
    // ---- 3c) sync: a 2 s sample set to 4 beats at 90 BPM must take exactly 4 beats per cycle
    {
        Engine e; e.prepare (sr, 256); e.bpm = 90.f;
        auto* lp = e.bank.loopers[0]; lp->slot().post (makeTestLoop (sr));
        e.setConnection (e.findSource ("Looper 1"), 0, 1);
        setP (lp, "sync", 1); setP (lp, "beats", 4);
        render (e, 1, "", sr);
        // measure playhead advance over exactly one beat
        const double p0 = lp->playheadNorm();
        render (e, 0, "", sr); // no-op
        const int beatSamples = (int) std::lround (60.0 / 90.0 * sr);
        { std::vector<float> l ((size_t) beatSamples), r ((size_t) beatSamples); float* o[2] = { l.data(), r.data() }; e.process (nullptr, 0, o, 2, beatSamples); }
        double d = lp->playheadNorm() - p0; if (d < 0) d += 1.0;
        const bool ok = std::fabs (d - 0.25) < 0.01;
        std::printf ("%-28s %s  one beat moved %.4f of the loop (expected 0.25)\n", "sync to BPM", ok ? "OK  " : "FAIL", d);
        if (! ok) ++failures;
        setP (lp, "ts", 1); report ("sync + stretch", render (e, 3, "looper_sync_stretch", sr));
        setP (lp, "ts", 0); setP (lp, "rndMode", 4); setP (lp, "grid", 4); setP (lp, "rndDiv", 9);
        report ("random grid jumps", render (e, 4, "looper_grid", sr));
    }
    // ---- 4) feedback loop through the matrix + chain + ramps
    {
        Engine e; e.prepare (sr, 256);
        e.bank.loopers[0]->slot().post (makeTestLoop (sr));
        auto con = [&] (const char* a, const char* b, float g) { const int s = e.findSource (a), d = e.findDest (b); if (s < 0 || d < 0) std::printf ("  !! port %s -> %s\n", a, b); e.setConnection (s, d, g); };
        con ("Looper 1", "Grainy", 1); con ("Grainy", "Echogeek", 1); con ("Echogeek", "Harmony", 0.6f); con ("Harmony", "Echogeek", 0.5f);
        con ("Echogeek", "Mixer Ch 1", 1); con ("Mixer Master", "MASTER", 1);
        report ("feedback chain", render (e, 8, "feedback_chain", sr));
    }
    // ---- 5) modulation matrix: LFO -> Muug cutoff
    {
        Engine e; e.prepare (sr, 256);
        e.bank.loopers[0]->slot().post (makeTestLoop (sr));
        auto* mu = e.findModule ("muug");
        e.setConnection (e.findSource ("Looper 1"), e.findDest ("Muug Filter"), 1);
        e.setConnection (e.findSource ("Muug Filter"), 0, 1);
        e.modSrc[0].kind = ModSource::LfoTri; e.modSrc[0].rateHz = 0.5f;
        e.modSlots[0].source = 0; e.modSlots[0].module = e.indexOf (mu); e.modSlots[0].param = 0; e.modSlots[0].depth = 0.8f;
        report ("mod lfo->muug cutoff", render (e, 4, "mod_muug", sr));
    }
    // ---- 6) CPU: everything on, chained
    {
        Engine e; e.prepare (sr, 512);
        for (int k = 0; k < 6; ++k) e.bank.loopers[(size_t) k]->slot().post (makeTestLoop (sr));
        int prev = e.findSource ("Looper 1");
        for (auto& m : e.modules)
        {
            if (m->type == "looper" || m->type == "mixer") continue;
            for (int d = 0; d < e.numDests(); ++d) if (e.destModule (d) == e.indexOf (m.get())) e.setConnection (prev, d, 0.7f);
            for (int s = 0; s < e.numSources(); ++s) if (e.sourceModule (s) == e.indexOf (m.get())) { prev = s; break; }
        }
        e.setConnection (prev, 0, 1);
        setP (e.findModule ("lazydj"), "run", 1); setP (e.findModule ("generators"), "run", 1);
        const auto t0 = std::chrono::steady_clock::now();
        auto st = render (e, 10, "everything", sr);
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        report ("everything chained", st);
        std::printf ("  CPU: %.1f%% of one core for all %zu modules (10 s audio in %.2f s)\n", secs / 10.0 * 100.0, e.modules.size(), secs);
    }
    // ---- 7) demo: every scene must sound, stay finite and below clipping
    {
        Engine e; e.prepare (sr, 256); e.bpm = (float) demo::kBpm;
        auto smp = demo::makeSamples (sr);
        for (int i = 0; i < 6; ++i) e.bank.loopers[(size_t) i]->slot().post (std::move (smp[(size_t) i]));
        render (e, 0, "", sr);
        Rng r (3);
        for (int k = 0; k < 10; ++k)
        {
            demo::setupScene (e, k, r);
            report (std::string ("demo ") + std::to_string (k + 1) + " " + demo::scenes()[(size_t) k].name, render (e, 6, "demo_" + std::to_string (k + 1), sr));
        }
        // random module + random patch stress: 20 rounds
        bool bad = false; float peak = 0;
        for (int round = 0; round < 20; ++round)
        {
            for (auto& m : e.modules) if (m->type != "mixer") randomizeModule (*m, r);
            randomPatch (e, r);
            auto st = render (e, 1, "", sr); bad |= st.nan; peak = std::max (peak, st.peak);
        }
        // FX dice per track: chains must stay disjoint, audible and finite
        {
            std::vector<std::string> chains[6]; bool okFx = true, disjoint = true;
            for (int round = 0; round < 12; ++round)
            {
                for (int i = 0; i < 6; ++i) randomFxChain (e, i, r, chains[i], round == 11 && i == 0);
                std::set<std::string> seen;
                for (auto& c : chains) for (auto& f : c) { if (seen.count (f)) disjoint = false; seen.insert (f); }
                auto st = render (e, 1, "", sr); okFx &= ! st.nan && st.peak <= 1.0001f && st.rms > 1e-4;
            }
            const bool ok = okFx && disjoint && chains[0].empty();
            std::printf ("%-28s %s  12 rounds x 6 tracks, disjoint %d, dry works %d\n", "FX dice per track", ok ? "OK  " : "FAIL", (int) disjoint, (int) chains[0].empty());
            if (! ok) ++failures;
        }
        std::printf ("%-28s %s  20 rounds, peak %.3f%s\n", "random stress", ! bad && peak <= 1.0001f ? "OK  " : "FAIL", peak, bad ? "  NaN!" : "");
        if (bad || peak > 1.0001f) ++failures;
    }
    std::printf ("\n%s (%d failures)\n", failures == 0 ? "ALL PASSED" : "FAILURES", failures);
    return failures == 0 ? 0 : 1;
}
