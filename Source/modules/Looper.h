// =============================================================================
//  Looper.h  —  loop player / recorder (6 instances in the main window)
//
//  Gleetchlab feature set: play / record / one-shot, loop points, speed with
//  reverse, time-stretch with independent pitch, 4-band EQ, bit + sample-rate
//  reducer, hi/lo "spectral gate", random loop points clocked by internal or
//  external clock (drunk / random / unique, probability, size, smooth, step),
//  loop-point automation record/play.
//
//  Better than the original:
//   * every jump is crossfaded (no clicks at loop wraps or random jumps)
//   * record into an empty looper = first take sets the loop length, then it
//     plays automatically; record into a filled looper = overdub with feedback
//   * sample is played immediately after loading (autoplay option)
//   * buffer swaps are lock-free; crop/erase are undoable on the UI side
// =============================================================================
#pragma once
#include "../core/Module.h"

namespace gx
{
struct SampleBuffer
{
    std::vector<float> l, r;
    int    length = 0;               // valid samples
    double sourceRate = 48000.0;     // native rate of the material
    std::string name;
    int capacity() const { return (int) l.size(); }
    static std::unique_ptr<SampleBuffer> makeEmpty (int capacitySamples, double sr)
    {
        auto b = std::make_unique<SampleBuffer>();
        b->l.assign ((size_t) capacitySamples, 0.f); b->r.assign ((size_t) capacitySamples, 0.f);
        b->sourceRate = sr; b->name = "empty"; return b;
    }
};

// Lock-free single-slot hand-over UI -> audio thread; the replaced buffer is
// handed back for deletion on the UI thread.
class BufferSlot
{
public:
    void post (std::unique_ptr<SampleBuffer> b)  { delete pending.exchange (b.release()); }
    std::unique_ptr<SampleBuffer> collectGarbage() { return std::unique_ptr<SampleBuffer> (trash.exchange (nullptr)); }
    // audio thread
    bool swapIfPending (std::unique_ptr<SampleBuffer>& current)
    {
        if (trash.load (std::memory_order_acquire) != nullptr) return false; // UI has not collected the last one yet
        SampleBuffer* p = pending.exchange (nullptr);
        if (! p) return false;
        trash.store (current.release(), std::memory_order_release);
        current.reset (p);
        return true;
    }
    ~BufferSlot() { delete pending.load(); delete trash.load(); }
private:
    std::atomic<SampleBuffer*> pending { nullptr }, trash { nullptr };
};

class Looper : public Module
{
public:
    enum RandomMode { RndOff = 0, RndDrunk, RndRandom, RndUnique, RndGrid };
    static constexpr int kGrid[7] = { 1, 2, 4, 8, 16, 32, 64 };
    static constexpr int kRecBars[6] = { 0, 1, 2, 4, 8, 16 };

