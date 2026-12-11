// =============================================================================
//  Views.h  —  Looper strips, routing matrix, mixer, modulation, rack
// =============================================================================
#pragma once
#include "Ui.h"

namespace ui
{
// Operations a looper strip asks the main component to perform
struct LooperHost
{
    virtual ~LooperHost() = default;
    virtual void loadAudio (int looper, const File& f) = 0;
    virtual void loadRawData (int looper, const File& f) = 0;   // "Data Recorder": any file as sound
    virtual void chooseFile (int looper, bool raw) = 0;
    virtual void writeLoop (int looper) = 0;
    virtual void cropLoop (int looper) = 0;
    virtual void undoLoop (int looper) = 0;
    virtual void newEmpty (int looper, double seconds) = 0;
    virtual bool canUndo (int looper) const = 0;
};

// ---------------------------------------------------------------------------
//  Waveform you can grab: bar ruler, grid, loop region with draggable edges and
//  a movable body (snaps to the grid, Shift = free), random zone (Alt/Cmd-drag)
// ---------------------------------------------------------------------------
class Waveform : public Component
{
public:
    Waveform (gx::Looper& l) : lp (l) {}
    static constexpr int kRuler = 16;

    void refresh()
    {
        auto* b = lp.buffer();
        const bool changed = b != lastBuf || (b && b->length != lastLen) || lp.isRecording();
        if (changed) rebuild();
        repaint();
    }
    int gridParts() const { static const int g[] = { 1, 2, 4, 8, 16, 32, 64 }; return g[jlimit (0, 6, lp.findParam ("grid")->effInt())]; }

    void paint (Graphics& g) override
    {
        auto full = getLocalBounds().toFloat();
        auto ruler = full.removeFromTop ((float) kRuler);
        auto r = full;
        const float w = r.getWidth(), x0 = r.getX();
        auto P = [&] (const char* id) { return lp.findParam (id)->get(); };
        auto* b = lp.buffer();
        const bool hasAudio = b && b->length > 1;

        g.setColour (Colours::black); g.fillRect (r);
        // ruler: bars + beats of the musical length
        g.setColour (col::panel2); g.fillRect (ruler);
        const float beats = jmax (0.25f, P ("beats"));
        const int bars = jmax (1, (int) std::ceil (beats / 4.f));
        g.setFont (uiFont (9.f, true));
        const int beatCount = (int) std::ceil (beats);
        for (int k = 0; k <= beatCount; ++k)
        {
            const float x = x0 + w * (float) k / beats; if (x > x0 + w + 0.5f) break;
            const bool barLine = k % 4 == 0;
            if (! barLine && w / beats < 6.f) continue;
            g.setColour (barLine ? col::text : col::dim);
            g.fillRect (x, ruler.getBottom() - (barLine ? 9.f : 4.f), 1.f, barLine ? 9.f : 4.f);
            if (barLine && k / 4 < bars && w / (float) bars > 14.f) g.drawText (String (k / 4 + 1), (int) x + 3, (int) ruler.getY(), 30, kRuler - 2, Justification::centredLeft);
        }
        g.setColour (col::dim);
        g.drawText (lp.findParam ("sync")->get() > 0.5f ? "SYNC" : "FREE", ruler.reduced (4, 0).toNearestInt(), Justification::centredRight);

        // grid lines
        const int grid = gridParts();
        g.setColour (col::line.withAlpha (0.8f));
        for (int k = 1; k < grid; ++k) g.fillRect (x0 + w * (float) k / (float) grid, r.getY(), 1.f, r.getHeight());
        g.fillRect (x0, r.getCentreY(), w, 1.f);

        const float vs = jmin (P ("viewStart"), P ("viewEnd")), ve = jmax (P ("viewStart"), P ("viewEnd"));
        const float ls = jmin (P ("start"), P ("end")), le = jmax (P ("start"), P ("end"));
        // random zone: darken outside
        g.setColour (Colours::black.withAlpha (0.55f));
        g.fillRect (Rectangle<float> (x0, r.getY(), vs * w, r.getHeight())); g.fillRect (Rectangle<float> (x0 + ve * w, r.getY(), (1 - ve) * w, r.getHeight()));
        // selected loop region ("hot")
        const auto sel = Rectangle<float> (x0 + ls * w, r.getY(), jmax (1.f, (le - ls) * w), r.getHeight());
        g.setColour (col::amber.withAlpha (hoverMode == Move || dragMode == Move ? 0.22f : 0.13f)); g.fillRect (sel);
        // waveform
        g.setColour (lp.isRecording() ? col::rec.withAlpha (0.9f) : col::text.withAlpha (0.8f));
        g.fillPath (wave, AffineTransform::scale (w / jmax (1.f, (float) bins), r.getHeight() * 0.48f).translated (x0, r.getCentreY()));
        // active (random) loop
        const float as = lp.activeS.load(), ae = lp.activeE.load();
        if (P ("play") > 0.5f && (std::fabs (as - ls) > 0.002f || std::fabs (ae - le) > 0.002f))
        { auto z = Rectangle<float> (x0 + as * w, r.getY(), jmax (1.f, (ae - as) * w), r.getHeight()); g.setColour (col::cyan.withAlpha (0.25f)); g.fillRect (z); g.setColour (col::cyan); g.drawRect (z, 1.5f); }
        // edges = handles
        auto edge = [&] (float xn, bool hot) {
            const float x = x0 + xn * w;
            g.setColour (hot ? col::amber : col::text); g.fillRect (x - (hot ? 1.5f : 0.75f), r.getY(), hot ? 3.f : 1.5f, r.getHeight());
            g.fillRect (x - 5.f, r.getY(), 10.f, 7.f); g.fillRect (x - 5.f, r.getBottom() - 7.f, 10.f, 7.f); };
        edge (ls, hoverMode == ResizeStart || dragMode == ResizeStart); edge (le, hoverMode == ResizeEnd || dragMode == ResizeEnd);
        // playhead
        const double ph = lp.playheadNorm();
        if (ph >= 0) { g.setColour (col::play); g.fillRect (x0 + (float) ph * w - 0.75f, r.getY(), 2.f, r.getHeight()); }
        // label
        g.setColour (col::dim); g.setFont (uiFont (9.5f, true));
        const String info = hasAudio ? String (b->name).toUpperCase() + "   " + String (b->length / b->sourceRate, 2) + " S"
                                     : String ("DROP AUDIO / ANY FILE HERE  -  OR PRESS REC");
        g.drawText (info, r.reduced (6, 4).toNearestInt(), Justification::topLeft);
        if (fxText.isNotEmpty()) { g.setColour (col::cyan); g.drawText (fxText, r.reduced (6, 4).toNearestInt(), Justification::topRight); }
        // record states
        if (lp.isArmed() || lp.isRecording())
        {
            const bool blink = (Time::getMillisecondCounter() / 250) % 2 == 0;
            g.setColour (col::rec.withAlpha (lp.isArmed() ? (blink ? 0.4f : 0.12f) : 0.18f)); g.fillRect (r);
            if (lp.isRecording() && lp.recProgress() > 0) { g.setColour (col::rec); g.fillRect (x0, r.getBottom() - 5.f, w * lp.recProgress(), 5.f); }
            g.setColour (Colours::white); g.setFont (uiFont (12.f, true));
            g.drawText (lp.isArmed() ? "REC: WAITING FOR NEXT BAR" : "REC", r.toNearestInt(), Justification::centred);
        }
        g.setColour (dragOver ? col::amber : col::frame.withAlpha (0.5f)); g.drawRect (getLocalBounds().toFloat(), dragOver ? 2.f : 1.f);
    }

