// =============================================================================
//  Randomize.h  —  musical randomisers for modules, loopers and the patch.
//  Everything stays in "safe" ranges: no volume jumps, no runaway feedback,
//  no accidental record arming.
// =============================================================================
#pragma once
#include "Engine.h"

namespace gx
{
inline bool idIs (const Param& p, std::initializer_list<const char*> ids) { for (auto* i : ids) if (p.id == i) return true; return false; }
inline bool idHas (const Param& p, const char* part) { return p.id.find (part) != std::string::npos; }

// Computes random target values (returned as list param -> value) without applying them,
// so the UI can morph to them.
inline void randomTargets (Module& m, Rng& r, std::vector<std::pair<Param*, float>>& out, float amount = 1.f)
{
    for (auto& up : m.params)
    {
        Param& p = *up;
        if (p.kind == Param::Kind::Trigger) continue;
        // never touch: transport, recording, levels, zones, structural switches
        if (idIs (p, { "rec", "play", "autoplay", "autoRec", "autoPlay", "oneshot", "run", "recBars", "viewStart", "viewEnd",
                       "start", "end", "beats", "sync", "layout", "master", "source", "rndSource", "thresh", "rndThresh", "clock",
                       "click", "gate", "rec", "flat", "link" }))
            continue;
        if (idHas (p, "gain") || idHas (p, "volume") || idHas (p, "level") || idHas (p, "output") || idHas (p, "mute") || idHas (p, "solo")
            || idHas (p, "dest") || idHas (p, "busToMaster") || idIs (p, { "on1", "on2", "on3", "on4", "on5" }))
            continue;
        float v;
        if (p.kind == Param::Kind::Toggle)
        {
            if (! idIs (p, { "ts" })) continue;
            v = r.chance (0.3f) ? 1.f : 0.f;
        }
        else if (p.kind == Param::Kind::Choice)
        {
            if (idIs (p, { "rndMode" }) && m.type == "looper") v = (float) (r.chance (0.35f) ? 0 : 1 + r.integer ((int) p.choices.size() - 1));
            else v = (float) r.integer ((int) p.choices.size());
        }
        else if (idHas (p, "mix"))                     v = r.range (0.35f, 1.f);
        else if (idHas (p, "fb") || idHas (p, "feedback") || idIs (p, { "overdub", "decay", "emphasis" }))
                                                       v = p.fromNorm (r.range (0.f, 0.8f));
        else if (idIs (p, { "speed" }) && m.type == "looper")
        { static const float sp[] = { -2.f, -1.f, -0.5f, 0.5f, 1.f, 1.f, 1.f, 1.f, 2.f }; v = sp[r.integer (9)]; }
        else if (idHas (p, "pitch") || idIs (p, { "transpose" }))
        { static const float st[] = { -12.f, -7.f, -5.f, 0.f, 0.f, 0.f, 5.f, 7.f, 12.f }; v = clampf (st[r.integer (9)], p.minV, p.maxV); }
        else if (idIs (p, { "bits" }))                 v = r.chance (0.6f) ? 24.f : r.range (5.f, 16.f);
        else if (idIs (p, { "srate" }))                v = r.chance (0.6f) ? 1.f : r.range (0.15f, 0.8f);
        else if (idIs (p, { "loCut" }))                v = r.chance (0.6f) ? p.minV : p.fromNorm (r.range (0.f, 0.5f));
        else if (idIs (p, { "hiCut" }))                v = r.chance (0.6f) ? p.maxV : p.fromNorm (r.range (0.5f, 1.f));
        else if (idHas (p, "eq") || p.unit == "dB")    v = r.range (-6.f, 4.f);
        else if (idIs (p, { "drive" }))                v = p.fromNorm (r.range (0.f, 0.6f));
        else                                           v = p.fromNorm (r.uni());
        // amount < 1: move only part of the way
        v = p.get() + (v - p.get()) * amount;
        if (p.kind != Param::Kind::Continuous) v = std::round (v);
        out.push_back ({ &p, v });
    }
}

inline void randomizeModule (Module& m, Rng& r, float amount = 1.f)
{
    std::vector<std::pair<Param*, float>> t; randomTargets (m, r, t, amount);
    for (auto& [p, v] : t) p->set (v);
}

// Random loop region snapped to the looper's grid
inline void randomLoopRegion (Module& looper, Rng& r)
{
    static const int grid[] = { 1, 2, 4, 8, 16, 32, 64 };
    auto* g = looper.findParam ("grid"); if (! g) return;
    const int n = grid[std::clamp (g->effInt(), 0, 6)];
    const int len = 1 << r.integer (3);                  // 1, 2 or 4 parts
    const int startPart = r.integer (std::max (1, n - std::min (n, len) + 1));
    looper.findParam ("start")->set ((float) startPart / (float) n);
    looper.findParam ("end")->set ((float) std::min (n, startPart + len) / (float) n);
}

inline const std::vector<std::string>& fxNames()
{
    static const std::vector<std::string> fx { "Grainy", "Harmony", "Dual Spectral Delay", "Spectral Beauty", "Fluffy Clouds", "Muug Filter", "Echogeek",
                                               "Electronic Dysphemia", "Dirty Friend", "Disgregator", "CD Skipper", "Flicker", "Modal Resonator" };
    return fx;
}

// FX dice for ONE loop track: removes the track's previous chain and puts 1-2 random
// effects between Looper <i> and its mixer channel. Only effects no other track uses
// are picked, so tracks never steal each other's effects and no feedback loop appears.
// chain: in = the chain this track had, out = the new one (empty = dry).
inline void randomFxChain (Engine& e, int looper, Rng& r, std::vector<std::string>& chain, bool dry = false)
{
    const int S = e.numSources(), D = e.numDests();
    for (auto& f : chain)
    {
        const int s = e.findSource (f), d = e.findDest (f);
        for (int k = 0; k < D; ++k) e.setConnection (s, k, 0.f);
        for (int k = 0; k < S; ++k) e.setConnection (k, d, 0.f);
    }
    const std::string me = "Looper " + std::to_string (looper + 1), ch = "Mixer Ch " + std::to_string (looper + 1);
    const int ls = e.findSource (me);
    for (int k = 0; k < D; ++k) e.setConnection (ls, k, 0.f);
    chain.clear();
    if (! dry)
    {
        std::vector<int> freeIdx;
        const auto& fx = fxNames();
        for (int i = 0; i < (int) fx.size(); ++i)
        {
            const int d = e.findDest (fx[(size_t) i]), s = e.findSource (fx[(size_t) i]);
            bool used = false;
            for (int k = 0; k < S && ! used; ++k) used = e.getConnection (k, d) > 0;
            for (int k = 0; k < D && ! used; ++k) used = e.getConnection (s, k) > 0;
            if (! used) freeIdx.push_back (i);
        }
        const int n = std::min ((int) freeIdx.size(), 1 + r.integer (2));
        for (int k = 0; k < n; ++k)
        {
            const int pick = r.integer ((int) freeIdx.size());
            chain.push_back (fx[(size_t) freeIdx[(size_t) pick]]);
            freeIdx.erase (freeIdx.begin() + pick);
        }
    }
    std::string prev = me;
    for (auto& f : chain)
    {
        e.setConnection (e.findSource (prev), e.findDest (f), 1.f);
        if (auto* m = e.modules[(size_t) e.sourceModule (e.findSource (f))].get())
        {
            randomizeModule (*m, r);
            if (auto* mix = m->findParam ("mix")) mix->set (r.range (0.5f, 1.f));
            if (m->type == "grainy") m->findParam ("source")->set ((float) (looper + 1));  // grain this track's own sample
        }
        prev = f;
    }
    e.setConnection (e.findSource (prev), e.findDest (ch), 1.f);
}

// Random but always audible patch: every playing looper -> 0..2 effects -> its mixer channel -> master
inline void randomPatch (Engine& e, Rng& r)
{
    e.clearMatrix();
    const auto& fx = fxNames();
    for (int i = 0; i < 6; ++i)
    {
        auto* lp = e.bank.loopers[(size_t) i];
        if (! lp->buffer() || lp->buffer()->length < 2) continue;
        std::string prev = "Looper " + std::to_string (i + 1);
        const int chainLen = r.integer (3);
        int lastIdx = -1;   // chains only move "forward" through the fx list => never a feedback cycle
        for (int k = 0; k < chainLen && lastIdx < (int) fx.size() - 1; ++k)
        {
            const int idx = lastIdx + 1 + r.integer ((int) fx.size() - lastIdx - 1);
            const std::string& f = fx[(size_t) idx];
            e.setConnection (e.findSource (prev), e.findDest (f), r.range (0.6f, 1.f));
            prev = f; lastIdx = idx;
        }
        e.setConnection (e.findSource (prev), e.findDest ("Mixer Ch " + std::to_string (i + 1)), 1.f);
        if (r.chance (0.25f)) e.setConnection (e.findSource ("Looper " + std::to_string (i + 1)), e.findDest ("Mixer Ch " + std::to_string (i + 1)), 0.6f); // dry blend
    }
    e.setConnection (e.findSource ("Mixer Master"), 0, 1.f);
}
} // namespace gx