    explicit Looper (int index)
        : Module ("looper", "Looper " + std::to_string (index + 1), Category::Source, 1, 1)
    {
        play     = &addToggle ("play", "Play");
        rec      = &addToggle ("rec", "Rec");
        oneShot  = &addToggle ("oneshot", "One Shot");
        autoplay = &addToggle ("autoplay", "Autoplay", true);
        start    = &addParam ("start", "Start", 0, 1, 0);
        end      = &addParam ("end", "End", 0, 1, 1);
        viewS    = &addParam ("viewStart", "Zoom From", 0, 1, 0);
        viewE    = &addParam ("viewEnd", "Zoom To", 0, 1, 1);
        volume   = &addParam ("volume", "Volume", 0, 2, 0.8f, "", 0.5f);
        pan      = &addParam ("pan", "Pan", -1, 1, 0);
        speed    = &addParam ("speed", "Speed", -4, 4, 1, "x");
        ts       = &addToggle ("ts", "Stretch");
        pitch    = &addParam ("pitch", "Pitch", -24, 24, 0, "st");
        feedback = &addParam ("overdub", "Overdub Keep", 0, 1, 0.9f);
        xfadeMs  = &addParam ("xfade", "X-Fade", 1, 200, 8, "ms", 0.5f);
        eqLow    = &addParam ("eqLow", "Low", -24, 12, 0, "dB");
        eqLM     = &addParam ("eqLowMid", "Lo Mid", -24, 12, 0, "dB");
        eqLMf    = &addParam ("eqLowMidF", "Lo Mid F", 80, 2000, 400, "Hz", 0.4f);
        eqHM     = &addParam ("eqHiMid", "Hi Mid", -24, 12, 0, "dB");
        eqHMf    = &addParam ("eqHiMidF", "Hi Mid F", 1000, 12000, 3000, "Hz", 0.4f);
        eqHigh   = &addParam ("eqHigh", "High", -24, 12, 0, "dB");
        bits     = &addParam ("bits", "Bits", 1, 24, 24);
        srRatio  = &addParam ("srate", "S.Rate", 0.01f, 1, 1, "", 0.4f);
        loCut    = &addParam ("loCut", "Lo Cut", 10, 4000, 10, "Hz", 0.3f);
        hiCut    = &addParam ("hiCut", "Hi Cut", 200, 20000, 20000, "Hz", 0.3f);
        rndMode  = &addChoice ("rndMode", "Random", { "Off", "Drunk", "Random", "Unique", "Grid" });
        rndSrc   = &addChoice ("rndSource", "Clock", clockSourceNames());
        rndDiv   = &addChoice ("rndDiv", "Rate", divisionNames(), 7);
        rndProb  = &addParam ("rndProb", "Prob", 0, 100, 100, "%");
        rndSize  = &addParam ("rndSize", "Size", 5, 4000, 250, "ms", 0.4f);
        rndSmooth= &addParam ("rndSmooth", "Smooth", 0, 500, 20, "ms", 0.5f);
        rndStep  = &addParam ("rndStep", "Step", 0, 1, 0.1f);
        rndThresh= &addParam ("rndThresh", "Thresh", 0.001f, 1, 0.2f, "", 0.4f);
        autoRec  = &addToggle ("autoRec", "Auto Rec");
        autoPlay = &addToggle ("autoPlay", "Auto Play");
        // --- bars / sync (Looperat-style), appended so older snapshots keep their indices
        syncP    = &addToggle ("sync", "Sync");
        beatsP   = &addParam ("beats", "Length", 0.25f, 256, 8, "beats", 0.35f);
        gridP    = &addChoice ("grid", "Grid", { "1", "2", "4", "8", "16", "32", "64" }, 3);
        recBarsP = &addChoice ("recBars", "Rec Length", { "Free", "1 Bar", "2 Bars", "4 Bars", "8 Bars", "16 Bars" }, 0);
        // descriptions (tooltips)
        play->desc = "Start / stop playback";
        rec->desc = "Empty looper: record a first take (sets the loop length). Filled looper: overdub.";
        oneShot->desc = "Play the loop once and stop";
        ts->desc = "Time-stretch: Speed / Sync change the tempo without changing the pitch";
        speed->desc = "Playback speed. Negative = reverse. With SYNC on this is a multiplier of the tempo-synced speed.";
        pitch->desc = "Pitch in semitones (only with STRETCH on)";
        xfadeMs->desc = "Crossfade at loop wraps and jumps - prevents clicks";
        syncP->desc = "Lock the loop to the BPM clock: the whole sample lasts LENGTH beats";
        beatsP->desc = "Musical length of the whole sample in beats (4 beats = 1 bar)";
        gridP->desc = "Divide the sample into N parts: loop selections snap to them, Random 'Grid' jumps between them";
        recBarsP->desc = "Record length. Free = until you press REC again. Bars = starts on the next bar, stops automatically, syncs.";
        rndMode->desc = "Random loop points: Drunk walks, Random jumps, Unique never repeats, Grid jumps between grid parts";
        rndProb->desc = "Chance that a clock tick moves the loop";
        rndSize->desc = "Length of the random loop";
        rndSmooth->desc = "Crossfade time of each random jump";
        rndStep->desc = "Maximum step of the drunk walk";
        bits->desc = "Bit depth reduction"; srRatio->desc = "Sample-rate reduction (1 = off)";
        viewS->desc = "Zone for random loop points (Alt/Cmd-drag on the waveform)"; viewE->desc = viewS->desc;
    }

