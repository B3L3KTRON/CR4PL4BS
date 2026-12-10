// =============================================================================
//  Module.h  —  parameters, clock/trigger context and the module base class
// =============================================================================
#pragma once
#include "Dsp.h"
#include <functional>
#include <string>

namespace gx
{
// -----------------------------------------------------------------------------
//  Parameter: written by UI / MIDI / OSC threads (atomic), read by audio thread.
//  Every parameter also carries a modulation offset (normalised, set per block
//  by the engine's modulation matrix) so any knob can be driven by LFOs/randoms.
// -----------------------------------------------------------------------------
struct Param
{
    enum class Kind { Continuous, Choice, Toggle, Trigger };

    std::string id, name, unit, desc;   // desc = tooltip text
    float minV = 0, maxV = 1, defV = 0, skew = 1.f;  // skew < 1 => more resolution at the low end
    Kind kind = Kind::Continuous;
    std::vector<std::string> choices;
    std::atomic<float> value { 0.f };
    float modOffset = 0.f;                            // normalised, audio thread only

    float get() const { return value.load (std::memory_order_relaxed); }
    void  set (float v) { value.store (clampf (v, minV, maxV), std::memory_order_relaxed); }

    float toNorm (float v) const
    {
        if (maxV <= minV) return 0.f;
        const float n = clampf ((v - minV) / (maxV - minV), 0.f, 1.f);
        return skew == 1.f ? n : std::pow (n, 1.f / skew);
    }
    float fromNorm (float n) const
    {
        n = clampf (n, 0.f, 1.f);
        if (skew != 1.f) n = std::pow (n, skew);
        const float v = minV + n * (maxV - minV);
        return (kind == Kind::Choice || kind == Kind::Toggle) ? std::round (v) : v;
    }
    float getNorm() const     { return toNorm (get()); }
    void  setNorm (float n)   { set (fromNorm (n)); }
    // value including modulation (audio thread)
    float eff() const         { return modOffset == 0.f ? get() : fromNorm (getNorm() + modOffset); }
    int   effInt() const      { return (int) std::lround (eff()); }
    // consume a trigger (button) parameter
    bool  consumeTrigger()    { if (value.load (std::memory_order_relaxed) > 0.5f) { value.store (0.f); return true; } return false; }
};

// -----------------------------------------------------------------------------
//  Transport & triggers
// -----------------------------------------------------------------------------
struct Transport
{
    double sampleRate = 48000.0;
    double bpm        = 120.0;
    double beatPos    = 0.0;      // beat position at block start
    int    blockSize  = 0;
    const float* extClock = nullptr;  // per-sample trigger flags (1 = trigger) from the external clock input
    const float* stochClock[2] { nullptr, nullptr }; // two stochastic clock generators
    double samplesPerBeat() const { return sampleRate * 60.0 / bpm; }
};

// Musical divisions (Gleetchlab: "Speed (in note values)")
inline const std::vector<std::string>& divisionNames()
{
    static const std::vector<std::string> d { "4 bars", "2 bars", "1/1", "1/2", "1/2T", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
    return d;
}
inline double divisionBeats (int idx)
{
    static const double b[] { 16, 8, 4, 2, 4.0 / 3.0, 1, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
    return b[std::clamp (idx, 0, 11)];
}

inline const std::vector<std::string>& clockSourceNames()
{
    static const std::vector<std::string> s { "Internal", "External", "Stoch A", "Stoch B", "Threshold" };
    return s;
}

// Generates trigger events within a block from a selectable source.
class TriggerGen
{
public:
    // source: 0 internal(division), 1 external clock, 2/3 stochastic A/B, 4 level threshold on `level`
    template <typename Fn>
    void run (const Transport& t, int source, int division, float threshold, const float* level, int n, Fn&& onTrigger)
    {
        switch (source)
        {
            case 0:
            {
                const double spb = t.samplesPerBeat(), divBeats = divisionBeats (division);
                for (int i = 0; i < n; ++i)
                {
                    const double beat = t.beatPos + i / spb;
                    const long long idx = (long long) std::floor (beat / divBeats);
                    if (idx != lastIdx) { lastIdx = idx; onTrigger (i); }
                }
                break;
            }
            case 1: case 2: case 3:
            {
                const float* f = source == 1 ? t.extClock : t.stochClock[source - 2];
                if (f) for (int i = 0; i < n; ++i) if (f[i] > 0.5f) onTrigger (i);
                break;
            }
            case 4:
            {
                if (! level) break;
                for (int i = 0; i < n; ++i)
                {
                    env = std::max (std::fabs (level[i]), env * 0.9995f);
                    if (! armed && env < threshold * 0.5f) armed = true;
                    if (armed && env > threshold) { armed = false; onTrigger (i); }
                }
                break;
            }
            default: break;
        }
    }
    void reset() { lastIdx = -1; env = 0; armed = true; }
private:
    long long lastIdx = -1; float env = 0.f; bool armed = true;
};

// -----------------------------------------------------------------------------
//  Module base. Every port is stereo. The engine sums matrix connections into
//  the module's input ports, calls process(), and offers the outputs as matrix
//  sources.
// -----------------------------------------------------------------------------
struct AudioPort { std::vector<float> l, r; void resize (int n) { l.assign ((size_t) n, 0.f); r.assign ((size_t) n, 0.f); } void clear (int n) { std::fill_n (l.data(), n, 0.f); std::fill_n (r.data(), n, 0.f); } };

enum class Category { Source, Processor, Spectral, Mixing, Utility };

class Module
{
public:
    explicit Module (std::string typeName, std::string displayName, Category c, int numInPorts, int numOutPorts)
        : type (std::move (typeName)), name (std::move (displayName)), category (c)
    {
        ins.resize ((size_t) numInPorts); outs.resize ((size_t) numOutPorts);
        for (int i = 0; i < numInPorts; ++i)  inNames.push_back (numInPorts > 1 ? "In " + std::to_string (i + 1) : "In");
        for (int i = 0; i < numOutPorts; ++i) outNames.push_back (numOutPorts > 1 ? "Out " + std::to_string (i + 1) : "Out");
    }
    virtual ~Module() = default;

    // --- lifecycle --------------------------------------------------------
    void prepareBase (double sr, int maxBlock)
    {
        sampleRate = sr; maxBlockSize = maxBlock;
        for (auto& p : ins) p.resize (maxBlock);
        for (auto& p : outs) p.resize (maxBlock);
        prepare (sr, maxBlock);
    }
    virtual void prepare (double sr, int maxBlock) = 0;
    virtual void process (const Transport& t, int n) = 0;
    virtual void reset() {}

    // --- params -----------------------------------------------------------
    Param& addParam (const std::string& id, const std::string& nm, float mn, float mx, float def, const std::string& unit = {}, float skew = 1.f)
    {
        auto p = std::make_unique<Param>();
        p->id = id; p->name = nm; p->minV = mn; p->maxV = mx; p->defV = def; p->unit = unit; p->skew = skew; p->set (def);
        params.push_back (std::move (p)); return *params.back();
    }
    Param& addChoice (const std::string& id, const std::string& nm, std::vector<std::string> opts, int def = 0)
    {
        auto& p = addParam (id, nm, 0.f, (float) opts.size() - 1, (float) def);
        p.kind = Param::Kind::Choice; p.choices = std::move (opts); return p;
    }
    Param& addToggle (const std::string& id, const std::string& nm, bool def = false)
    {
        auto& p = addParam (id, nm, 0.f, 1.f, def ? 1.f : 0.f); p.kind = Param::Kind::Toggle; return p;
    }
    Param& addTrigger (const std::string& id, const std::string& nm)
    {
        auto& p = addParam (id, nm, 0.f, 1.f, 0.f); p.kind = Param::Kind::Trigger; return p;
    }
    Param* findParam (const std::string& id) { for (auto& p : params) if (p->id == id) return p.get(); return nullptr; }

    // --- state ------------------------------------------------------------
    std::string type, name;
    Category category;
    std::vector<std::unique_ptr<Param>> params;
    std::vector<AudioPort> ins, outs;
    std::vector<std::string> inNames, outNames;
    std::atomic<bool> enabled { true };    // power switch (bypass => silence, saves CPU)
    bool  hasInput = false;                // set by engine each block: any active connection into this module
    float meter[2] { 0, 0 };               // output peak (UI reads, relaxed)
    double sampleRate = 48000.0; int maxBlockSize = 512;

    // Called by the engine for processors with no active input (auto-sleep).
    // Sources (loopers, generators) return true so they always run.
    virtual bool alwaysRun() const { return category == Category::Source; }
    // Some modules keep producing tails without input (delays/reverbs).
    virtual int  tailSamples() const { return 0; }

protected:
    Rng rng { (uint64_t) reinterpret_cast<uintptr_t> (this) };
};
} // namespace gx