    void mouseMove (const MouseEvent& e) override
    {
        const auto m = hitTestMode (e);
        if (m != hoverMode) { hoverMode = m; repaint(); }
        setMouseCursor (m == ResizeStart || m == ResizeEnd ? MouseCursor::LeftRightResizeCursor : m == Move ? MouseCursor::DraggingHandCursor : MouseCursor::NormalCursor);
    }
    void mouseExit (const MouseEvent&) override { hoverMode = None; repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { if (onMenu) onMenu(); return; }
        if (onSelect) onSelect();
        dragMode = hitTestMode (e);
        downX = xNorm (e); downS = lp.findParam ("start")->get(); downE = lp.findParam ("end")->get();
        if (e.mods.isAltDown() || e.mods.isCommandDown()) dragMode = Zone;
        else if (dragMode == None) { dragMode = NewSel; anchor = snap (downX, e, true); }
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) return;
        const float x = xNorm (e);
        auto* S = lp.findParam ("start"); auto* E = lp.findParam ("end");
        const float minLen = e.mods.isShiftDown() ? 0.002f : 1.f / (float) gridParts();
        switch (dragMode)
        {
            case NewSel:
            {
                const float a = anchor, bpos = snap (x, e, x >= anchor);
                S->set (jmin (a, bpos)); E->set (jmax (jmax (a, bpos), jmin (a, bpos) + minLen));
                break;
            }
            case ResizeStart: S->set (jlimit (0.f, E->get() - minLen, snap (x, e, false))); break;
            case ResizeEnd:   E->set (jlimit (S->get() + minLen, 1.f, snap (x, e, true))); break;
            case Move:
            {
                const float len = downE - downS;
                float ns = snap (downS + (x - downX), e, false);
                ns = jlimit (0.f, 1.f - len, ns);
                S->set (ns); E->set (ns + len);
                break;
            }
            case Zone:
                lp.findParam ("viewStart")->set (jmin (downX, x)); lp.findParam ("viewEnd")->set (jmax (downX, x));
                break;
            default: break;
        }
        repaint();
    }
    void mouseUp (const MouseEvent&) override { dragMode = None; repaint(); }
    void mouseDoubleClick (const MouseEvent&) override { resetFull(); }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& wd) override
    {
        // wheel = move the loop by one grid part (like nudging a tape)
        auto* S = lp.findParam ("start"); auto* E = lp.findParam ("end");
        const float part = 1.f / (float) gridParts(), len = E->get() - S->get();
        const float dir = (wd.deltaY + wd.deltaX) > 0 ? -1.f : 1.f;
        const float ns = jlimit (0.f, 1.f - len, S->get() + dir * (e.mods.isShiftDown() ? part * 0.1f : part));
        S->set (ns); E->set (ns + len); repaint();
    }
    void resetFull()
    {
        for (auto* id : { "start", "viewStart" }) lp.findParam (id)->set (0);
        for (auto* id : { "end", "viewEnd" }) lp.findParam (id)->set (1);
    }
    std::function<void()> onMenu, onSelect;
    bool dragOver = false;
    String fxText;

private:
    enum Mode { None, NewSel, ResizeStart, ResizeEnd, Move, Zone };
    float xNorm (const MouseEvent& e) const { return jlimit (0.f, 1.f, (float) e.x / (float) jmax (1, getWidth())); }
    float snap (float x, const MouseEvent& e, bool up) const
    {
        if (e.mods.isShiftDown()) return x;
        const float n = (float) gridParts();
        return jlimit (0.f, 1.f, (up ? std::ceil (x * n - 0.25f) : std::floor (x * n + 0.25f)) / n);
    }
    Mode hitTestMode (const MouseEvent& e) const
    {
        if (e.y < kRuler) return None;
        const float w = (float) getWidth();
        const float ls = jmin (lp.findParam ("start")->get(), lp.findParam ("end")->get()) * w, le = jmax (lp.findParam ("start")->get(), lp.findParam ("end")->get()) * w;
        if (std::abs ((float) e.x - ls) < 7.f) return ResizeStart;
        if (std::abs ((float) e.x - le) < 7.f) return ResizeEnd;
        if ((float) e.x > ls && (float) e.x < le && (le - ls) < w * 0.995f) return Move;
        return None;
    }
    void rebuild()
    {
        auto* b = lp.buffer(); lastBuf = b; lastLen = b ? b->length : 0;
        wave.clear(); bins = 800;
        if (! b || b->length < 2) return;
        const int len = b->length; const float* d = b->l.data(); const float* d2 = b->r.data();
        std::vector<float> mx ((size_t) bins);
        for (int i = 0; i < bins; ++i)
        {
            const int s0 = (int) ((int64) i * len / bins), s1 = jmax (s0 + 1, (int) ((int64) (i + 1) * len / bins));
            float m = 0; const int step = jmax (1, (s1 - s0) / 64);
            for (int k = s0; k < s1; k += step) m = jmax (m, std::fabs (d[k]), std::fabs (d2[k]));
            mx[(size_t) i] = jmin (1.f, m);
        }
        wave.startNewSubPath (0, 0);
        for (int i = 0; i < bins; ++i) wave.lineTo ((float) i, -mx[(size_t) i]);
        for (int i = bins - 1; i >= 0; --i) wave.lineTo ((float) i, mx[(size_t) i]);
        wave.closeSubPath();
    }
    gx::Looper& lp; Path wave; int bins = 800; const gx::SampleBuffer* lastBuf = nullptr; int lastLen = -1;
    float anchor = 0, downX = 0, downS = 0, downE = 1; Mode dragMode = None, hoverMode = None;
};