    // guess a musical length for a loaded sample: power-of-two bars closest to the BPM
    static double guessBeats (double seconds, double bpm)
    {
        const double beats = seconds * bpm / 60.0;
        if (beats < 1.5) return std::max (0.25, std::round (beats * 4.0) / 4.0);
        const double bars = std::pow (2.0, std::round (std::log2 (std::max (0.25, beats / 4.0))));
        return std::clamp (bars * 4.0, 1.0, 256.0);
    }
    bool   isArmed() const { return armed.load (std::memory_order_relaxed); }
    float  recProgress() const { return recProg.load (std::memory_order_relaxed); }

    void prepare (double sr, int) override
    {
        if (! buf) buf = SampleBuffer::makeEmpty ((int) (sr * 120.0), sr);
        tmpL.assign ((size_t) maxBlockSize, 0.f); tmpR.assign ((size_t) maxBlockSize, 0.f);
        for (auto& f : cutLo) f.reset(); for (auto& f : cutHi) f.reset();
        autom.assign (20000, { 0.f, 0.f }); autoLen = 0; autoPos = 0;
        trig.reset();
    }

    // ---------------------------------------------------------------- UI API
    BufferSlot& slot() { return bufferSlot; }
    const SampleBuffer* buffer() const { return buf.get(); }
    double playheadNorm() const { return playheadDisplay.load (std::memory_order_relaxed); }
    bool   isRecording() const  { return recordingNow.load (std::memory_order_relaxed); }

