// =============================================================================
//  Engine.h  —  the whole audio engine: modules, ONE routing matrix, clocks,
//  modulation, master section. JUCE-free and realtime-safe.
// =============================================================================
#pragma once
#include "../modules/FxMix.h"
#include "Descriptions.h"

namespace gx
{
// Stochastic clock generator (Gleetchlab 2021 "Double Stochastic Clock")
struct StochasticClock
{
    std::atomic<float> rateHz { 2.f }, chaos { 0.5f }; std::atomic<bool> on { true };
    double countdown = 0;
    void run (Rng& r, double sr, float* flags, int n)
    {
        std::fill_n (flags, n, 0.f);
        if (! on.load()) return;
        for (int i = 0; i < n; ++i)
            if (--countdown <= 0)
            {
                flags[i] = 1.f;
                const double mean = sr / std::max (0.01f, rateHz.load());
                const float c = chaos.load();
                // blend between a regular pulse and an exponential (Poisson) interval
                const double expo = -std::log (std::max (1e-6f, r.uni())) * mean;
                countdown = std::max (8.0, mean * (1.0 - c) + expo * c);
            }
    }
};

// Global modulation sources assignable to ANY parameter
struct ModSource
{
    enum Kind { LfoSine, LfoTri, LfoSquare, SampleHold, Drunk, Envelope };
    std::atomic<int> kind { LfoSine };
    std::atomic<float> rateHz { 0.25f };
    std::atomic<int> clockDiv { 5 }; std::atomic<int> clockSrc { -1 }; // -1 = free running at rateHz
    float phase = 0, value = 0, target = 0; DrunkWalk walk;
    float display = 0;
};

struct ModSlot
{
    std::atomic<int> source { -1 }, module { -1 }, param { -1 };
    std::atomic<float> depth { 0.f }; // -1..1, normalised
};

class Engine
{
public:
    static constexpr int kHwStereoIns = 4, kHwStereoOuts = 4, kModSources = 4, kModSlots = 48, kMaxBlock = 512;

    Engine()
    {
        for (int i = 0; i < 6; ++i) { auto lp = std::make_unique<Looper> (i); bank.loopers[(size_t) i] = lp.get(); add (std::move (lp)); }
        add (std::make_unique<Grainy> (bank));
        add (std::make_unique<Harmony>());
        add (std::make_unique<SpectralDelay>());
        add (std::make_unique<SpectralBeauty>());
        add (std::make_unique<LazyDJ> (bank));
        add (std::make_unique<SpectralProcessor>());
        add (std::make_unique<FluffyClouds>());
        add (std::make_unique<Muug>());
        add (std::make_unique<Echogeek>());
        add (std::make_unique<Superlooper>());
        add (std::make_unique<Dysphemia>());
        add (std::make_unique<DirtyFriend>());
        add (std::make_unique<Disgregator>());
        add (std::make_unique<Skipper>());
        add (std::make_unique<Flicker>());
        add (std::make_unique<Resonator>());
        add (std::make_unique<Generators>());
        add (std::make_unique<TropicalMixer>());
        add (std::make_unique<Orbit>());
        add (std::make_unique<Mixer>());
        for (auto& m : modules) applyDescriptions (*m);
        buildPorts();
    }

    // ------------------------------------------------------------------ setup
    void prepare (double sr, int maxBlock)
    {
        sampleRate = sr; blockMax = std::min (maxBlock, kMaxBlock);
        for (auto& m : modules) m->prepareBase (sr, kMaxBlock);
        for (auto& p : hwIn) p.resize (kMaxBlock);
        for (auto& p : destBuf) p.resize (kMaxBlock);
        extClock.assign (kMaxBlock, 0.f); stoch[0].assign (kMaxBlock, 0.f); stoch[1].assign (kMaxBlock, 0.f);
        for (auto& c : cells) c.ramp.reset (c.target.load());
        orderDirty = true;
    }