// ---------------------------------------------------------------------------
//  One looper strip (6 in the main window)
// ---------------------------------------------------------------------------
class LooperStrip : public Component, public FileDragAndDropTarget
{
public:
    static constexpr int kHeight = 112;
    LooperStrip (Ctx& c, gx::Looper& l, int idx, LooperHost& h) : ctx (c), lp (l), index (idx), host (h), wave (l)
    {
        addAndMakeVisible (wave);
        wave.onMenu = [this] { showMenu(); };
        wave.onSelect = [this] { if (onSelect) onSelect (index); };
        auto addT = [&] (const char* id, const char* label, Colour cc) { auto t = std::make_unique<Toggle> (c, l, *l.findParam (id), cc, label); addAndMakeVisible (*t); toggles.push_back (std::move (t)); };
        addT ("play", "PLAY", col::play); addT ("rec", "REC", col::rec); addT ("oneshot", "1-SHOT", col::amber); addT ("ts", "STRETCH", col::amber); addT ("sync", "SYNC", col::cyan);
        auto addK = [&] (const char* id, Colour cc) { auto k = std::make_unique<Knob> (c, l, *l.findParam (id), cc, true); addAndMakeVisible (*k); knobs.push_back (std::move (k)); };
        for (auto* id : { "volume", "speed", "pitch", "xfade" }) addK (id, col::amber);
        for (auto* id : { "rndProb", "rndSize", "rndSmooth", "rndStep" }) addK (id, col::cyan);
        auto addC = [&] (const char* id, Colour cc) { auto ch = std::make_unique<Choice> (c, l, *l.findParam (id), cc, false); addAndMakeVisible (*ch); return ch; };
        gridC = addC ("grid", col::text); recC = addC ("recBars", col::rec); rndMode = addC ("rndMode", col::cyan); rndDiv = addC ("rndDiv", col::cyan);
        for (auto* lb : { &lenL, &gridL, &recL, &rndL, &lenText })
        { lb->setFont (uiFont (9.5f, true)); lb->setColour (Label::textColourId, col::dim); addAndMakeVisible (lb); }
        lenL.setText ("LENGTH", dontSendNotification); gridL.setText ("GRID", dontSendNotification);
        recL.setText ("REC", dontSendNotification); rndL.setText ("RANDOM LOOP", dontSendNotification); rndL.setColour (Label::textColourId, col::cyan);
        lenText.setColour (Label::textColourId, col::text); lenText.setJustificationType (Justification::centred); lenText.setFont (uiFont (10.5f, true));
        lenText.setTooltip ("Musical length of the sample. Set automatically on load / bar recording; correct it with 1/2 and x2");
        halfB.setButtonText ("1/2"); dblB.setButtonText ("x2");
        halfB.onClick = [this] { auto* p = lp.findParam ("beats"); p->set (jmax (0.25f, p->get() * 0.5f)); };
        dblB.onClick  = [this] { auto* p = lp.findParam ("beats"); p->set (jmin (256.f, p->get() * 2.f)); };
        halfB.setTooltip ("Halve the musical length (loop plays twice as fast when synced)"); dblB.setTooltip ("Double the musical length");
        for (auto* b : { &loadB, &writeB, &cropB, &undoB, &moreB, &rndB, &fxB, &halfB, &dblB }) addAndMakeVisible (*b);
        fxB.setButtonText ("FX"); fxB.setColour (TextButton::buttonColourId, col::panel2);
        fxB.setTooltip ("FX dice: puts 1-2 random effects (with random settings) on this loop track. Click again = new ones. Shift-click = effects off (dry).");
        fxB.onClick = [this] { randomFx (ModifierKeys::currentModifiers.isShiftDown()); };
        loadB.setButtonText ("LOAD"); writeB.setButtonText ("WRITE"); cropB.setButtonText ("CROP"); undoB.setButtonText ("UNDO"); moreB.setButtonText ("MORE"); rndB.setButtonText ("RND");
        loadB.onClick  = [this] { host.chooseFile (index, false); };
        writeB.onClick = [this] { host.writeLoop (index); };
        cropB.onClick  = [this] { host.cropLoop (index); };
        undoB.onClick  = [this] { host.undoLoop (index); };
        moreB.onClick  = [this] { showMore(); };
        rndB.onClick   = [this] { randomize (ModifierKeys::currentModifiers.isShiftDown()); };
        rndB.setColour (TextButton::buttonColourId, col::panel2);
        loadB.setTooltip ("Load audio (or drag & drop any file). Right-click the waveform for more.");
        writeB.setTooltip ("Export the loop to a WAV file");
        cropB.setTooltip ("Crop the sample to the loop selection (undoable)");
        moreB.setTooltip ("EQ, crusher, filters, clock source, loop automation...");
        rndB.setTooltip ("Random loop: new grid-snapped selection, speed, pitch, random mode... Shift = only the selection");
        addAndMakeVisible (meter);
    }
    std::function<void (int)> onSelect;

    bool isInterestedInFileDrag (const StringArray&) override { return true; }
    void fileDragEnter (const StringArray&, int, int) override { wave.dragOver = true; wave.repaint(); }
    void fileDragExit (const StringArray&) override { wave.dragOver = false; wave.repaint(); }
    void filesDropped (const StringArray& files, int, int) override
    {
        wave.dragOver = false; wave.repaint();
        if (files.isEmpty()) return;
        File f (files[0]);
        AudioFormatManager fm; fm.registerBasicFormats();
        if (fm.findFormatForFileExtension (f.getFileExtension()) != nullptr) host.loadAudio (index, f);
        else host.loadRawData (index, f);
    }
    void paint (Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (col::panel); g.fillRect (b);
        g.setColour (selected ? col::text : col::frame.withAlpha (0.45f)); g.drawRect (b, selected ? 1.5f : 1.f);
        g.setColour (col::text); g.setFont (headFont (20.f));
        g.drawSingleLineText ("[" + String (index + 1) + "]", 21, 28, Justification::horizontallyCentred);
        g.setColour (col::dim); g.setFont (uiFont (8.5f, true));
        g.drawSingleLineText ("LOOP", 21, 44, Justification::horizontallyCentred);
    }
    void resized() override
    {
        auto b = getLocalBounds().reduced (4);
        auto left = b.removeFromLeft (38); meter.setBounds (left.withTrimmedTop (50).reduced (11, 2));
        auto right = b.removeFromRight (jmin (720, (int) (b.getWidth() * 0.55f))); b.removeFromRight (6);
        wave.setBounds (b);
        const int W = right.getWidth();
        // row 1: transport | buffer operations
        auto row1 = right.removeFromTop (26);
        const int tw = W * 52 / 100 / 5;
        for (auto& t : toggles) t->setBounds (row1.removeFromLeft (tw).reduced (2, 0));
        row1.removeFromLeft (8);
        const int bw = row1.getWidth() / 7;
        for (auto* bt : { &loadB, &writeB, &cropB, &undoB, &moreB, &rndB, &fxB }) bt->setBounds (row1.removeFromLeft (bw).reduced (2, 0));
        right.removeFromTop (5);
        // row 2: length (bars) | grid | rec length | random loop
        auto row2 = right.removeFromTop (24);
        lenL.setBounds (row2.removeFromLeft (52)); halfB.setBounds (row2.removeFromLeft (32).reduced (1, 0));
        lenText.setBounds (row2.removeFromLeft (W * 17 / 100)); dblB.setBounds (row2.removeFromLeft (32).reduced (1, 0));
        row2.removeFromLeft (8);
        gridL.setBounds (row2.removeFromLeft (36)); gridC->setBounds (row2.removeFromLeft (58).reduced (1, 0));
        row2.removeFromLeft (8);
        recL.setBounds (row2.removeFromLeft (30)); recC->setBounds (row2.removeFromLeft (W * 12 / 100).reduced (1, 0));
        row2.removeFromLeft (8);
        rndL.setBounds (row2.removeFromLeft (88));
        rndMode->setBounds (row2.removeFromLeft (row2.getWidth() / 2).reduced (1, 0)); rndDiv->setBounds (row2.reduced (1, 0));
        right.removeFromTop (5);
        // row 3: knobs
        const int kw = right.getWidth() / 8;
        for (auto& k : knobs) k->setBounds (right.removeFromLeft (kw));
    }
    void refresh()
    {
        wave.refresh(); meter.set (lp.meter[0], lp.meter[1]);
        for (auto& t : toggles) t->refresh(); for (auto& k : knobs) k->refresh();
        for (auto* c : { gridC.get(), recC.get(), rndMode.get(), rndDiv.get() }) c->refresh();
        const float beats = lp.findParam ("beats")->get();
        const String txt = beats >= 4.f ? String (beats / 4.f, beats / 4.f == std::floor (beats / 4.f) ? 0 : 2) + (beats == 4.f ? " BAR" : " BARS")
                                        : String (beats, beats == std::floor (beats) ? 0 : 2) + (beats == 1.f ? " BEAT" : " BEATS");
        if (lenText.getText() != txt) lenText.setText (txt, dontSendNotification);
        undoB.setEnabled (host.canUndo (index));
        if (more != nullptr) more->refresh();
    }
    void setSelected (bool s) { if (s != selected) { selected = s; repaint(); } }
    gx::Looper& looper() { return lp; }
    // --- FX dice for this track
    void randomFx (bool dry)
    {
        static gx::Rng r ((uint64) Time::getHighResolutionTicks() ^ 0xf00d);
        gx::randomFxChain (ctx.engine, index, r, fxChain, dry);
        setFxLabel();
        if (onRouting) onRouting();
    }
    void setFxLabel()
    {
        wave.fxText = fxChain.empty() ? String() : "FX: " + joinChain();
        fxB.setToggleState (! fxChain.empty(), dontSendNotification);
    }
    String joinChain() const { StringArray a; for (auto& f : fxChain) a.add (String (f).toUpperCase()); return a.joinIntoString (" > "); }
    std::vector<std::string> fxChain;
    std::function<void()> onRouting;
    // areas for the help overlay (in this strip's coordinates)
    Rectangle<int> waveArea() const { return wave.getBounds(); }
    Rectangle<int> transportArea() const { return toggles.front()->getBounds().getUnion (toggles.back()->getBounds()); }
    Rectangle<int> diceArea() const { return rndB.getBounds().getUnion (fxB.getBounds()); }
    Rectangle<int> lengthArea() const { return lenL.getBounds().getUnion (rndDiv->getBounds()); }
    Rectangle<int> knobArea() const { return knobs.front()->getBounds(); }