    // ------------------------------------------------------------- process
    void process (const Transport& t, int n) override
    {
        if (bufferSlot.swapIfPending (buf))
        {
            for (auto& v : voices) v.active = false;
            firstTakePending = false;
            if (buf->length > 0 && autoplay->get() > 0.5f) { play->set (1); }
            needsRestart = true;
        }

        float* outL = outs[0].l.data(); float* outR = outs[0].r.data();
        std::fill_n (outL, n, 0.f); std::fill_n (outR, n, 0.f);

        handleRecording (t, n);

        const bool playing = play->get() > 0.5f && buf->length > 1;
        if (! playing) { for (auto& v : voices) v.active = false; needsRestart = true; updateMeter (n); playheadDisplay = -1; return; }

        computeLoop();
        const double rateComp = buf->sourceRate / sampleRate;
        const float  spd = speed->eff();
        const bool   synced = syncP->get() > 0.5f;
        const double syncStep = (double) buf->length / (std::max (0.25f, beatsP->get()) * t.samplesPerBeat());
        const double step = synced ? syncStep * spd : spd * rateComp;
        const bool   stretch = ts->get() > 0.5f;
        const float  pitchRatio = midiToRatio (pitch->eff());
        xfadeLen = std::max (16, (int) (xfadeMs->eff() * 0.001 * sampleRate));

        if (needsRestart)
        {
            double startPos = step >= 0 ? loopS : loopE - 1;
            if (synced && step != 0)   // start phase-aligned to the bar clock
            {
                const double regionBeats = std::max (0.0625, (loopE - loopS) / std::fabs (step) / t.samplesPerBeat());
                const double ph = std::fmod (t.beatPos, regionBeats) / regionBeats;
                startPos = step >= 0 ? loopS + ph * (loopE - loopS) : loopE - 1 - ph * (loopE - loopS);
            }
            spawnVoice (startPos); needsRestart = false;
        }

        // random loop points + automation, evaluated at trigger points
        runRandom (t, n);
        runAutomation (n);
        activeS.store ((float) ((overrideLoop ? ovS : loopS) / buf->length)); activeE.store ((float) ((overrideLoop ? ovE : loopE) / buf->length));

        for (int i = 0; i < n; ++i)
        {
            float l = 0, r = 0;
            if (pendingJumpAt == i) { applyPendingJump (step); pendingJumpAt = -1; }
            for (auto& v : voices)
            {
                if (! v.active) continue;
                float g = v.gain;
                if (v.fading) { v.gain -= v.fadeInc; if (v.gain <= 0) { v.active = false; continue; } }
                else if (v.gain < 1.f) { v.gain = std::min (1.f, v.gain + v.fadeInc); }
                float sl, sr;
                if (stretch) readStretched (v, step, pitchRatio, sl, sr);
                else { sl = readBuf (buf->l.data(), v.pos); sr = readBuf (buf->r.data(), v.pos); v.pos += step; }
                l += sl * g; r += sr * g;
                if (! v.fading) handleWrap (v, step);
            }
            outL[i] = l; outR[i] = r;
        }
        pendingJumpAt = -1;

        // post: decimator, gate filters, EQ, volume/pan
        decim.process (outL, outR, n, srRatio->eff(), bits->eff());
        applyCuts (outL, outR, n);
        eq.update (sampleRate, eqLow->eff(), eqLM->eff(), eqLMf->eff(), eqHM->eff(), eqHMf->eff(), eqHigh->eff());
        eq.process (outL, outR, n);
        const float vol = volume->eff(), p = pan->eff();
        const float gl = vol * std::sqrt (0.5f * (1.f - p)) * 1.41421f, gr = vol * std::sqrt (0.5f * (1.f + p)) * 1.41421f;
        for (int i = 0; i < n; ++i) { outL[i] *= gl; outR[i] *= gr; }

        for (auto& v : voices) if (v.active && ! v.fading) { playheadDisplay = (float) (v.pos / std::max (1, buf->length)); break; }
        updateMeter (n);
    }

    // erase recorded material (keeps capacity)
    std::atomic<bool> eraseRequest { false };
    // loop region actually playing (incl. random loop points), for the UI
    std::atomic<float> activeS { 0.f }, activeE { 1.f };

private:
    struct Voice
    {
        bool active = false, fading = false;
        double pos = 0; float gain = 0, fadeInc = 0;
        // stretch grains
        double gPos[2] {}; double gOff[2] {}; int gAge[2] {}; bool gOn[2] {};
    };

    float readBuf (const float* d, double pos) const
    {
        const int len = buf->length;
        if (pos < 0 || pos >= len) { if (oneShot->get() > 0.5f) return 0.f; }
        return readWrap (d, len, pos);
    }

    void computeLoop()
    {
        const int len = buf->length;
        float s = start->eff(), e = end->eff();
        if (e < s) std::swap (s, e);
        loopS = (double) s * len;
        loopE = std::max (loopS + 32.0, (double) e * len);
        loopE = std::min (loopE, (double) len);
        if (overrideLoop) { loopS = ovS; loopE = ovE; }
    }

    void spawnVoice (double pos)
    {
        for (auto& v : voices)
            if (v.active && ! v.fading) { v.fading = true; v.fadeInc = 1.f / (float) xfadeLen; }
        Voice* slotV = nullptr;
        for (auto& v : voices) if (! v.active) { slotV = &v; break; }
        if (! slotV) { // steal quietest
            slotV = &voices[0];
            for (auto& v : voices) if (v.gain < slotV->gain) slotV = &v;
        }
        *slotV = Voice {};
        slotV->active = true; slotV->pos = pos; slotV->gain = 0.f; slotV->fadeInc = 1.f / (float) xfadeLen;
    }

