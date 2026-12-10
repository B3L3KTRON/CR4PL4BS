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
//  Waveform with loop region, zoom zone and playhead
// ---------------------------------------------------------------------------
class Waveform : public Component
{
public:
    Waveform (gx::Looper& l) : lp (l) {}
    void refresh()
    {
        auto* b = lp.buffer();
        const bool changed = b != lastBuf || (b && b->length != lastLen) || lp.isRecording();
        if (changed) rebuild();
        repaint();
    }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Colours::black); g.fillRect (r);
        g.setColour (col::line.withAlpha (0.6f));
        for (int k = 1; k < 16; ++k) g.fillRect (r.getWidth() * (float) k / 16.f, 0.f, 1.f, r.getHeight());
        g.fillRect (0.f, r.getCentreY(), r.getWidth(), 1.f);
        g.setColour (col::frame.withAlpha (0.5f)); g.drawRect (r, 1.f);
        const float w = r.getWidth();
        auto P = [&] (const char* id) { return lp.findParam (id)->get(); };
        const float vs = jmin (P ("viewStart"), P ("viewEnd")), ve = jmax (P ("viewStart"), P ("viewEnd"));
        const float ls = jmin (P ("start"), P ("end")), le = jmax (P ("start"), P ("end"));
        // zoom (random zone) outside shading
        g.setColour (Colours::black.withAlpha (0.45f));
        g.fillRect (r.withWidth (vs * w)); g.fillRect (r.withTrimmedLeft (ve * w));
        // loop region
        g.setColour (col::text.withAlpha (0.07f)); g.fillRect (Rectangle<float> (ls * w, 0, (le - ls) * w, r.getHeight()));
        // currently active (random) loop
        const float as = lp.activeS.load(), ae = lp.activeE.load();
        if (P ("play") > 0.5f && (std::fabs (as - ls) > 0.002f || std::fabs (ae - le) > 0.002f))
        { auto z = Rectangle<float> (as * w, 0, jmax (1.f, (ae - as) * w), r.getHeight()); g.setColour (col::cyan.withAlpha (0.18f)); g.fillRect (z); g.setColour (col::cyan); g.drawRect (z, 1.f); }
        // waveform
        g.setColour (lp.isRecording() ? col::rec.withAlpha (0.9f) : col::text.withAlpha (0.78f));
        g.fillPath (wave, AffineTransform::scale (w / jmax (1.f, (float) bins), r.getHeight() * 0.5f).translated (0, r.getHeight() * 0.5f));
        // markers
        g.setColour (col::text); g.fillRect (ls * w, 0.f, 1.f, r.getHeight()); g.fillRect (le * w - 1.f, 0.f, 1.f, r.getHeight());
        g.fillRect (ls * w, 0.f, 6.f, 6.f); g.fillRect (le * w - 6.f, r.getHeight() - 6.f, 6.f, 6.f);
        const double ph = lp.playheadNorm();
        if (ph >= 0) { g.setColour (col::play); g.fillRect ((float) ph * w, 0.f, 1.5f, r.getHeight()); }
        // label
        auto* b = lp.buffer();
        g.setColour (col::dim); g.setFont (uiFont (10.f));
        const String info = b && b->length > 1 ? String (b->name) + "  " + String (b->length / b->sourceRate, 2) + " s"
                                                : String ("drop audio / any file here  -  or REC");
        g.drawText (info.toUpperCase(), r.reduced (6, 4), Justification::topLeft);
        if (lp.isRecording()) { g.setColour (col::rec); g.drawText ("REC", r.reduced (5, 3), Justification::topRight); }
    }
    void mouseDown (const MouseEvent& e) override
    {
        anchor = (float) e.x / (float) getWidth();
        zoneDrag = e.mods.isAltDown() || e.mods.isCommandDown();
        if (e.mods.isPopupMenu() && onMenu) onMenu();
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) return;
        const float x = jlimit (0.f, 1.f, (float) e.x / (float) getWidth());
        lp.findParam (zoneDrag ? "viewStart" : "start")->set (jmin (anchor, x));
        lp.findParam (zoneDrag ? "viewEnd" : "end")->set (jmax (anchor, x));
        repaint();
    }
    void mouseDoubleClick (const MouseEvent&) override { resetFull(); }
    void resetFull()
    {
        for (auto* id : { "start", "viewStart" }) lp.findParam (id)->set (0);
        for (auto* id : { "end", "viewEnd" }) lp.findParam (id)->set (1);
    }
    std::function<void()> onMenu;