    void randomize (bool selectionOnly)
    {
        static gx::Rng r ((uint64) Time::getHighResolutionTicks() ^ 0x55aa);
        if (! selectionOnly) gx::randomizeModule (lp, r);
        gx::randomLoopRegion (lp, r);
    }
private:
    void showMenu()
    {
        PopupMenu m;
        m.addItem (1, "Load audio file...");
        m.addItem (2, "Load ANY file as raw data (Data Recorder)...");
        m.addSeparator();
        m.addItem (3, "New empty buffer 4 s"); m.addItem (4, "New empty buffer 10 s"); m.addItem (5, "New empty buffer 30 s");
        m.addItem (6, "Erase loop");
        m.addSeparator();
        m.addItem (7, "Full loop + full zone");
        m.addItem (9, "Random loop (RND)");
        m.addItem (8, "Write loop to WAV...");
        m.showMenuAsync (PopupMenu::Options(), [this] (int r)
        {
            switch (r)
            {
                case 1: host.chooseFile (index, false); break;
                case 2: host.chooseFile (index, true); break;
                case 3: host.newEmpty (index, 4); break; case 4: host.newEmpty (index, 10); break; case 5: host.newEmpty (index, 30); break;
                case 6: host.newEmpty (index, 0); break;
                case 7: wave.resetFull(); break;
                case 8: host.writeLoop (index); break;
                case 9: randomize (false); break;
                default: break;
            }
        });
    }
    void showMore()
    {
        auto panel = std::make_unique<ModulePanel> (ctx, lp, 8, false);
        panel->setSize (720, panel->preferredHeight (720));
        more = panel.get();
        CallOutBox::launchAsynchronously (std::move (panel), moreB.getScreenBounds(), nullptr);
    }
    Ctx& ctx; gx::Looper& lp; int index; LooperHost& host; Waveform wave; Meter meter;
    std::vector<std::unique_ptr<Toggle>> toggles; std::vector<std::unique_ptr<Knob>> knobs;
    std::unique_ptr<Choice> gridC, recC, rndMode, rndDiv;
    Label lenL, gridL, recL, rndL, lenText;
    TextButton loadB, writeB, cropB, undoB, moreB, rndB, fxB, halfB, dblB;
    Component::SafePointer<ModulePanel> more; bool selected = false;
};

// ---------------------------------------------------------------------------
//  The routing matrix, LAB-MATRIX style: OUTS across the top, INS down the left.
//  Bigger cells, grouped by kind, COMPACT hides rarely used ports.
// ---------------------------------------------------------------------------
class MatrixGrid : public Component, public SettableTooltipClient
{
public:
    static constexpr int kCell = 22, kRowLabel = 200, kColLabel = 168, kGap = 12, kCaption = 20;
    MatrixGrid (Ctx& c) : ctx (c) { layout(); }

    std::function<void()> onChange;
    bool compact = true;

    // group of a port: 0 inputs/outputs, 1 loopers, 2 sources, 3 fx, 4 spectral, 5 mix & space
    int groupOf (int module) const
    {
        if (module < 0) return 0;
        auto& m = *ctx.engine.modules[(size_t) module];
        if (m.type == "looper") return 1;
        switch (m.category) { case gx::Category::Source: return 2; case gx::Category::Processor: return 3; case gx::Category::Spectral: return 4; default: return 5; }
    }
    static const char* groupName (int g, bool outs)
    { static const char* n[] = { "AUDIO IN", "LOOPERS", "SOURCES", "EFFECTS", "SPECTRAL", "MIX & SPACE" }; return g == 0 && ! outs ? "OUTPUTS" : n[g]; }

    bool hiddenSource (int s) const
    {
        if (! compact) return false;
        auto& e = ctx.engine;
        for (int d = 0; d < e.numDests(); ++d) if (e.getConnection (s, d) > 0) return false;
        const String n (e.sourceName (s));
        return n.contains ("Audio In 5") || n.contains ("Audio In 7") || n.contains ("Spk 5/6") || n.contains ("Spk 7/8") || n.contains ("Mixer Bus 3") || n.contains ("Mixer Bus 4");
    }
    bool hiddenDest (int d) const
    {
        if (! compact) return false;
        auto& e = ctx.engine;
        for (int s = 0; s < e.numSources(); ++s) if (e.getConnection (s, d) > 0) return false;
        const String n (e.destName (d));
        return n.contains ("Direct Out 5") || n.contains ("Direct Out 7") || n.contains ("Mixer Ch 9") || n.contains ("Mixer Ch 10")
            || n.contains ("Tropical Mixer In 4") || n.contains ("Tropical Mixer In 5");
    }

    void layout()
    {
        auto& e = ctx.engine;
        cols.clear(); rows.clear(); colX.clear(); rowY.clear(); colGroupStart.clear(); rowGroupStart.clear();
        for (int g = 0; g < 6; ++g) for (int s = 0; s < e.numSources(); ++s) if (groupOf (e.sourceModule (s)) == g && ! hiddenSource (s)) cols.push_back (s);
        const int dOrder[] = { 1, 2, 3, 4, 5, 0 };   // outputs (MASTER, direct outs) last
        for (int g : dOrder) for (int d = 0; d < e.numDests(); ++d) if (groupOf (e.destModule (d)) == g && ! hiddenDest (d)) rows.push_back (d);
        int x = kRowLabel, prevG = -1;
        for (int s : cols) { const int g = groupOf (e.sourceModule (s)); if (g != prevG) { if (prevG >= 0) x += kGap; colGroupStart.push_back ({ g, x }); prevG = g; } colX.push_back (x); x += kCell; }
        int y = kColLabel + kCaption; prevG = -1;
        for (int d : rows) { const int g = groupOf (e.destModule (d)); if (g != prevG) { if (prevG >= 0) y += kGap; rowGroupStart.push_back ({ g, y }); prevG = g; } rowY.push_back (y); y += kCell; }
        setSize (x + 20, y + 20);
        repaint();
    }