    void handleWrap (Voice& v, double step)
    {
        const bool shot = oneShot->get() > 0.5f;
        if (step >= 0 && v.pos >= loopE - (shot ? 0 : xfadeLen * std::fabs (step)))
        {
            if (shot) { if (v.pos >= loopE) { v.fading = true; v.fadeInc = 1.f / 64.f; play->set (0); } return; }
            spawnVoice (loopS + (v.pos - (loopE - xfadeLen * std::fabs (step))));
        }
        else if (step < 0 && v.pos <= loopS + (shot ? 0 : xfadeLen * std::fabs (step)))
        {
            if (shot) { if (v.pos <= loopS) { v.fading = true; v.fadeInc = 1.f / 64.f; play->set (0); } return; }
            spawnVoice (loopE - 1 - ((loopS + xfadeLen * std::fabs (step)) - v.pos));
        }
    }

    // granular time-stretch: playback position moves at `step`, grains read at pitch ratio
    void readStretched (Voice& v, double step, float pitchRatio, float& l, float& r)
    {
        const int G = std::max (256, (int) (0.06 * sampleRate)); // 60 ms grains
        l = r = 0;
        for (int g = 0; g < 2; ++g)
        {
            if (! v.gOn[g])
            {
                // grains are staggered by half a grain
                const bool otherOn = v.gOn[1 - g];
                if (otherOn && v.gAge[1 - g] < G / 2) continue;
                v.gOn[g] = true; v.gAge[g] = 0; v.gPos[g] = v.pos; v.gOff[g] = 0;
            }
            const float w = 0.5f - 0.5f * std::cos (kTwoPi * (float) v.gAge[g] / (float) G);
            const double p = v.gPos[g] + v.gOff[g] * (step >= 0 ? 1.0 : -1.0);
            l += readBuf (buf->l.data(), p) * w; r += readBuf (buf->r.data(), p) * w;
            v.gOff[g] += pitchRatio * (buf->sourceRate / sampleRate);
            if (++v.gAge[g] >= G) v.gOn[g] = false;
        }
        v.pos += step;
    }

    void runRandom (const Transport& t, int n)
    {
        const int mode = rndMode->effInt();
        if (mode == RndOff) { overrideLoop = false; return; }
        trig.run (t, rndSrc->effInt(), rndDiv->effInt(), rndThresh->eff(), ins[0].l.data(), n, [&] (int at)
        {
            if (! rng.chance (rndProb->eff() * 0.01f)) return;
            const int len = buf->length;
            float vs = viewS->get(), ve = viewE->get(); if (ve < vs) std::swap (vs, ve);
            const double zoneS = vs * len, zoneE = std::max (zoneS + 64.0, (double) ve * len);
            const double size = std::min (zoneE - zoneS, (double) rndSize->eff() * 0.001 * sampleRate);
            double s;
            switch (mode)
            {
                case RndDrunk:  s = zoneS + drunk.step (rng, rndStep->eff()) * (zoneE - zoneS - size); break;
                case RndUnique: { // never repeat the same slot
                    const int slots = std::max (2, (int) ((zoneE - zoneS) / size));
                    int k; do { k = rng.integer (slots); } while (k == lastSlot && slots > 1);
                    lastSlot = k; s = zoneS + k * size; break; }
                case RndGrid: {
                    const int g = kGrid[std::clamp (gridP->effInt(), 0, 6)];
                    const double part = (double) len / g;
                    const int first = (int) std::ceil (zoneS / part - 1e-6), last = std::max (first, (int) std::floor (zoneE / part + 1e-6) - 1);
                    const int k = first + rng.integer (last - first + 1);
                    ovS = k * part; ovE = std::min ((double) len, ovS + part); overrideLoop = true;
                    jumpSmoothSamples = std::max (16, (int) (rndSmooth->eff() * 0.001 * sampleRate));
                    pendingJumpAt = at; return; }
                default: s = zoneS + rng.uni() * (zoneE - zoneS - size); break;
            }
            ovS = std::max (0.0, s); ovE = std::min ((double) len, ovS + size); overrideLoop = true;
            jumpSmoothSamples = std::max (16, (int) (rndSmooth->eff() * 0.001 * sampleRate));
            pendingJumpAt = at;
        });
    }