private:
    void rebuild()
    {
        auto* b = lp.buffer(); lastBuf = b; lastLen = b ? b->length : 0;
        wave.clear(); bins = 600;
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
    gx::Looper& lp; Path wave; int bins = 600; const gx::SampleBuffer* lastBuf = nullptr; int lastLen = -1;
    float anchor = 0; bool zoneDrag = false;
};

// ---------------------------------------------------------------------------
//  One looper strip (6 in the main window)
// ---------------------------------------------------------------------------
class LooperStrip : public Component, public FileDragAndDropTarget
{
public:
    LooperStrip (Ctx& c, gx::Looper& l, int idx, LooperHost& h) : ctx (c), lp (l), index (idx), host (h), wave (l)
    {
        addAndMakeVisible (wave);
        wave.onMenu = [this] { showMenu(); };
        auto addT = [&] (const char* id, const char* label, Colour cc) { auto t = std::make_unique<Toggle> (c, l, *l.findParam (id), cc, label); addAndMakeVisible (*t); toggles.push_back (std::move (t)); };
        addT ("play", "PLAY", col::play); addT ("rec", "REC", col::rec); addT ("oneshot", "1-SHOT", col::amber); addT ("ts", "STRETCH", col::amber);
        auto addK = [&] (const char* id) { auto k = std::make_unique<Knob> (c, l, *l.findParam (id), col::amber, true); addAndMakeVisible (*k); knobs.push_back (std::move (k)); };
        for (auto* id : { "volume", "speed", "pitch", "xfade" }) addK (id);
        auto addR = [&] (const char* id) { auto k = std::make_unique<Knob> (c, l, *l.findParam (id), col::cyan, true); addAndMakeVisible (*k); rnd.push_back (std::move (k)); };
        for (auto* id : { "rndProb", "rndSize", "rndSmooth", "rndStep" }) addR (id);
        rndMode = std::make_unique<Choice> (c, l, *l.findParam ("rndMode"), col::cyan, false); addAndMakeVisible (*rndMode);
        rndDiv  = std::make_unique<Choice> (c, l, *l.findParam ("rndDiv"), col::cyan, false);  addAndMakeVisible (*rndDiv);
        rndL.setText ("RANDOM LOOP", dontSendNotification); rndL.setColour (Label::textColourId, col::cyan);
        rndL.setFont (uiFont (9.5f, true)); addAndMakeVisible (rndL);
        for (auto* b : { &loadB, &writeB, &cropB, &undoB, &moreB }) { addAndMakeVisible (*b); }
        loadB.setButtonText ("LOAD"); writeB.setButtonText ("WRITE"); cropB.setButtonText ("CROP"); undoB.setButtonText ("UNDO"); moreB.setButtonText ("MORE");
        loadB.onClick  = [this] { host.chooseFile (index, false); };
        writeB.onClick = [this] { host.writeLoop (index); };
        cropB.onClick  = [this] { host.cropLoop (index); };
        undoB.onClick  = [this] { host.undoLoop (index); };
        moreB.onClick  = [this] { showMore(); };
        loadB.setTooltip ("Load audio (or drag & drop). Right-click the waveform for more.");
        writeB.setTooltip ("Export the loop to a WAV file");
        cropB.setTooltip ("Crop the buffer to the loop points (undoable)");
        moreB.setTooltip ("EQ, crusher, filters, clock, automation...");
        addAndMakeVisible (meter);
    }
    bool isInterestedInFileDrag (const StringArray&) override { return true; }
    void fileDragEnter (const StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const StringArray& files, int, int) override
    {
        dragOver = false; repaint();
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
        if (dragOver) { g.setColour (col::text); g.drawRect (b.reduced (2), 2.f); }
        // "[1]" bracket number, like the old logo
        g.setColour (col::text); g.setFont (headFont (17.f));
        g.drawSingleLineText ("[" + String (index + 1) + "]", 19, 24, Justification::horizontallyCentred);
        g.setColour (col::dim); g.setFont (uiFont (8.5f, true));
        g.drawSingleLineText ("LOOP", 19, 38, Justification::horizontallyCentred);
    }
    void resized() override
    {
        auto b = getLocalBounds().reduced (4);
        auto left = b.removeFromLeft (32); meter.setBounds (left.withTrimmedTop (44).reduced (9, 2));
        auto right = b.removeFromRight (jmin (800, (int) (b.getWidth() * 0.56f))); b.removeFromRight (6);
        wave.setBounds (b);
        const int W = right.getWidth();
        // row 1: transport + buffer operations
        auto row1 = right.removeFromTop (24);
        const int bw = W / 9;
        for (auto& t : toggles) t->setBounds (row1.removeFromLeft (bw).reduced (2, 0));
        for (auto* bt : { &loadB, &writeB, &cropB, &undoB, &moreB }) bt->setBounds (row1.removeFromLeft (bw).reduced (2, 0));
        right.removeFromTop (4);
        // row 2: sound knobs | random section
        auto row2 = right.withHeight (jmin (right.getHeight(), 40));
        const int rw = jmin (150, W / 5), kw = (W - rw) / 8;
        for (auto& k : knobs) k->setBounds (row2.removeFromLeft (kw));
        auto rm = row2.removeFromLeft (rw).reduced (4, 0);
        rndL.setBounds (rm.removeFromTop (12));
        rndMode->setBounds (rm.removeFromLeft (rm.getWidth() / 2).reduced (1, 0)); rndDiv->setBounds (rm.reduced (1, 0));
        for (auto& k : rnd) k->setBounds (row2.removeFromLeft (kw));
    }
    void refresh()
    {
        wave.refresh(); meter.set (lp.meter[0], lp.meter[1]);
        for (auto& t : toggles) t->refresh(); for (auto& k : knobs) k->refresh(); for (auto& k : rnd) k->refresh();
        rndMode->refresh(); rndDiv->refresh();
        undoB.setEnabled (host.canUndo (index));
        if (more != nullptr) more->refresh();
    }
    void setSelected (bool s) { if (s != selected) { selected = s; repaint(); } }
    gx::Looper& looper() { return lp; }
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
        m.addItem (7, "Full loop + full zoom");
        m.addItem (8, "Write loop to WAV...");
        m.showMenuAsync (PopupMenu::Options(), [this] (int r)
        {
            switch (r)
            {
                case 1: host.chooseFile (index, false); break;
                case 2: host.chooseFile (index, true); break;
                case 3: host.newEmpty (index, 4); break; case 4: host.newEmpty (index, 10); break; case 5: host.newEmpty (index, 30); break;
                case 6: lp.eraseRequest = true; break;
                case 7: wave.resetFull(); break;
                case 8: host.writeLoop (index); break;
                default: break;
            }
        });
    }
    void showMore()
    {
        auto panel = std::make_unique<ModulePanel> (ctx, lp, 8, false);
        panel->setSize (560, panel->preferredHeight (560));
        more = panel.get();
        CallOutBox::launchAsynchronously (std::move (panel), moreB.getScreenBounds(), nullptr);
    }
    Ctx& ctx; gx::Looper& lp; int index; LooperHost& host; Waveform wave; Meter meter;
    std::vector<std::unique_ptr<Toggle>> toggles; std::vector<std::unique_ptr<Knob>> knobs, rnd;
    std::unique_ptr<Choice> rndMode, rndDiv; Label rndL;
    TextButton loadB, writeB, cropB, undoB, moreB;
    Component::SafePointer<ModulePanel> more; bool dragOver = false, selected = false;
};