    void paint (Graphics& g) override
    {
        auto& e = ctx.engine;
        g.fillAll (col::bg);
        // readout of the hovered cell
        g.setFont (uiFont (11.f, true));
        if (hoverC >= 0 && hoverR >= 0)
        {
            const int s = cols[(size_t) hoverC], d = rows[(size_t) hoverR]; const float lvl = e.getConnection (s, d);
            g.setColour (col::text);
            g.drawFittedText (String (e.sourceName (s)).toUpperCase() + "\n->  " + String (e.destName (d)).toUpperCase() + "\n" + (lvl > 0 ? String (roundToInt (lvl * 100)) + " %" : String ("off")),
                              8, 8, kRowLabel - 16, 64, Justification::topLeft, 3);
        }
        else
        {
            g.setColour (col::dim);
            g.drawFittedText ("OUTS on top, INS on the left.\nclick = connect / disconnect\ndrag up/down = level\nright-click = clear", 8, 8, kRowLabel - 16, 70, Justification::topLeft, 4);
        }
        // group captions for columns
        g.setFont (headFont (11.f));
        for (size_t i = 0; i < colGroupStart.size(); ++i)
        {
            const int gx0 = colGroupStart[i].second, gx1 = i + 1 < colGroupStart.size() ? colGroupStart[i + 1].second - kGap : colX.back() + kCell;
            g.setColour (col::frame.withAlpha (0.6f)); g.fillRect (gx0, kColLabel + kCaption - 3, gx1 - gx0, 1);
            g.setColour (col::dim); g.drawFittedText (groupName (colGroupStart[i].first, true), gx0, kColLabel + 2, gx1 - gx0, kCaption - 6, Justification::centredLeft, 1, 0.6f);
        }
        // column labels (rotated boxes)
        for (size_t c = 0; c < cols.size(); ++c)
        {
            const int s = cols[c]; const int x = colX[c]; const int sm = e.sourceModule (s);
            const Colour cc = (int) c == hoverC ? Colours::white : (sm < 0 ? col::text : col::forCategory (e.modules[(size_t) sm]->category));
            Graphics::ScopedSaveState st (g);
            g.addTransform (AffineTransform::rotation (-MathConstants<float>::halfPi, (float) x, (float) kColLabel));
            boxedLabel (g, Rectangle<float> ((float) x + 2, (float) kColLabel + 1, (float) kColLabel - 8, (float) kCell - 2), e.sourceName (s), cc, 10.5f, Justification::centredLeft, (int) c == hoverC);
        }
        // rows
        for (size_t r = 0; r < rows.size(); ++r)
        {
            const int d = rows[r], y = rowY[r]; const int dm = e.destModule (d);
            const Colour cc = (int) r == hoverR ? Colours::white : (dm < 0 ? col::text : col::forCategory (e.modules[(size_t) dm]->category));
            boxedLabel (g, Rectangle<float> (8.f, (float) y + 1, (float) kRowLabel - 14, (float) kCell - 2), e.destName (d), cc, 10.5f, Justification::centredLeft, (int) r == hoverR);
            for (size_t c = 0; c < cols.size(); ++c)
            {
                const int s = cols[c], x = colX[c];
                auto cell = Rectangle<float> ((float) x, (float) y, (float) kCell, (float) kCell);
                g.setColour ((int) c == hoverC || (int) r == hoverR ? Colour (0xff262626) : Colour (0xff161616)); g.fillRect (cell);
                g.setColour (col::line); g.drawRect (cell, 0.5f);
                if (e.sourceModule (s) >= 0 && e.sourceModule (s) == dm) continue;
                auto pin = cell.reduced (5.f);
                g.setColour (Colours::black); g.fillRect (pin);
                const float tgt = e.getConnection (s, d), cur = e.connectionLevel (s, d);
                if (tgt > 0 || cur > 0)
                {
                    const float lvl = jmax (cur, tgt * 0.35f);
                    const Colour pc = e.sourceModule (s) < 0 ? col::text : col::forCategory (e.modules[(size_t) e.sourceModule (s)]->category);
                    g.setColour (pc.withAlpha (0.45f + 0.55f * jmax (tgt, cur)));
                    g.fillRect (pin.withSizeKeepingCentre (pin.getWidth() * (0.5f + 0.5f * lvl), pin.getHeight() * (0.5f + 0.5f * lvl)));
                }
            }
        }
        // row group captions
        g.setFont (headFont (10.f));
        for (auto& [grp, y] : rowGroupStart) { g.setColour (col::dim); g.drawText (groupName (grp, false), 8, y - kGap - 2, kRowLabel, kGap + 2, Justification::bottomLeft); }
    }
    void mouseMove (const MouseEvent& e) override { setHover (e.getPosition()); }
    void mouseExit (const MouseEvent&) override { hoverC = hoverR = -1; repaint(); }
    void mouseDown (const MouseEvent& ev) override
    {
        setHover (ev.getPosition());
        if (hoverC < 0 || hoverR < 0) return;
        if (ev.mods.isPopupMenu()) { cellMenu(); return; }
        dragS = cols[(size_t) hoverC]; dragD = rows[(size_t) hoverR];
        dragStartLevel = ctx.engine.getConnection (dragS, dragD); dragged = false;
    }
    void mouseDrag (const MouseEvent& ev) override
    {
        if (dragS < 0) return;
        const float lvl = jlimit (0.f, 1.f, (dragStartLevel > 0 ? dragStartLevel : 1.f) - (float) ev.getDistanceFromDragStartY() / 120.f);
        if (std::abs (ev.getDistanceFromDragStartY()) > 2) dragged = true;
        if (dragged) { ctx.engine.setConnection (dragS, dragD, lvl); repaint(); if (onChange) onChange(); }
    }
    void mouseUp (const MouseEvent&) override
    {
        if (dragS >= 0 && ! dragged) { ctx.engine.setConnection (dragS, dragD, ctx.engine.getConnection (dragS, dragD) > 0 ? 0.f : 1.f); if (onChange) onChange(); }
        dragS = dragD = -1; repaint();
    }
private:
    void cellMenu()
    {
        const int s = cols[(size_t) hoverC], d = rows[(size_t) hoverR]; auto& e = ctx.engine;
        PopupMenu m;
        m.addItem (1, "Disconnect");
        m.addItem (2, "Clear output: " + String (e.sourceName (s)));
        m.addItem (3, "Clear input: " + String (e.destName (d)));
        for (int l : { 25, 50, 75, 100 }) m.addItem (10 + l, "Level " + String (l) + " %");
        m.showMenuAsync (PopupMenu::Options(), [this, s, d] (int r)
        {
            auto& en = ctx.engine;
            if (r == 1) en.setConnection (s, d, 0);
            else if (r == 2) for (int k = 0; k < en.numDests(); ++k) en.setConnection (s, k, 0);
            else if (r == 3) for (int k = 0; k < en.numSources(); ++k) en.setConnection (k, d, 0);
            else if (r > 10) en.setConnection (s, d, (float) (r - 10) / 100.f);
            repaint(); if (onChange) onChange();
        });
    }
    void setHover (Point<int> p)
    {
        int nc = -1, nr = -1;
        for (size_t c = 0; c < colX.size(); ++c) if (p.x >= colX[c] && p.x < colX[c] + kCell) { nc = (int) c; break; }
        for (size_t r = 0; r < rowY.size(); ++r) if (p.y >= rowY[r] && p.y < rowY[r] + kCell) { nr = (int) r; break; }
        if (p.y < kColLabel + kCaption) nr = -1;
        if (nc != hoverC || nr != hoverR)
        {
            hoverC = nc; hoverR = nr; repaint();
            if (nc >= 0 && nr >= 0) setTooltip (String (ctx.engine.sourceName (cols[(size_t) nc])) + "  ->  " + String (ctx.engine.destName (rows[(size_t) nr])));
            else setTooltip ({});
        }
    }
    Ctx& ctx;
    std::vector<int> cols, rows, colX, rowY; std::vector<std::pair<int, int>> colGroupStart, rowGroupStart;
    int hoverC = -1, hoverR = -1, dragS = -1, dragD = -1; float dragStartLevel = 0; bool dragged = false;
};