    void applyPendingJump (double step)
    {
        const int keep = xfadeLen; xfadeLen = jumpSmoothSamples;
        spawnVoice (step >= 0 ? ovS : ovE - 1);
        xfadeLen = keep;
    }

    // loop-point automation (record start/end over time and play it back)
    void runAutomation (int n)
    {
        accum += n;
        const int tick = (int) (sampleRate * 0.01); // 10 ms resolution
        while (accum >= tick)
        {
            accum -= tick;
            if (autoRec->get() > 0.5f)
            {
                if (! wasAutoRec) { autoLen = 0; wasAutoRec = true; }
                if (autoLen < (int) autom.size()) autom[(size_t) autoLen++] = { start->get(), end->get() };
            }
            else
            {
                wasAutoRec = false;
                if (autoPlay->get() > 0.5f && autoLen > 0)
                {
                    autoPos %= autoLen;
                    start->set (autom[(size_t) autoPos].first); end->set (autom[(size_t) autoPos].second);
                    ++autoPos;
                }
            }
        }
    }

    void handleRecording (const Transport& t, int n)
    {
        if (eraseRequest.exchange (false))
        {
            std::fill (buf->l.begin(), buf->l.end(), 0.f); std::fill (buf->r.begin(), buf->r.end(), 0.f);
            buf->length = 0; buf->name = "empty"; play->set (0);
        }
        const bool want = rec->get() > 0.5f;
        const int  bars = kRecBars[std::clamp (recBarsP->effInt(), 0, 5)];
        int startAt = 0;
        if (want && ! recordingNow && ! armed && buf->length < 2 && bars > 0) { armed = true; lastBar = (long long) std::floor (t.beatPos / 4.0); }
        if (! want && armed) { armed = false; recProg = 0; }
        if (armed)
        {
            // wait for the next bar line
            const double spb = t.samplesPerBeat(); int found = -1;
            for (int i = 0; i < n; ++i)
            {
                const long long b = (long long) std::floor ((t.beatPos + i / spb) / 4.0);
                if (b != lastBar) { found = i; break; }
            }
            if (found < 0) return;
            armed = false; startAt = found;
            recTarget = (int) std::lround (bars * 4.0 * spb);
            recTarget = std::min (recTarget, buf->capacity());
        }
        else if (want && ! recordingNow) recTarget = bars > 0 ? recTarget : 0;
        if (want && ! recordingNow)
        {
            recordingNow = true;
            firstTakePending = buf->length < 2;
            if (! firstTakePending || bars == 0) recTarget = 0;
            if (firstTakePending) { recHead = 0; buf->sourceRate = sampleRate; play->set (0); }
        }
        if (! want && recordingNow)
        {
            recordingNow = false;
            if (firstTakePending)
            {
                buf->length = std::max (2, recHead); buf->name = "live take";
                start->set (0); end->set (1); needsRestart = true; play->set (1);
                if (recTarget > 0) { beatsP->set ((float) kRecBars[std::clamp (recBarsP->effInt(), 0, 5)] * 4.f); syncP->set (1); }
                else beatsP->set ((float) guessBeats (buf->length / sampleRate, t.bpm));
                firstTakePending = false; recTarget = 0; recProg = 0;
            }
        }
        if (! recordingNow) return;

        const float* inL = ins[0].l.data(); const float* inR = ins[0].r.data();
        if (firstTakePending)
        {
            const int cap = recTarget > 0 ? recTarget : buf->capacity();
            for (int i = startAt; i < n && recHead < cap; ++i, ++recHead) { buf->l[(size_t) recHead] = inL[i]; buf->r[(size_t) recHead] = inR[i]; }
            if (recTarget > 0) recProg = (float) recHead / (float) recTarget;
            buf->length = recHead; // so the waveform grows live
            if (recHead >= cap) rec->set (0);
            return;
        }
        // overdub at the current play position
        const float keep = feedback->eff();
        double pos = 0; bool any = false;
        for (auto& v : voices) if (v.active && ! v.fading) { pos = v.pos; any = true; break; }
        if (! any) pos = loopS;
        const double st = (speed->eff() >= 0 ? 1.0 : -1.0);
        for (int i = 0; i < n; ++i)
        {
            int idx = (int) (pos + st * i);
            const int len = buf->length; idx %= len; if (idx < 0) idx += len;
            buf->l[(size_t) idx] = buf->l[(size_t) idx] * keep + inL[i];
            buf->r[(size_t) idx] = buf->r[(size_t) idx] * keep + inR[i];
        }
    }