    // ------------------------------------------------------------- matrix API
    int numSources() const { return (int) srcPorts.size(); }
    int numDests() const   { return (int) dstPorts.size(); }
    const std::string& sourceName (int s) const { return srcPorts[(size_t) s].name; }
    const std::string& destName (int d) const   { return dstPorts[(size_t) d].name; }
    int sourceModule (int s) const { return srcPorts[(size_t) s].module; }
    int destModule (int d) const   { return dstPorts[(size_t) d].module; }
    int findSource (const std::string& n) const { for (size_t i = 0; i < srcPorts.size(); ++i) if (srcPorts[i].name == n) return (int) i; return -1; }
    int findDest (const std::string& n) const   { for (size_t i = 0; i < dstPorts.size(); ++i) if (dstPorts[i].name == n) return (int) i; return -1; }

    void  setConnection (int s, int d, float gain) { if (valid (s, d)) { cell (s, d).target.store (clampf (gain, 0.f, 1.f)); matrixVersion.fetch_add (1); } }
    float getConnection (int s, int d) const       { return valid (s, d) ? cells[(size_t) (s * numDests() + d)].target.load() : 0.f; }
    float connectionLevel (int s, int d) const     { return valid (s, d) ? cells[(size_t) (s * numDests() + d)].display.load() : 0.f; }
    void  clearMatrix() { for (auto& c : cells) c.target.store (0.f); matrixVersion.fetch_add (1); }
    std::atomic<float> rampMs { 50.f };

    // ----------------------------------------------------------- module API
    std::vector<std::unique_ptr<Module>> modules;
    LooperBank bank;
    Module* findModule (const std::string& type) { for (auto& m : modules) if (m->type == type) return m.get(); return nullptr; }
    int indexOf (const Module* m) const { for (size_t i = 0; i < modules.size(); ++i) if (modules[i].get() == m) return (int) i; return -1; }

    // ---------------------------------------------------------- global state
    std::atomic<float> bpm { 120.f }, masterGain { 0.9f };
    std::atomic<bool>  running { true }, limiter { true };
    std::atomic<int>   extClockInput { -1 }; std::atomic<float> extClockThresh { 0.3f };
    std::atomic<bool>  monoIn[kHwStereoIns] { {false}, {false}, {false}, {false} };
    StochasticClock    stochClock[2];
    ModSource          modSrc[kModSources];
    ModSlot            modSlots[kModSlots];
    float masterMeter[2] {}; std::atomic<float> cpuLoad { 0.f };
    double beatPosition() const { return beatPos; }

    // Optional realtime tap for recorders: called with the master output
    std::function<void (const float* l, const float* r, int n)> masterTap;

    // ---------------------------------------------------------------- audio
    void process (const float* const* in, int numIn, float* const* out, int numOut, int n)
    {
        for (int off = 0; off < n; off += blockMax)
        {
            const int len = std::min (blockMax, n - off);
            const float* inSub[16] {}; float* outSub[16] {};
            for (int c = 0; c < std::min (numIn, 16); ++c) inSub[c] = in[c] ? in[c] + off : nullptr;
            for (int c = 0; c < std::min (numOut, 16); ++c) outSub[c] = out[c] + off;
            processBlock (inSub, std::min (numIn, 16), outSub, std::min (numOut, 16), len);
        }
    }

private:
    struct SrcPort { std::string name; int module = -1, port = 0; };  // module -1 => hardware input `port`
    struct DstPort { std::string name; int module = -1, port = 0; };  // module -1 => master(0) / direct outs (1..4)
    struct Cell { std::atomic<float> target { 0.f }, display { 0.f }; LinearRamp ramp; };

    void add (std::unique_ptr<Module> m) { modules.push_back (std::move (m)); }
    bool valid (int s, int d) const { return s >= 0 && d >= 0 && s < numSources() && d < numDests(); }
    Cell& cell (int s, int d) { return cells[(size_t) (s * numDests() + d)]; }