// Plain-language list of the active connections, with level and delete, plus "add"
class PatchList : public Component
{
public:
    explicit PatchList (Ctx& c) : ctx (c)
    {
        view.setViewedComponent (&content, false); view.setScrollBarsShown (true, false); addAndMakeVisible (view);
        fromBox.setTextWhenNothingSelected ("from..."); toBox.setTextWhenNothingSelected ("to...");
        for (int s = 0; s < c.engine.numSources(); ++s) fromBox.addItem (c.engine.sourceName (s), s + 1);
        for (int d = 0; d < c.engine.numDests(); ++d) toBox.addItem (c.engine.destName (d), d + 1);
        addB.setButtonText ("+ CONNECT");
        addB.onClick = [this]
        {
            const int s = fromBox.getSelectedId() - 1, d = toBox.getSelectedId() - 1;
            if (s >= 0 && d >= 0) { ctx.engine.setConnection (s, d, 1.f); rebuild(); if (onChange) onChange(); }
        };
        for (auto* comp : { (Component*) &fromBox, (Component*) &toBox, (Component*) &addB }) addAndMakeVisible (comp);
        rebuild();
    }
    std::function<void()> onChange;
    void paint (Graphics& g) override
    {
        g.fillAll (col::panel); g.setColour (col::frame.withAlpha (0.45f)); g.drawRect (getLocalBounds(), 1);
        g.setColour (col::text); g.setFont (headFont (13.f)); g.drawText ("ACTIVE CONNECTIONS (" + String (items.size()) + ")", 8, 4, getWidth() - 16, 22, Justification::centredLeft);
    }
    void resized() override
    {
        auto b = getLocalBounds().reduced (6); b.removeFromTop (24);
        auto add = b.removeFromBottom (86);
        fromBox.setBounds (add.removeFromTop (26)); add.removeFromTop (3); toBox.setBounds (add.removeFromTop (26)); add.removeFromTop (3); addB.setBounds (add.removeFromTop (26));
        view.setBounds (b.withTrimmedBottom (6));
        layoutItems();
    }
    void rebuild()
    {
        auto& e = ctx.engine;
        std::vector<std::pair<int, int>> now;
        for (int s = 0; s < e.numSources(); ++s) for (int d = 0; d < e.numDests(); ++d) if (e.getConnection (s, d) > 0) now.push_back ({ s, d });
        if (now == shown) { for (auto& it : items) it->level.setValue (e.getConnection (it->s, it->d), dontSendNotification); return; }
        shown = now; items.clear(); content.removeAllChildren();
        for (auto [s, d] : now)
        {
            auto it = std::make_unique<Item>(); it->s = s; it->d = d;
            it->label.setText (String (e.sourceName (s)) + "  ->  " + String (e.destName (d)), dontSendNotification);
            it->label.setFont (uiFont (10.f, true)); it->label.setColour (Label::textColourId, col::text);
            it->level.setSliderStyle (Slider::LinearBar); it->level.setRange (0, 1, 0.01); it->level.setValue (e.getConnection (s, d), dontSendNotification);
            it->level.setTextValueSuffix (""); it->level.setColour (Slider::textBoxTextColourId, col::text);
            it->level.textFromValueFunction = [] (double v) { return String (roundToInt (v * 100)) + " %"; };
            it->level.onValueChange = [this, s, d, sl = &it->level] { ctx.engine.setConnection (s, d, jmax (0.01f, (float) sl->getValue())); };
            it->del.setButtonText ("X");
            it->del.onClick = [this, s, d] { ctx.engine.setConnection (s, d, 0); MessageManager::callAsync ([this] { rebuild(); if (onChange) onChange(); }); };
            content.addAndMakeVisible (it->label); content.addAndMakeVisible (it->level); content.addAndMakeVisible (it->del);
            items.push_back (std::move (it));
        }
        layoutItems(); repaint();
    }
private:
    void layoutItems()
    {
        const int w = jmax (100, view.getWidth() - 10);
        content.setSize (w, (int) items.size() * 46 + 4);
        for (size_t i = 0; i < items.size(); ++i)
        {
            auto r = Rectangle<int> (0, (int) i * 46, w, 44);
            items[i]->label.setBounds (r.removeFromTop (20));
            items[i]->del.setBounds (r.removeFromRight (28).reduced (2)); items[i]->level.setBounds (r.reduced (2));
        }
    }
    struct Item { int s = 0, d = 0; Label label; Slider level; TextButton del; };
    Ctx& ctx; Viewport view; Component content; std::vector<std::unique_ptr<Item>> items; std::vector<std::pair<int, int>> shown;
    ComboBox fromBox, toBox; TextButton addB;
};

class MatrixView : public Component
{
public:
    MatrixView (Ctx& c) : ctx (c), grid (c), list (c)
    {
        view.setViewedComponent (&grid, false); view.setScrollBarsShown (true, true); addAndMakeVisible (view);
        addAndMakeVisible (list);
        clear.setButtonText ("CLEAR"); clear.onClick = [this] { ctx.engine.clearMatrix(); changed(); }; addAndMakeVisible (clear);
        clear.setTooltip ("Remove every connection");
        compactB.setButtonText ("COMPACT"); compactB.setClickingTogglesState (true); compactB.setToggleState (true, dontSendNotification);
        compactB.setTooltip ("Hide rarely used ports (Audio In 5-8, Direct Out 5-8, Mixer Ch 9/10...). Connected ports always stay visible.");
        compactB.onClick = [this] { grid.compact = compactB.getToggleState(); grid.layout(); };
        addAndMakeVisible (compactB);
        rndB.setButtonText ("RANDOM PATCH"); rndB.setTooltip ("New random routing: every looper with audio -> up to 2 effects -> mixer -> master (never silent, never a feedback loop)");
        rndB.onClick = [this] { static gx::Rng r ((uint64) Time::getHighResolutionTicks() ^ 0x77); gx::randomPatch (ctx.engine, r); changed(); };
        addAndMakeVisible (rndB);
        ramp.setSliderStyle (Slider::LinearHorizontal); ramp.setRange (0, 120000, 1); ramp.setSkewFactorFromMidPoint (1000);
        ramp.setTextBoxStyle (Slider::TextBoxRight, false, 80, 20); ramp.setTextValueSuffix (" ms");
        ramp.setValue (c.engine.rampMs.load(), dontSendNotification);
        ramp.onValueChange = [this] { ctx.engine.rampMs = (float) ramp.getValue(); };
        ramp.setTooltip ("Fade time of every connection change (up to 2 minutes)");
        rampL.setText ("RAMP", dontSendNotification); rampL.setFont (uiFont (10.f, true)); addAndMakeVisible (ramp); addAndMakeVisible (rampL);
        grid.onChange = [this] { list.rebuild(); };
        list.onChange = [this] { grid.layout(); };
    }
    void paint (Graphics& g) override
    {
        g.fillAll (col::bg);
        g.setColour (col::text); g.setFont (headFont (20.f));
        g.drawSingleLineText (String (CRL_PRODUCT_NAME) + "-MATRIX", getWidth() - 12, 25, Justification::right);
    }
    void resized() override
    {
        auto b = getLocalBounds(); auto top = b.removeFromTop (34).reduced (4);
        clear.setBounds (top.removeFromLeft (80)); top.removeFromLeft (6);
        compactB.setBounds (top.removeFromLeft (96)); top.removeFromLeft (6);
        rndB.setBounds (top.removeFromLeft (130)); top.removeFromLeft (16);
        rampL.setBounds (top.removeFromLeft (44)); ramp.setBounds (top.removeFromLeft (300));
        list.setBounds (b.removeFromRight (300).reduced (4, 0));
        view.setBounds (b);
    }
    void changed() { grid.layout(); list.rebuild(); }
    void refresh()
    {
        grid.repaint(); ramp.setValue (ctx.engine.rampMs.load(), dontSendNotification);
        if (++tick % 10 == 0) list.rebuild();   // picks up changes from snapshots / random patch
    }
private:
    Ctx& ctx; MatrixGrid grid; PatchList list; Viewport view; TextButton clear, compactB, rndB; Slider ramp; Label rampL; int tick = 0;
};

// ---------------------------------------------------------------------------
//  Mixer: 10 channel strips + 4 busses + master
// ---------------------------------------------------------------------------
class Fader : public ParamControl
{
public:
    Fader (Ctx& c, gx::Module& m, gx::Param& p, Colour a) : ParamControl (c, m, p, a)
    {
        s.setSliderStyle (Slider::LinearVertical); s.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        s.setRange (0, 1); s.setDoubleClickReturnValue (true, p.toNorm (p.defV));
        s.setColour (Slider::trackColourId, a); s.setColour (Slider::thumbColourId, col::text); s.setColour (Slider::backgroundColourId, col::line);
        s.onValueChange = [this] { param.setNorm ((float) s.getValue()); };
        s.addMouseListener (this, false); addAndMakeVisible (s); refresh();
    }
    void mouseDown (const MouseEvent& e) override { if (e.mods.isPopupMenu()) menu(); }
    void resized() override { s.setBounds (getLocalBounds()); }
    void refresh() override { if (! s.isMouseButtonDown()) s.setValue (param.getNorm(), dontSendNotification); }
private:
    Slider s;
};