// ---------------------------------------------------------------------------
//  The routing matrix. ONE grid for everything (sources = rows, destinations =
//  columns). Click toggles, vertical drag sets the level, right-click clears.
// ---------------------------------------------------------------------------
class MatrixGrid : public Component, public SettableTooltipClient
{
public:
    // Like the old LAB-MATRIX: OUTS across the top (columns), INS down the left (rows)
    static constexpr int kCell = 16, kRowLabel = 168, kColLabel = 150;
    MatrixGrid (Ctx& c) : ctx (c) { setSize (kRowLabel + c.engine.numSources() * kCell + 24, kColLabel + c.engine.numDests() * kCell + 24); }
    void paint (Graphics& g) override
    {
        auto& e = ctx.engine; const int S = e.numSources(), D = e.numDests();
        g.fillAll (col::bg);
        g.setFont (headFont (13.f)); g.setColour (col::dim);
        g.drawText ("OUTS", kRowLabel - 52, kColLabel - 64, 44, 16, Justification::right);
        g.drawText ("INS", 8, kColLabel - 18, 60, 16, Justification::left);
        g.setFont (uiFont (10.f));
        g.drawFittedText ("click = on/off\ndrag = level\nright-click = clear", 8, 8, kRowLabel - 16, 44, Justification::topLeft, 3);
        const float gx0 = (float) kRowLabel, gy0 = (float) kColLabel, gw = (float) (S * kCell), gh = (float) (D * kCell);
        // grid field
        g.setColour (Colour (0xff1c1c1c)); g.fillRect (gx0, gy0, gw, gh);
        g.setColour (col::line);
        for (int s = 0; s <= S; ++s) g.fillRect (gx0 + (float) (s * kCell), gy0, 1.f, gh);
        for (int d = 0; d <= D; ++d) g.fillRect (gx0, gy0 + (float) (d * kCell), gw, 1.f);
        g.setColour (col::frame.withAlpha (0.7f)); g.drawRect (gx0, gy0, gw + 1.f, gh + 1.f, 1.f);
        // column labels (outputs), boxed + rotated
        for (int s = 0; s < S; ++s)
        {
            const int x = kRowLabel + s * kCell; const int sm = e.sourceModule (s);
            const Colour cc = s == hoverS ? Colours::white : (sm < 0 ? col::text : col::forCategory (e.modules[(size_t) sm]->category));
            Graphics::ScopedSaveState st (g);
            g.addTransform (AffineTransform::rotation (-MathConstants<float>::halfPi, (float) x, (float) kColLabel));
            boxedLabel (g, Rectangle<float> ((float) x + 2, (float) kColLabel, (float) kColLabel - 6, (float) kCell), e.sourceName (s), cc, 10.f, Justification::centredLeft, s == hoverS);
        }
        for (int d = 0; d < D; ++d)
        {
            const int y = kColLabel + d * kCell; const int dm = e.destModule (d);
            const Colour cc = d == hoverD ? Colours::white : (dm < 0 ? col::text : col::forCategory (e.modules[(size_t) dm]->category));
            boxedLabel (g, Rectangle<float> (8.f, (float) y + 1, (float) kRowLabel - 12, (float) kCell - 2), e.destName (d), cc, 10.f, Justification::centredLeft, d == hoverD);
            for (int s = 0; s < S; ++s)
            {
                const int x = kRowLabel + s * kCell;
                auto r = Rectangle<float> ((float) x + 4, (float) y + 4, (float) kCell - 7, (float) kCell - 7);
                const bool self = e.sourceModule (s) >= 0 && e.sourceModule (s) == dm;
                if (self) continue;
                const float tgt = e.getConnection (s, d), cur = e.connectionLevel (s, d);
                if (s == hoverS || d == hoverD) { g.setColour (Colour (0xff2c2c2c)); g.fillRect (r.expanded (3.f)); }
                g.setColour (Colours::black); g.fillRect (r);
                if (tgt > 0 || cur > 0)
                {
                    const float lvl = jmax (cur, tgt * 0.35f);
                    g.setColour (Colours::white.withAlpha (0.35f + 0.65f * jmax (tgt, cur)));
                    g.fillRect (r.withSizeKeepingCentre (r.getWidth() * (0.45f + 0.55f * lvl), r.getHeight() * (0.45f + 0.55f * lvl)));
                }
            }
        }
    }
    void mouseMove (const MouseEvent& e) override { setHover (e.getPosition()); }
    void mouseExit (const MouseEvent&) override { hoverS = hoverD = -1; repaint(); }
    void mouseDown (const MouseEvent& ev) override
    {
        setHover (ev.getPosition());
        if (hoverS < 0 || hoverD < 0) return;
        if (ev.mods.isPopupMenu()) { cellMenu(); return; }
        dragStartLevel = ctx.engine.getConnection (hoverS, hoverD); dragS = hoverS; dragD = hoverD; dragged = false;
    }
    void mouseDrag (const MouseEvent& ev) override
    {
        if (dragS < 0) return;
        const float lvl = jlimit (0.f, 1.f, (dragStartLevel > 0 ? dragStartLevel : 1.f) - (float) ev.getDistanceFromDragStartY() / 120.f);
        if (std::abs (ev.getDistanceFromDragStartY()) > 2) dragged = true;
        if (dragged) { ctx.engine.setConnection (dragS, dragD, lvl); updateTip (dragS, dragD); repaint(); }
    }
    void mouseUp (const MouseEvent&) override
    {
        if (dragS >= 0 && ! dragged) ctx.engine.setConnection (dragS, dragD, ctx.engine.getConnection (dragS, dragD) > 0 ? 0.f : 1.f);
        dragS = dragD = -1; repaint();
    }
private:
    void cellMenu()
    {
        const int s = hoverS, d = hoverD; auto& e = ctx.engine;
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
            repaint();
        });
    }
    void setHover (Point<int> p)
    {
        const int s = (p.x - kRowLabel) / kCell, d = (p.y - kColLabel) / kCell;
        const int ns = (p.x >= kRowLabel && s < ctx.engine.numSources()) ? s : -1, nd = (p.y >= kColLabel && d < ctx.engine.numDests()) ? d : -1;
        if (ns != hoverS || nd != hoverD) { hoverS = ns; hoverD = nd; if (ns >= 0 && nd >= 0) updateTip (ns, nd); repaint(); }
    }
    void updateTip (int s, int d)
    {
        auto& e = ctx.engine; const float g = e.getConnection (s, d);
        setTooltip (String (e.sourceName (s)) + "  ->  " + String (e.destName (d)) + (g > 0 ? "   " + String (roundToInt (g * 100)) + " %" : "   (off)"));
    }
    Ctx& ctx; int hoverS = -1, hoverD = -1, dragS = -1, dragD = -1; float dragStartLevel = 0; bool dragged = false;
};