    void buildPorts()
    {
        for (int i = 0; i < kHwStereoIns; ++i) srcPorts.push_back ({ "Audio In " + std::to_string (i * 2 + 1) + "/" + std::to_string (i * 2 + 2), -1, i });
        for (size_t m = 0; m < modules.size(); ++m)
            for (size_t p = 0; p < modules[m]->outs.size(); ++p)
                srcPorts.push_back ({ modules[m]->name + (modules[m]->outs.size() > 1 ? " " + modules[m]->outNames[p] : ""), (int) m, (int) p });
        dstPorts.push_back ({ "MASTER", -1, 0 });
        for (size_t m = 0; m < modules.size(); ++m)
            for (size_t p = 0; p < modules[m]->ins.size(); ++p)
                dstPorts.push_back ({ modules[m]->name + (modules[m]->ins.size() > 1 ? " " + modules[m]->inNames[p] : ""), (int) m, (int) p });
        for (int i = 0; i < kHwStereoOuts; ++i) dstPorts.push_back ({ "Direct Out " + std::to_string (i * 2 + 1) + "/" + std::to_string (i * 2 + 2), -1, 1 + i });
        cells = std::vector<Cell> ((size_t) (srcPorts.size() * dstPorts.size()));
        hwIn.resize (kHwStereoIns); destBuf.resize (1 + kHwStereoOuts);
        order.resize (modules.size()); for (size_t i = 0; i < order.size(); ++i) order[i] = (int) i;
        sleepCounter.assign (modules.size(), 0);
        activeBySrc.resize (srcPorts.size());
        incoming.assign (dstPorts.size(), {});
        for (auto& v : incoming) v.reserve (srcPorts.size());
        indeg.assign (modules.size(), 0);
    }

    // Topological order over active connections; feedback edges are tolerated
    // (the later module then reads the previous block => 1-block delay, like Max).
    void rebuildOrder()
    {
        const int M = (int) modules.size(), D = numDests(), S = numSources();
        for (auto& v : incoming) v.clear();
        for (int d = 0; d < D; ++d)
            for (int s = 0; s < S; ++s)
            {
                auto& c = cells[(size_t) (s * D + d)];
                if (c.target.load() > 0.f || c.ramp.current > 0.f || c.ramp.isRamping()) incoming[(size_t) d].push_back (s);
                else c.display.store (0.f, std::memory_order_relaxed);   // no stale pins in the UI
            }
        std::fill (indeg.begin(), indeg.end(), 0);
        // adjacency module->module via ports
        auto forEachEdge = [&] (auto&& fn) {
            for (int d = 0; d < D; ++d) { const int dm = dstPorts[(size_t) d].module; if (dm < 0) continue;
                for (int s : incoming[(size_t) d]) { const int sm = srcPorts[(size_t) s].module; if (sm >= 0 && sm != dm) fn (sm, dm); } } };
        forEachEdge ([&] (int, int dm) { ++indeg[(size_t) dm]; });
        order.clear(); placed.assign ((size_t) M, 0);
        for (int pass = 0; (int) order.size() < M && pass < M + 1; ++pass)
        {
            bool progressed = false;
            for (int m = 0; m < M; ++m)
                if (! placed[(size_t) m] && indeg[(size_t) m] == 0)
                {
                    placed[(size_t) m] = 1; order.push_back (m); progressed = true;
                    forEachEdge ([&] (int sm, int dm) { if (sm == m) --indeg[(size_t) dm]; });
                }
            if (! progressed) // cycle: place the lowest-index remaining module and continue
                for (int m = 0; m < M; ++m) if (! placed[(size_t) m])
                {
                    placed[(size_t) m] = 1; order.push_back (m);
                    forEachEdge ([&] (int sm, int dm) { if (sm == m) --indeg[(size_t) dm]; });
                    break;
                }
        }
        orderDirty = false;
    }

    void gatherInto (int d, AudioPort& dst, int n, float rampSamples)
    {
        dst.clear (n);
        const int D = numDests();
        for (int s : incoming[(size_t) d])
        {
            auto& c = cells[(size_t) (s * D + d)];
            const float tgt = c.target.load (std::memory_order_relaxed);
            if (tgt != c.ramp.target) c.ramp.set (tgt, (int) rampSamples);
            if (c.ramp.current == 0.f && ! c.ramp.isRamping()) { c.display.store (0.f); continue; }
            const AudioPort& sp = srcPort (s);
            for (int i = 0; i < n; ++i)
            {
                const float g = c.ramp.next();
                dst.l[(size_t) i] += sp.l[(size_t) i] * g; dst.r[(size_t) i] += sp.r[(size_t) i] * g;
            }
            c.display.store (c.ramp.current, std::memory_order_relaxed);
        }
    }
    const AudioPort& srcPort (int s) const
    {
        const auto& p = srcPorts[(size_t) s];
        return p.module < 0 ? hwIn[(size_t) p.port] : modules[(size_t) p.module]->outs[(size_t) p.port];
    }