class MixerView : public Component
{
public:
    MixerView (Ctx& c) : ctx (c), mixer (*static_cast<gx::Mixer*> (c.engine.findModule ("mixer")))
    {
        auto P = [this] (const std::string& id) -> gx::Param& { return *mixer.findParam (id); };
        for (int k = 0; k < gx::Mixer::kCh; ++k)
        {
            const std::string s = std::to_string (k + 1);
            auto& st = strips[k];
            st.fader = std::make_unique<Fader> (c, mixer, P ("gain" + s), col::green);
            st.pan   = std::make_unique<Knob> (c, mixer, P ("pan" + s), col::green, true);
            st.send  = std::make_unique<Knob> (c, mixer, P ("send" + s), col::green, true);
            st.mute  = std::make_unique<Toggle> (c, mixer, P ("mute" + s), col::rec, "M");
            st.solo  = std::make_unique<Toggle> (c, mixer, P ("solo" + s), col::amber, "S");
            st.dest  = std::make_unique<Choice> (c, mixer, P ("dest" + s), col::green);
            st.src.setTextWhenNothingSelected ("source...");
            st.src.onChange = [this, k] { patchChannel (k); };
            for (auto* comp : { (Component*) st.fader.get(), (Component*) st.pan.get(), (Component*) st.send.get(), (Component*) st.mute.get(), (Component*) st.solo.get(), (Component*) st.dest.get(), (Component*) &st.src, (Component*) &st.meter })
                addAndMakeVisible (comp);
        }
        for (int b = 0; b < gx::Mixer::kBus; ++b)
        {
            const std::string s = std::to_string (b + 1);
            busF[b] = std::make_unique<Fader> (c, mixer, P ("busGain" + s), col::cyan);
            busT[b] = std::make_unique<Toggle> (c, mixer, P ("busToMaster" + s), col::cyan, "> MST");
            addAndMakeVisible (*busF[b]); addAndMakeVisible (*busT[b]);
        }
        masterF = std::make_unique<Fader> (c, mixer, P ("master"), col::amber); addAndMakeVisible (*masterF); addAndMakeVisible (masterMeter);
        toMaster.setButtonText ("MIXER MASTER -> MASTER OUT"); toMaster.setClickingTogglesState (true);
        toMaster.onClick = [this] { ctx.engine.setConnection (ctx.engine.findSource ("Mixer Master"), 0, toMaster.getToggleState() ? 1.f : 0.f); };
        addAndMakeVisible (toMaster);
        fillSources();
    }
    void paint (Graphics& g) override
    {
        g.fillAll (col::bg);
        auto strip = [&] (Rectangle<int> r, const String& t, Colour c)
        {
            g.setColour (col::panel); g.fillRect (r); g.setColour (col::frame.withAlpha (0.45f)); g.drawRect (r, 1);
            boxedLabel (g, r.removeFromTop (22).reduced (3, 2).toFloat(), t, c, 10.f, Justification::centred);
        };
        for (int k = 0; k < gx::Mixer::kCh; ++k) strip (stripBounds (k), "CH " + String (k + 1), col::text);
        for (int b = 0; b < gx::Mixer::kBus; ++b) strip (busBounds (b), "BUS " + String (b + 1), col::cyan);
        strip (masterBounds(), "MASTER", col::text);
    }
    void resized() override
    {
        for (int k = 0; k < gx::Mixer::kCh; ++k)
        {
            auto r = stripBounds (k).reduced (4); r.removeFromTop (20);
            auto& st = strips[k];
            st.src.setBounds (r.removeFromTop (22)); r.removeFromTop (2);
            st.dest->setBounds (r.removeFromTop (42));
            st.pan->setBounds (r.removeFromTop (60)); st.send->setBounds (r.removeFromTop (60));
            auto ms = r.removeFromTop (26); st.mute->setBounds (ms.removeFromLeft (ms.getWidth() / 2).reduced (1)); st.solo->setBounds (ms.reduced (1));
            st.meter.setBounds (r.removeFromRight (8).reduced (0, 4)); st.fader->setBounds (r);
        }
        for (int b = 0; b < gx::Mixer::kBus; ++b) { auto r = busBounds (b).reduced (4); r.removeFromTop (16); busT[b]->setBounds (r.removeFromTop (28)); busF[b]->setBounds (r); }
        auto r = masterBounds().reduced (4); r.removeFromTop (16); toMaster.setBounds (r.removeFromBottom (24));
        masterMeter.setBounds (r.removeFromRight (10)); masterF->setBounds (r);
    }
    void refresh()
    {
        for (int k = 0; k < gx::Mixer::kCh; ++k)
        {
            auto& st = strips[k];
            st.fader->refresh(); st.pan->refresh(); st.send->refresh(); st.mute->refresh(); st.solo->refresh(); st.dest->refresh();
            st.meter.set (mixer.channelMeter[k][0], mixer.channelMeter[k][1]);
        }
        for (int b = 0; b < gx::Mixer::kBus; ++b) { busF[b]->refresh(); busT[b]->refresh(); }
        masterF->refresh(); masterMeter.set (mixer.meter[0], mixer.meter[1]);
        toMaster.setToggleState (ctx.engine.getConnection (ctx.engine.findSource ("Mixer Master"), 0) > 0, dontSendNotification);
    }
private:
    Rectangle<int> stripBounds (int k) const { const int w = jmax (70, (getWidth() - 20) / 16); return { 4 + k * w, 4, w - 4, getHeight() - 8 }; }
    Rectangle<int> busBounds (int b) const { auto r = stripBounds (gx::Mixer::kCh + b); return r.translated (12, 0); }
    Rectangle<int> masterBounds() const { auto r = stripBounds (gx::Mixer::kCh + gx::Mixer::kBus); return r.translated (24, 0).withWidth (r.getWidth() * 2); }
    void fillSources()
    {
        auto& e = ctx.engine; const int me = e.indexOf (&mixer);
        for (auto& st : strips) { st.src.clear(); for (int s = 0; s < e.numSources(); ++s) if (e.sourceModule (s) != me) st.src.addItem (e.sourceName (s), s + 1); }
    }
    void patchChannel (int k)
    {
        auto& e = ctx.engine; const int s = strips[k].src.getSelectedId() - 1; if (s < 0) return;
        e.setConnection (s, e.findDest ("Mixer Ch " + std::to_string (k + 1)), 1.f);
        strips[k].src.setSelectedId (0, dontSendNotification);
        strips[k].src.setTextWhenNothingSelected (String (e.sourceName (s)));
    }
    struct Strip { std::unique_ptr<Fader> fader; std::unique_ptr<Knob> pan, send; std::unique_ptr<Toggle> mute, solo; std::unique_ptr<Choice> dest; ComboBox src; Meter meter; };
    Ctx& ctx; gx::Mixer& mixer; Strip strips[gx::Mixer::kCh];
    std::unique_ptr<Fader> busF[gx::Mixer::kBus], masterF; std::unique_ptr<Toggle> busT[gx::Mixer::kBus]; Meter masterMeter; TextButton toMaster;
};