class MatrixView : public Component
{
public:
    MatrixView (Ctx& c) : ctx (c), grid (c)
    {
        view.setViewedComponent (&grid, false); view.setScrollBarsShown (true, true); addAndMakeVisible (view);
        clear.setButtonText ("CLEAR"); clear.onClick = [this] { ctx.engine.clearMatrix(); grid.repaint(); }; addAndMakeVisible (clear);
        ramp.setSliderStyle (Slider::LinearHorizontal); ramp.setRange (0, 120000, 1); ramp.setSkewFactorFromMidPoint (1000);
        ramp.setTextBoxStyle (Slider::TextBoxRight, false, 80, 20); ramp.setTextValueSuffix (" ms");
        ramp.setValue (c.engine.rampMs.load(), dontSendNotification);
        ramp.onValueChange = [this] { ctx.engine.rampMs = (float) ramp.getValue(); };
        ramp.setTooltip ("Fade time of every connection change (up to 2 minutes)");
        rampL.setText ("RAMP", dontSendNotification); addAndMakeVisible (ramp); addAndMakeVisible (rampL);
    }
    void paint (Graphics& g) override
    {
        g.fillAll (col::bg);
        g.setColour (col::text); g.setFont (headFont (18.f));
        g.drawSingleLineText (String (CRL_PRODUCT_NAME) + "-MATRIX", getWidth() - 12, 23, Justification::right);
    }
    void resized() override
    {
        auto b = getLocalBounds(); auto top = b.removeFromTop (30).reduced (4);
        clear.setBounds (top.removeFromLeft (90)); top.removeFromLeft (16);
        rampL.setBounds (top.removeFromLeft (40)); ramp.setBounds (top.removeFromLeft (320));
        view.setBounds (b);
    }
    void refresh() { grid.repaint(); ramp.setValue (ctx.engine.rampMs.load(), dontSendNotification); }
private:
    Ctx& ctx; MatrixGrid grid; Viewport view; TextButton clear; Slider ramp; Label rampL;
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
            boxedLabel (g, r.removeFromTop (18).reduced (3, 2).toFloat(), t, c, 10.f, Justification::centred);
        };
        for (int k = 0; k < gx::Mixer::kCh; ++k) strip (stripBounds (k), "CH " + String (k + 1), col::text);
        for (int b = 0; b < gx::Mixer::kBus; ++b) strip (busBounds (b), "BUS " + String (b + 1), col::cyan);
        strip (masterBounds(), "MASTER", col::text);
    }
    void resized() override
    {
        for (int k = 0; k < gx::Mixer::kCh; ++k)
        {
            auto r = stripBounds (k).reduced (4); r.removeFromTop (16);
            auto& st = strips[k];
            st.src.setBounds (r.removeFromTop (22)); r.removeFromTop (2);
            st.dest->setBounds (r.removeFromTop (36));
            st.pan->setBounds (r.removeFromTop (54)); st.send->setBounds (r.removeFromTop (54));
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
        const int W = getWidth() - 14, colW = jmax (300, W / jmax (1, W / 360));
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