    void runModulation (const Transport& t, int n)
    {
        for (int k = 0; k < kModSources; ++k)
        {
            auto& m = modSrc[k];
            const float inc = m.rateHz.load() * (float) n / (float) sampleRate;
            const int src = m.clockSrc.load();
            bool tick = false;
            if (src >= 0) modTrig[k].run (t, src, m.clockDiv.load(), 0.2f, nullptr, n, [&] (int) { tick = true; });
            else { const float before = m.phase; m.phase += inc; if (m.phase >= 1.f) { m.phase -= std::floor (m.phase); tick = true; } (void) before; }
            switch (m.kind.load())
            {
                case ModSource::LfoSine:   if (src >= 0) { m.phase += inc; m.phase -= std::floor (m.phase); } m.value = std::sin (kTwoPi * m.phase); break;
                case ModSource::LfoTri:    if (src >= 0) { m.phase += inc; m.phase -= std::floor (m.phase); } m.value = 4.f * std::fabs (m.phase - 0.5f) - 1.f; break;
                case ModSource::LfoSquare: if (src >= 0) { m.phase += inc; m.phase -= std::floor (m.phase); } m.value = m.phase < 0.5f ? 1.f : -1.f; break;
                case ModSource::SampleHold: if (tick) m.value = rng.bi(); break;
                case ModSource::Drunk:     if (tick) m.target = m.walk.step (rng, 0.15f) * 2.f - 1.f; m.value += (m.target - m.value) * 0.05f; break;
                default: break;
            }
            m.display = m.value;
        }
        for (auto& m : modules) for (auto& p : m->params) p->modOffset = 0.f;
        for (auto& slot : modSlots)
        {
            const int s = slot.source.load(), mi = slot.module.load(), pi = slot.param.load();
            if (s < 0 || s >= kModSources || mi < 0 || mi >= (int) modules.size()) continue;
            auto& ps = modules[(size_t) mi]->params; if (pi < 0 || pi >= (int) ps.size()) continue;
            ps[(size_t) pi]->modOffset += modSrc[s].value * slot.depth.load() * 0.5f;
        }
    }