// ---------------------------------------------------------------------------
//  Modulation: 4 global sources + list of assignments
// ---------------------------------------------------------------------------
class ModView : public Component
{
public:
    ModView (Ctx& c) : ctx (c)
    {
        for (int k = 0; k < gx::Engine::kModSources; ++k)
        {
            auto& r = rows[k]; auto& src = c.engine.modSrc[k];
            r.kind.addItemList ({ "Sine LFO", "Triangle LFO", "Square LFO", "Sample & Hold", "Drunk walk" }, 1);
            r.kind.setSelectedItemIndex (src.kind.load(), dontSendNotification);
            r.kind.onChange = [&src, &r] { src.kind = r.kind.getSelectedItemIndex(); };
            r.rate.setSliderStyle (Slider::LinearHorizontal); r.rate.setRange (0.01, 40, 0.01); r.rate.setSkewFactorFromMidPoint (1);
            r.rate.setTextBoxStyle (Slider::TextBoxRight, false, 64, 20); r.rate.setTextValueSuffix (" Hz");
            r.rate.setValue (src.rateHz.load(), dontSendNotification); r.rate.onValueChange = [&src, &r] { src.rateHz = (float) r.rate.getValue(); };
            r.clock.addItemList ({ "Free (Hz)", "Internal clock", "External clock", "Stoch A", "Stoch B" }, 1);
            r.clock.setSelectedItemIndex (src.clockSrc.load() + 1, dontSendNotification);
            r.clock.onChange = [&src, &r] { src.clockSrc = r.clock.getSelectedItemIndex() - 1; };
            for (size_t i = 0; i < gx::divisionNames().size(); ++i) r.div.addItem (gx::divisionNames()[i], (int) i + 1);
            r.div.setSelectedItemIndex (src.clockDiv.load(), dontSendNotification); r.div.onChange = [&src, &r] { src.clockDiv = r.div.getSelectedItemIndex(); };
            r.name.setText (String ("MOD ") + String::charToString ((juce_wchar) ('A' + k)), dontSendNotification);
            r.name.setColour (Label::textColourId, col::violet);
            for (auto* comp : { (Component*) &r.kind, (Component*) &r.rate, (Component*) &r.clock, (Component*) &r.div, (Component*) &r.name }) addAndMakeVisible (comp);
        }
        hint.setText ("Right-click any knob -> 'Modulate by' to assign. Purple dot = modulated, green dot = MIDI mapped.", dontSendNotification);
        hint.setColour (Label::textColourId, col::dim); addAndMakeVisible (hint);
        list.setViewedComponent (&listContent, false); addAndMakeVisible (list);
        rebuildList();
    }
    void paint (Graphics& g) override
    {
        g.fillAll (col::bg);
        for (int k = 0; k < gx::Engine::kModSources; ++k)
        {
            auto r = rowBounds (k); g.setColour (col::panel); g.fillRect (r); g.setColour (col::frame.withAlpha (0.45f)); g.drawRect (r, 1);
            auto bar = r.removeFromRight (120).reduced (10, 12).toFloat();
            g.setColour (col::line); g.fillRect (bar);
            const float v = ctx.engine.modSrc[k].display;
            g.setColour (col::violet); g.fillRect (bar.getCentreX() + jmin (0.f, v) * bar.getWidth() * 0.5f, bar.getY(), std::fabs (v) * bar.getWidth() * 0.5f, bar.getHeight());
        }
    }
    void resized() override
    {
        for (int k = 0; k < gx::Engine::kModSources; ++k)
        {
            auto r = rowBounds (k).reduced (6); r.removeFromRight (120);
            auto& row = rows[k];
            row.name.setBounds (r.removeFromLeft (60)); row.kind.setBounds (r.removeFromLeft (150).reduced (2, 6));
            row.clock.setBounds (r.removeFromLeft (150).reduced (2, 6)); row.div.setBounds (r.removeFromLeft (90).reduced (2, 6));
            row.rate.setBounds (r.reduced (4, 6));
        }
        auto b = getLocalBounds().withTrimmedTop (rowBounds (gx::Engine::kModSources - 1).getBottom() + 8).reduced (6);
        hint.setBounds (b.removeFromTop (20)); list.setBounds (b);
        layoutList();
    }
    void refresh() { repaint(); }
    void rebuildList()
    {
        items.clear(); listContent.removeAllChildren();
        auto& e = ctx.engine;
        for (int s = 0; s < gx::Engine::kModSlots; ++s)
        {
            auto& slot = e.modSlots[s];
            const int src = slot.source.load(), mi = slot.module.load(), pi = slot.param.load();
            if (src < 0 || mi < 0 || pi < 0 || mi >= (int) e.modules.size() || pi >= (int) e.modules[(size_t) mi]->params.size()) continue;
            auto it = std::make_unique<Item>();
            it->label.setText (String ("MOD ") + String::charToString ((juce_wchar) ('A' + src)) + "  ->  " + String (e.modules[(size_t) mi]->name) + " / " + String (e.modules[(size_t) mi]->params[(size_t) pi]->name), dontSendNotification);
            it->depth.setSliderStyle (Slider::LinearHorizontal); it->depth.setRange (-1, 1, 0.01); it->depth.setValue (slot.depth.load(), dontSendNotification);
            it->depth.setTextBoxStyle (Slider::TextBoxRight, false, 50, 20);
            it->depth.onValueChange = [&slot, d = &it->depth] { slot.depth = (float) d->getValue(); };
            it->del.setButtonText ("X");
            it->del.onClick = [this, &slot] { slot.source = -1; slot.module = -1; slot.param = -1; MessageManager::callAsync ([this] { rebuildList(); }); };
            listContent.addAndMakeVisible (it->label); listContent.addAndMakeVisible (it->depth); listContent.addAndMakeVisible (it->del);
            items.push_back (std::move (it));
        }
        layoutList();
    }
private:
    void layoutList()
    {
        const int w = jmax (300, list.getWidth() - 12);
        listContent.setSize (w, (int) items.size() * 28 + 4);
        for (size_t i = 0; i < items.size(); ++i)
        {
            auto r = Rectangle<int> (0, (int) i * 28, w, 26);
            items[i]->del.setBounds (r.removeFromRight (30).reduced (2)); items[i]->depth.setBounds (r.removeFromRight (260)); items[i]->label.setBounds (r);
        }
    }
    Rectangle<int> rowBounds (int k) const { return { 6, 6 + k * 48, getWidth() - 12, 44 }; }
    struct Row { ComboBox kind, clock, div; Slider rate; Label name; };
    struct Item { Label label; Slider depth; TextButton del; };
    Ctx& ctx; Row rows[gx::Engine::kModSources]; Label hint; Viewport list; Component listContent; std::vector<std::unique_ptr<Item>> items;
};

// ---------------------------------------------------------------------------
//  Rack: every processor as a panel, flowing in columns
// ---------------------------------------------------------------------------
class RackView : public Component
{
public:
    RackView (Ctx& c, std::function<bool (const gx::Module&)> filter, int columns = 5)
    {
        for (auto& m : c.engine.modules)
            if (filter (*m)) { auto p = std::make_unique<ModulePanel> (c, *m, columns); content.addAndMakeVisible (*p); panels.push_back (std::move (p)); }
        view.setViewedComponent (&content, false); view.setScrollBarsShown (true, false); addAndMakeVisible (view);
    }
    void resized() override
    {
        view.setBounds (getLocalBounds());
        const int W = getWidth() - 14, colW = jmax (360, W / jmax (1, W / 420));
        const int ncol = jmax (1, W / colW);
        std::vector<int> h ((size_t) ncol, 4);
        for (auto& p : panels)
        {
            const int c = (int) (std::min_element (h.begin(), h.end()) - h.begin());
            const int ph = p->preferredHeight (colW - 8);
            p->setBounds (4 + c * colW, h[(size_t) c], colW - 8, ph);
            h[(size_t) c] += ph + 8;
        }
        content.setSize (W, *std::max_element (h.begin(), h.end()) + 8);
    }
    void refresh() { for (auto& p : panels) if (p->isShowing()) p->refresh(); }
    void refreshRouting() { for (auto& p : panels) p->fillRoutingBoxes(); }
private:
    Viewport view; Component content; std::vector<std::unique_ptr<ModulePanel>> panels;
};
} // namespace ui