    void applyCuts (float* l, float* r, int n)
    {
        const float lo = loCut->eff(), hi = hiCut->eff();
        if (lo != lastLo) { lastLo = lo; for (auto& f : cutLo) f.set (Biquad::Type::HighPass, sampleRate, lo, 0.707f); }
        if (hi != lastHi) { lastHi = hi; for (auto& f : cutHi) f.set (Biquad::Type::LowPass, sampleRate, hi, 0.707f); }
        const bool doLo = lo > 12.f, doHi = hi < 19500.f;
        for (int i = 0; i < n; ++i)
        {
            if (doLo) { l[i] = cutLo[0].process (l[i]); r[i] = cutLo[1].process (r[i]); }
            if (doHi) { l[i] = cutHi[0].process (l[i]); r[i] = cutHi[1].process (r[i]); }
        }
    }

    void updateMeter (int n)
    {
        float pl = 0, pr = 0;
        for (int i = 0; i < n; ++i) { pl = std::max (pl, std::fabs (outs[0].l[(size_t) i])); pr = std::max (pr, std::fabs (outs[0].r[(size_t) i])); }
        meter[0] = std::max (pl, meter[0] * 0.9f); meter[1] = std::max (pr, meter[1] * 0.9f);
    }

    // params
    Param *play, *rec, *oneShot, *autoplay, *start, *end, *viewS, *viewE, *volume, *pan, *speed, *ts, *pitch, *feedback, *xfadeMs,
          *eqLow, *eqLM, *eqLMf, *eqHM, *eqHMf, *eqHigh, *bits, *srRatio, *loCut, *hiCut,
          *rndMode, *rndSrc, *rndDiv, *rndProb, *rndSize, *rndSmooth, *rndStep, *rndThresh, *autoRec, *autoPlay,
          *syncP, *beatsP, *gridP, *recBarsP;
    std::atomic<bool> armed { false }; std::atomic<float> recProg { 0.f }; long long lastBar = 0; int recTarget = 0;

    std::unique_ptr<SampleBuffer> buf;
    BufferSlot bufferSlot;
    std::array<Voice, 4> voices {};
    double loopS = 0, loopE = 1, ovS = 0, ovE = 1;
    bool overrideLoop = false, needsRestart = true, firstTakePending = false, wasAutoRec = false;
    int xfadeLen = 256, jumpSmoothSamples = 256, pendingJumpAt = -1, lastSlot = -1, recHead = 0, accum = 0, autoLen = 0, autoPos = 0;
    std::atomic<bool> recordingNow { false };
    std::atomic<double> playheadDisplay { -1 };
    DrunkWalk drunk; TriggerGen trig; FourBandEq eq; Decimator decim;
    Biquad cutLo[2], cutHi[2]; float lastLo = -1, lastHi = -1;
    std::vector<float> tmpL, tmpR;
    std::vector<std::pair<float, float>> autom;
};
} // namespace gx