    void processBlock (const float** in, int numIn, float** out, int numOut, int n)
    {
        for (int c = 0; c < numOut; ++c) std::fill_n (out[c], n, 0.f);
        if (! running.load()) return;

        // transport + clocks
        Transport t; t.sampleRate = sampleRate; t.bpm = std::max (20.f, bpm.load()); t.beatPos = beatPos; t.blockSize = n;
        for (int i = 0; i < kHwStereoIns; ++i)
        {
            const float* l = (i * 2 < numIn) ? in[i * 2] : nullptr; const float* r = (i * 2 + 1 < numIn) ? in[i * 2 + 1] : nullptr;
            auto& p = hwIn[(size_t) i];
            for (int k = 0; k < n; ++k) { p.l[(size_t) k] = l ? l[k] : 0.f; p.r[(size_t) k] = monoIn[i].load() ? p.l[(size_t) k] : (r ? r[k] : 0.f); }
        }
        std::fill_n (extClock.data(), n, 0.f);
        if (const int ec = extClockInput.load(); ec >= 0 && ec < numIn && in[ec])
        {
            const float th = extClockThresh.load();
            for (int k = 0; k < n; ++k) { const float a = std::fabs (in[ec][k]); if (! extHigh && a > th) { extClock[(size_t) k] = 1.f; extHigh = true; } else if (extHigh && a < th * 0.5f) extHigh = false; }
        }
        stochClock[0].run (rng, sampleRate, stoch[0].data(), n);
        stochClock[1].run (rng, sampleRate, stoch[1].data(), n);
        t.extClock = extClock.data(); t.stochClock[0] = stoch[0].data(); t.stochClock[1] = stoch[1].data();

        runModulation (t, n);

        const int ver = matrixVersion.load();
        if (ver != lastVersion || orderDirty || anyRamping) { lastVersion = ver; rebuildOrder(); }
        const float rampSamples = rampMs.load() * 0.001f * (float) sampleRate;

        // modules in dependency order
        for (int mi : order)
        {
            auto& m = *modules[(size_t) mi];
            bool gotInput = false;
            for (size_t p = 0; p < m.ins.size(); ++p)
            {
                const int d = destIndex (mi, (int) p);
                gatherInto (d, m.ins[p], n, rampSamples);
                if (! incoming[(size_t) d].empty()) gotInput = true;
            }
            m.hasInput = gotInput;
            auto& sc = sleepCounter[(size_t) mi];
            if (gotInput) sc = 0; else sc += n;
            const bool awake = m.enabled.load() && (gotInput || m.alwaysRun() || sc < m.tailSamples() + n);
            if (awake) { m.process (t, n); sleeping[(size_t) mi] = false; }
            else if (! sleeping[(size_t) mi]) { for (auto& o : m.outs) o.clear (kMaxBlock); m.meter[0] = m.meter[1] = 0; sleeping[(size_t) mi] = true; }
        }
        const bool wasRamping = anyRamping;
        anyRamping = false;
        for (auto& c : cells) if (c.ramp.isRamping()) { anyRamping = true; break; }
        if (wasRamping && ! anyRamping) orderDirty = true;   // drop faded-out connections from the graph

        // master + direct outs
        for (int d = 0; d < 1 + kHwStereoOuts; ++d) gatherInto (masterDest (d), destBuf[(size_t) d], n, rampSamples);
        auto& M = destBuf[0]; const float mg = masterGain.load(); const bool lim = limiter.load();
        float pl = 0, pr = 0;
        for (int k = 0; k < n; ++k)
        {
            float l = M.l[(size_t) k] * mg, r = M.r[(size_t) k] * mg;
            if (lim) { l = softClip (l); r = softClip (r); }
            M.l[(size_t) k] = l; M.r[(size_t) k] = r;
            pl = std::max (pl, std::fabs (l)); pr = std::max (pr, std::fabs (r));
        }
        masterMeter[0] = std::max (pl, masterMeter[0] * 0.9f); masterMeter[1] = std::max (pr, masterMeter[1] * 0.9f);
        if (numOut > 0) std::copy_n (M.l.data(), n, out[0]);
        if (numOut > 1) std::copy_n (M.r.data(), n, out[1]);
        for (int o = 0; o < kHwStereoOuts; ++o)
        {
            auto& D = destBuf[(size_t) (1 + o)];
            if (o * 2 < numOut)     for (int k = 0; k < n; ++k) out[o * 2][k] += D.l[(size_t) k];
            if (o * 2 + 1 < numOut) for (int k = 0; k < n; ++k) out[o * 2 + 1][k] += D.r[(size_t) k];
        }
        if (masterTap) masterTap (M.l.data(), M.r.data(), n);
        beatPos += n / t.samplesPerBeat();
    }

    static float softClip (float x) { const float a = std::fabs (x); return a < 0.9f ? x : (x > 0 ? 1.f : -1.f) * (0.9f + 0.1f * fastTanh ((a - 0.9f) * 10.f)); }
    int destIndex (int module, int port) const
    {
        // destinations are laid out: MASTER, module ports in order, direct outs
        int idx = 1;
        for (int m = 0; m < module; ++m) idx += (int) modules[(size_t) m]->ins.size();
        return idx + port;
    }
    int masterDest (int k) const { return k == 0 ? 0 : numDests() - kHwStereoOuts + (k - 1); }

    std::vector<SrcPort> srcPorts; std::vector<DstPort> dstPorts; std::vector<Cell> cells;
    std::vector<AudioPort> hwIn, destBuf; std::vector<float> extClock, stoch[2];
    std::vector<int> order, sleepCounter, indeg; std::vector<char> placed, sleeping = std::vector<char> (64, 0);
    std::vector<std::vector<int>> incoming; std::vector<std::vector<int>> activeBySrc;
    TriggerGen modTrig[kModSources];
    std::atomic<int> matrixVersion { 0 }; int lastVersion = -1; bool orderDirty = true, anyRamping = false, extHigh = false;
    double sampleRate = 48000, beatPos = 0; int blockMax = 512; Rng rng { 12345 };
};
} // namespace gx
