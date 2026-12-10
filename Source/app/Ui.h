// =============================================================================
//  Ui.h  —  look & feel, app context (engine + MIDI map), parameter controls,
//  and the generic module panel used for every module.
// =============================================================================
#pragma once
#include <JuceHeader.h>
#include "core/Engine.h"
#include "core/Randomize.h"

namespace ui
{
using namespace juce;

// ----------------------------------------------------------------- palette
// After gleetchLAB 1/2 (2005-07): black ground, white type in outlined boxes,
// thin grey grid, square pins. Colour only where it carries meaning
// (rec = red, play = green); categories get faint pastel tints.
namespace col
{
    // live palette (switched by applyTheme)
    inline Colour bg, panel, panel2, line, frame, text, dim, amber, cyan, magenta, green, violet, rec, play;
    inline int theme = 0;   // 0 = LAB (gleetchLAB 1/2 style), 1 = GRAPHITE (coloured)
    inline const char* themeName (int t) { return t == 0 ? "LAB" : "GRAPHITE"; }

    struct Palette { uint32 v[14]; };
    inline const Palette& palette (int t)
    {
        static const Palette lab { { 0xff000000, 0xff050505, 0xff121212, 0xff3c3c3c, 0xff8a8a8a, 0xfff0f0f0, 0xff8c8c8c,
                                     0xfff4f4f4, 0xffa9cdd4, 0xffd3bddb, 0xffc3dbb3, 0xffbcc0ec, 0xffff3b30, 0xff7fe09a } };
        static const Palette graphite { { 0xff0f1012, 0xff17191d, 0xff1e2126, 0xff2b2f36, 0xff464c57, 0xffdcd7ca, 0xff7d8088,
                                          0xfff2a33a, 0xff3fd1c7, 0xffd45be0, 0xff8bd450, 0xff9aa0ff, 0xffff4a3d, 0xff57e07a } };
        return t == 0 ? lab : graphite;
    }
    inline void applyTheme (int t)
    {
        theme = t; const auto& p = palette (t);
        Colour* c[14] = { &bg, &panel, &panel2, &line, &frame, &text, &dim, &amber, &cyan, &magenta, &green, &violet, &rec, &play };
        for (int i = 0; i < 14; ++i) *c[i] = Colour (p.v[i]);
    }
    // map a colour of theme `from` to the same role in theme `to` (used to re-tint live widgets)
    inline Colour translate (Colour c, int from, int to)
    {
        const auto& a = palette (from); const auto& b = palette (to);
        for (int i = 0; i < 14; ++i) if (c.getARGB() == a.v[i]) return Colour (b.v[i]);
        return c;
    }
    inline Colour forCategory (gx::Category c)
    {
        switch (c) { case gx::Category::Source: return amber; case gx::Category::Processor: return cyan; case gx::Category::Spectral: return magenta;
                     case gx::Category::Mixing: return green; case gx::Category::Utility: return violet; }
        return amber;
    }
}

// All UI text goes through here. kFontScale makes everything ~20 % larger than v0.1.
static constexpr float kFontScale = 1.2f;
inline Font uiFont (float h, bool bold = false)
{
    h *= kFontScale;
   #if JUCE_MAC
    if (col::theme == 1) return FontOptions ("Menlo", h * 0.92f, bold ? Font::bold : Font::plain);
    return FontOptions ("Avenir Next Condensed", bold ? "Demi Bold" : "Medium", h);
   #else
    if (col::theme == 1) return FontOptions (Font::getDefaultMonospacedFontName(), h * 0.92f, bold ? Font::bold : Font::plain);
    return FontOptions (h * 0.95f, bold ? Font::bold : Font::plain);
   #endif
}
// Wide-spaced caps for headings ("LAB-MATRIX" style)
inline Font headFont (float h)
{
    if (col::theme == 1) return FontOptions (Font::getDefaultMonospacedFontName(), h * 0.9f, Font::bold);
   #if JUCE_MAC
    return Font (FontOptions ("DIN Condensed", h, Font::bold)).withExtraKerningFactor (0.18f);
   #else
    return Font (FontOptions (h, Font::bold)).withExtraKerningFactor (0.18f);
   #endif
}
// White-outlined label box, as in the old matrix
inline void boxedLabel (Graphics& g, Rectangle<float> r, const String& t, Colour c, float fontH = 11.f, Justification j = Justification::centredLeft, bool inverted = false)
{
    if (inverted) { g.setColour (c); g.fillRect (r); }
    g.setColour (c.withAlpha (inverted ? 1.f : 0.75f)); g.drawRect (r, 1.f);
    g.setColour (inverted ? Colours::black : c); g.setFont (uiFont (fontH, true));
    g.drawText (t, r.reduced (4, 0), j, true);
}

class Lnf : public LookAndFeel_V4
{
public:
    Lnf() { col::applyTheme (col::theme); applyColours(); }
    void applyColours()
    {
        setColour (ResizableWindow::backgroundColourId, col::bg);
        setColour (Label::textColourId, col::text);
        setColour (TextButton::buttonColourId, col::bg);
        setColour (TextButton::buttonOnColourId, col::amber);
        setColour (TextButton::textColourOffId, col::text);
        setColour (TextButton::textColourOnId, Colours::black);
        setColour (ComboBox::backgroundColourId, col::bg);
        setColour (ComboBox::outlineColourId, col::frame.withAlpha (0.6f));
        setColour (ComboBox::textColourId, col::text);
        setColour (ComboBox::arrowColourId, col::dim);
        setColour (PopupMenu::backgroundColourId, col::bg);
        setColour (PopupMenu::textColourId, col::text);
        setColour (PopupMenu::highlightedBackgroundColourId, col::text);
        setColour (PopupMenu::highlightedTextColourId, Colours::black);
        setColour (Slider::textBoxTextColourId, col::text);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (Slider::trackColourId, col::panel2);
        setColour (TooltipWindow::backgroundColourId, col::bg);
        setColour (TooltipWindow::textColourId, col::text);
        setColour (TooltipWindow::outlineColourId, col::frame);
        setColour (ScrollBar::thumbColourId, col::line.brighter (0.4f));
        setColour (AlertWindow::backgroundColourId, col::bg);
        setColour (AlertWindow::textColourId, col::text);
        setColour (AlertWindow::outlineColourId, col::frame);
    }
    Font mono (float h) const { return uiFont (h); }
    Font getTextButtonFont (TextButton&, int h) override { return uiFont (jmin (11.5f, (float) h * 0.52f), true); }
    Font getComboBoxFont (ComboBox&) override { return uiFont (11.f); }
    Font getPopupMenuFont() override { return uiFont (12.5f); }
    Font getLabelFont (Label&) override { return uiFont (11.f); }
    Font getAlertWindowMessageFont() override { return uiFont (13.f); }

    void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s) override
    {
        const auto accent = s.findColour (Slider::rotarySliderFillColourId);
        auto b = Rectangle<int> (x, y, w, h).toFloat().reduced (3.f);
        const float r = jmin (b.getWidth(), b.getHeight()) * 0.5f;
        const auto c = b.getCentre();
        const float ang = a0 + pos * (a1 - a0);
        Path track; track.addCentredArc (c.x, c.y, r - 1.5f, r - 1.5f, 0, a0, a1, true);
        g.setColour (col::line); g.strokePath (track, PathStrokeType (2.f, PathStrokeType::curved, PathStrokeType::butt));
        const bool bip = s.getMinimum() < 0 && s.getMaximum() > 0;
        const float from = bip ? a0 + (float) ((0 - s.getMinimum()) / (s.getMaximum() - s.getMinimum())) * (a1 - a0) : a0;
        Path val; val.addCentredArc (c.x, c.y, r - 1.5f, r - 1.5f, 0, jmin (from, ang), jmax (from, ang), true);
        g.setColour (accent); g.strokePath (val, PathStrokeType (2.f, PathStrokeType::curved, PathStrokeType::butt));
        const float ir = r * 0.6f;
        g.setColour (col::bg); g.fillEllipse (c.x - ir, c.y - ir, ir * 2, ir * 2);
        g.setColour (col::frame.withAlpha (0.7f)); g.drawEllipse (c.x - ir, c.y - ir, ir * 2, ir * 2, 1.f);
        Path tick; tick.addRectangle (-1.f, -ir, 2.f, ir * 0.75f);
        g.setColour (col::text); g.fillPath (tick, AffineTransform::rotation (ang).translated (c));
        if (s.getProperties().contains ("modulated")) { g.setColour (col::violet); g.fillRect (c.x + r * 0.6f, c.y - r, 4.f, 4.f); }
        if (s.getProperties().contains ("midi")) { g.setColour (col::play); g.fillRect (c.x - r, c.y - r, 4.f, 4.f); }
    }
    void drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float minP, float maxP, Slider::SliderStyle st, Slider& s) override
    {
        if (st == Slider::LinearBar)
        {
            g.setColour (col::bg); g.fillRect (x, y, w, h);
            g.setColour (col::text.withAlpha (0.18f)); g.fillRect ((float) x, (float) y, pos - (float) x, (float) h);
            g.setColour (col::frame.withAlpha (0.6f)); g.drawRect (x, y, w, h, 1);
            return;
        }
        if (st == Slider::LinearVertical)
        {
            const float cx = (float) x + (float) w * 0.5f;
            g.setColour (col::line); g.fillRect (cx - 1.5f, (float) y, 3.f, (float) h);
            g.setColour (s.findColour (Slider::trackColourId)); g.fillRect (cx - 1.5f, pos, 3.f, (float) (y + h) - pos);
            for (int k = 0; k <= 10; ++k) { g.setColour (col::line); g.fillRect (cx + 6.f, (float) y + (float) h * (float) k / 10.f, 4.f, 1.f); }
            g.setColour (col::bg); g.fillRect (cx - 11.f, pos - 5.f, 22.f, 10.f);
            g.setColour (col::text); g.drawRect (cx - 11.f, pos - 5.f, 22.f, 10.f, 1.f); g.fillRect (cx - 8.f, pos - 0.5f, 16.f, 1.f);
            return;
        }
        if (st == Slider::LinearHorizontal)
        {
            const float cy = (float) y + (float) h * 0.5f;
            g.setColour (col::line); g.fillRect ((float) x, cy - 1.f, (float) w, 2.f);
            g.setColour (col::text.withAlpha (0.7f)); g.fillRect ((float) x, cy - 1.f, pos - (float) x, 2.f);
            g.setColour (col::bg); g.fillRect (pos - 5.f, cy - 7.f, 10.f, 14.f);
            g.setColour (col::text); g.drawRect (pos - 5.f, cy - 7.f, 10.f, 14.f, 1.f);
            return;
        }
        LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, minP, maxP, st, s);
    }
    void drawButtonBackground (Graphics& g, Button& b, const Colour& bgc, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = b.getToggleState();
        g.setColour (on ? b.findColour (TextButton::buttonOnColourId) : bgc.brighter (over ? 0.12f : 0.f).brighter (down ? 0.2f : 0.f));
        g.fillRect (r);
        g.setColour (on ? Colours::transparentBlack : col::frame.withAlpha (over ? 0.95f : 0.6f)); g.drawRect (r, 1.f);
    }
    void drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box) override
    {
        g.setColour (col::bg); g.fillRect (0, 0, w, h);
        g.setColour (box.findColour (ComboBox::outlineColourId)); g.drawRect (0, 0, w, h, 1);
        Path arrow; const float ax = (float) w - 10.f, ay = (float) h * 0.5f;
        arrow.addTriangle (ax - 4, ay - 2, ax + 4, ay - 2, ax, ay + 3);
        g.setColour (col::dim); g.fillPath (arrow);
    }
    void drawPopupMenuBackground (Graphics& g, int w, int h) override
    { g.fillAll (col::bg); g.setColour (col::frame); g.drawRect (0, 0, w, h, 1); }
    void drawTabButton (TabBarButton& b, Graphics& g, bool over, bool) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (2.f, 3.f);
        const bool front = b.isFrontTab();
        boxedLabel (g, r, b.getButtonText(), front ? col::text : (over ? col::text : col::dim), 12.f, Justification::centred, front);
    }
    int getTabButtonBestWidth (TabBarButton& b, int) override { return b.getButtonText().length() * 9 + 30; }
    void drawTabbedButtonBarBackground (TabbedButtonBar&, Graphics&) override {}
    void drawTabAreaBehindFrontButton (TabbedButtonBar& bar, Graphics& g, int w, int h) override
    { g.setColour (col::frame.withAlpha (0.5f)); g.fillRect (0, h - 1, w, 1); (void) bar; }
    void drawTooltip (Graphics& g, const String& text, int w, int h) override
    {
        g.fillAll (col::bg); g.setColour (col::frame); g.drawRect (0, 0, w, h, 1);
        g.setColour (col::text); g.setFont (uiFont (12.f)); g.drawText (text, 6, 0, w - 12, h, Justification::centredLeft);
    }
    void drawStretchableLayoutResizerBar (Graphics& g, int w, int h, bool, bool over, bool drag) override
    {
        g.setColour (col::frame.withAlpha (over || drag ? 0.9f : 0.35f));
        g.fillRect (w / 2 - 20, h / 2, 40, 1);
    }
};

// ---------------------------------------------------------------------------
//  MIDI mapping (CC -> any parameter), learn mode, note -> resonator
// ---------------------------------------------------------------------------
struct MidiMap
{
    struct Entry { int channel, cc; gx::Param* param; String moduleType, paramId; };
    std::vector<Entry> entries; SpinLock lock;
    std::atomic<gx::Param*> learnTarget { nullptr }; String learnModule, learnParam;
    std::function<void (int note, int vel)> onNote;

    void handle (const MidiMessage& m)
    {
        if (m.isController())
        {
            const int ch = m.getChannel(), cc = m.getControllerNumber(); const float v = (float) m.getControllerValue() / 127.f;
            if (auto* t = learnTarget.exchange (nullptr))
            {
                const SpinLock::ScopedLockType sl (lock);
                entries.erase (std::remove_if (entries.begin(), entries.end(), [&] (auto& e) { return e.param == t || (e.channel == ch && e.cc == cc); }), entries.end());
                entries.push_back ({ ch, cc, t, learnModule, learnParam });
                t->setNorm (v); return;
            }
            const SpinLock::ScopedLockType sl (lock);
            for (auto& e : entries) if (e.channel == ch && e.cc == cc)
            {
                if (e.param->kind == gx::Param::Kind::Trigger || e.param->kind == gx::Param::Kind::Toggle) { if (v > 0.5f) e.param->set (e.param->kind == gx::Param::Kind::Toggle ? (e.param->get() > 0.5f ? 0.f : 1.f) : 1.f); }
                else e.param->setNorm (v);
            }
        }
        else if (m.isNoteOn() && onNote) onNote (m.getNoteNumber(), m.getVelocity());
    }
    bool isMapped (const gx::Param* p) { const SpinLock::ScopedLockType sl (lock); for (auto& e : entries) if (e.param == p) return true; return false; }
    void unmap (const gx::Param* p) { const SpinLock::ScopedLockType sl (lock); entries.erase (std::remove_if (entries.begin(), entries.end(), [&] (auto& e) { return e.param == p; }), entries.end()); }
};

// Shared context handed to every UI element
struct Ctx
{
    gx::Engine& engine; MidiMap& midi;
    std::function<void()> onModulationChanged;
    int moduleIndexOf (const gx::Module* m) const { return engine.indexOf (m); }
    int paramIndexOf (const gx::Module* m, const gx::Param* p) const
    { for (size_t i = 0; i < m->params.size(); ++i) if (m->params[i].get() == p) return (int) i; return -1; }
    int modSlotFor (const gx::Module* m, const gx::Param* p, int source = -1) const
    {
        const int mi = moduleIndexOf (m), pi = paramIndexOf (m, p);
        for (int s = 0; s < gx::Engine::kModSlots; ++s)
        {
            auto& sl = engine.modSlots[s];
            if (sl.module.load() == mi && sl.param.load() == pi && (source < 0 || sl.source.load() == source)) return s;
        }
        return -1;
    }
    void addModulation (const gx::Module* m, const gx::Param* p, int source, float depth)
    {
        int slot = modSlotFor (m, p, source);
        if (slot < 0) for (int s = 0; s < gx::Engine::kModSlots; ++s) if (engine.modSlots[s].source.load() < 0) { slot = s; break; }
        if (slot < 0) return;
        auto& sl = engine.modSlots[slot];
        sl.depth = depth; sl.param = paramIndexOf (m, p); sl.module = moduleIndexOf (m); sl.source = source;
        if (onModulationChanged) onModulationChanged();
    }
    void removeModulation (const gx::Module* m, const gx::Param* p)
    {
        for (int s; (s = modSlotFor (m, p)) >= 0;) { engine.modSlots[s].source = -1; engine.modSlots[s].module = -1; engine.modSlots[s].param = -1; }
        if (onModulationChanged) onModulationChanged();
    }
};

inline String formatValue (const gx::Param& p, float v)
{
    if (p.kind == gx::Param::Kind::Choice) { const int i = (int) std::lround (v); return i >= 0 && i < (int) p.choices.size() ? String (p.choices[(size_t) i]) : String (i); }
    String s = std::fabs (v) >= 100 ? String (v, 0) : std::fabs (v) >= 10 ? String (v, 1) : String (v, 2);
    return p.unit.empty() ? s : s + " " + String (p.unit);
}

// Shared right-click menu for any parameter control
static constexpr float kDepths[6] = { 0.1f, 0.25f, 0.5f, 1.f, -0.25f, -0.5f };
inline void showParamMenu (Ctx& ctx, gx::Module& m, gx::Param& p, Component* target, std::function<void()> refresh)
{
    PopupMenu menu, mod;
    menu.addSectionHeader (String (m.name) + " / " + String (p.name));
    menu.addItem (1, "MIDI Learn (move a controller)");
    menu.addItem (2, "Clear MIDI", ctx.midi.isMapped (&p));
    menu.addItem (3, "Reset to default");
    const char* srcNames[] = { "Mod A", "Mod B", "Mod C", "Mod D" };
    for (int s = 0; s < gx::Engine::kModSources; ++s)
    {
        PopupMenu depth;
        for (int k = 0; k < 6; ++k) depth.addItem (100 + s * 20 + k, String (kDepths[k] * 100.f, 0) + " %");
        mod.addSubMenu (srcNames[s], depth);
    }
    menu.addSubMenu ("Modulate by", mod, p.kind == gx::Param::Kind::Continuous || p.kind == gx::Param::Kind::Choice);
    menu.addItem (4, "Remove modulation", ctx.modSlotFor (&m, &p) >= 0);
    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (target), [&ctx, &m, &p, refresh] (int r)
    {
        if (r == 1) { ctx.midi.learnModule = m.type; ctx.midi.learnParam = p.id; ctx.midi.learnTarget = &p; }
        else if (r == 2) ctx.midi.unmap (&p);
        else if (r == 3) p.set (p.defV);
        else if (r == 4) ctx.removeModulation (&m, &p);
        else if (r >= 100)
        {
            const int s = (r - 100) / 20, k = (r - 100) % 20;
            ctx.addModulation (&m, &p, s, kDepths[jlimit (0, 5, k)]);
        }
        if (refresh) refresh();
    });
}

// ---------------------------------------------------------------------------
//  Controls bound to a gx::Param
// ---------------------------------------------------------------------------
class ParamControl : public Component
{
public:
    ParamControl (Ctx& c, gx::Module& m, gx::Param& p, Colour accent) : ctx (c), module (m), param (p), colour (accent) {}
    virtual void refresh() = 0;
    gx::Param& getParam() { return param; }
protected:
    void menu() { showParamMenu (ctx, module, param, this, [this] { refresh(); }); }
    Ctx& ctx; gx::Module& module; gx::Param& param; Colour colour;
};

class Knob : public ParamControl
{
public:
    Knob (Ctx& c, gx::Module& m, gx::Param& p, Colour accent, bool compact = false) : ParamControl (c, m, p, accent), small (compact)
    {
        s.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        s.setRange (0, 1); s.setDoubleClickReturnValue (true, p.toNorm (p.defV));
        s.setColour (Slider::rotarySliderFillColourId, accent);
        s.setMouseDragSensitivity (180);
        s.onValueChange = [this] { param.setNorm ((float) s.getValue()); updateText(); };
        s.setPopupMenuEnabled (false);
        s.setTooltip (String (p.name) + (p.desc.empty() ? String() : ":  " + String (p.desc)) + "   (right-click: MIDI learn / modulate)");
        s.addMouseListener (this, false);
        addAndMakeVisible (s);
        name.setText (p.name, dontSendNotification); name.setJustificationType (Justification::centred);
        name.setColour (Label::textColourId, col::dim); name.setInterceptsMouseClicks (false, false);
        value.setJustificationType (Justification::centred); value.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (name); addAndMakeVisible (value);
        refresh();
    }
    void mouseDown (const MouseEvent& e) override { if (e.mods.isPopupMenu()) menu(); }
    void resized() override
    {
        auto b = getLocalBounds();
        name.setFont (uiFont (small ? 10.f : 10.5f));
        value.setFont (uiFont (small ? 10.5f : 10.5f, true));
        if (small) // inline: dial left, name + value stacked on the right
        {
            const int d = jmin (b.getHeight(), 34);
            s.setBounds (b.removeFromLeft (d).withSizeKeepingCentre (d, d));
            b.removeFromLeft (3);
            auto t = b.withSizeKeepingCentre (b.getWidth(), 32);
            name.setJustificationType (Justification::centredLeft); value.setJustificationType (Justification::centredLeft);
            name.setBounds (t.removeFromTop (16)); value.setBounds (t);
            return;
        }
        name.setBounds (b.removeFromTop (16)); value.setBounds (b.removeFromBottom (16)); s.setBounds (b);
    }
    void refresh() override
    {
        if (! s.isMouseButtonDown()) s.setValue (param.getNorm(), dontSendNotification);
        const bool mod = ctx.modSlotFor (&module, &param) >= 0, midi = ctx.midi.isMapped (&param);
        if (mod != s.getProperties().contains ("modulated") || midi != s.getProperties().contains ("midi"))
        {
            if (mod) s.getProperties().set ("modulated", true); else s.getProperties().remove ("modulated");
            if (midi) s.getProperties().set ("midi", true); else s.getProperties().remove ("midi");
            s.repaint();
        }
        updateText();
    }
private:
    void updateText()
    {
        const bool learning = ctx.midi.learnTarget.load() == &param;
        value.setText (learning ? "LEARN" : formatValue (param, param.get()), dontSendNotification);
        value.setColour (Label::textColourId, learning ? col::green : col::text);
    }
    Slider s; Label name, value; bool small;
};

class Choice : public ParamControl
{
public:
    Choice (Ctx& c, gx::Module& m, gx::Param& p, Colour accent, bool withLabel = true) : ParamControl (c, m, p, accent), labelled (withLabel)
    {
        box.setTooltip (String (p.name) + (p.desc.empty() ? String() : ":  " + String (p.desc)));
        for (size_t i = 0; i < p.choices.size(); ++i) box.addItem (p.choices[i], (int) i + 1);
        box.onChange = [this] { param.set ((float) box.getSelectedItemIndex()); };
        box.addMouseListener (this, false);
        name.setText (p.name, dontSendNotification); name.setColour (Label::textColourId, col::dim);
        name.setFont (uiFont (10.f));
        addAndMakeVisible (box); addAndMakeVisible (name); refresh();
    }
    void mouseDown (const MouseEvent& e) override { if (e.mods.isPopupMenu()) menu(); }
    void resized() override
    {
        auto b = getLocalBounds();
        name.setVisible (labelled);
        if (labelled) name.setBounds (b.removeFromTop (16));
        box.setBounds (b.removeFromTop (24));
    }
    void refresh() override { const int i = (int) std::lround (param.get()); if (box.getSelectedItemIndex() != i) box.setSelectedItemIndex (i, dontSendNotification); }
private:
    ComboBox box; Label name; bool labelled;
};

class Toggle : public ParamControl
{
public:
    Toggle (Ctx& c, gx::Module& m, gx::Param& p, Colour accent, String label = {}) : ParamControl (c, m, p, accent)
    {
        btn.setButtonText (label.isEmpty() ? String (p.name) : label);
        btn.setColour (TextButton::buttonOnColourId, accent);
        btn.setClickingTogglesState (p.kind == gx::Param::Kind::Toggle);
        btn.onClick = [this] {
            if (param.kind == gx::Param::Kind::Trigger) param.set (1.f);
            else param.set (btn.getToggleState() ? 1.f : 0.f); };
        btn.setTooltip (p.desc.empty() ? String (p.name) : String (p.desc));
        btn.addMouseListener (this, false);
        addAndMakeVisible (btn); refresh();
    }
    void mouseDown (const MouseEvent& e) override { if (e.mods.isPopupMenu()) menu(); }
    void resized() override { btn.setBounds (getLocalBounds().withSizeKeepingCentre (getWidth(), jmin (getHeight(), 24))); }
    void refresh() override { if (param.kind == gx::Param::Kind::Toggle) btn.setToggleState (param.get() > 0.5f, dontSendNotification); }
    TextButton btn;
};

inline std::unique_ptr<ParamControl> makeControl (Ctx& c, gx::Module& m, gx::Param& p, Colour accent, bool compact = false)
{
    switch (p.kind)
    {
        case gx::Param::Kind::Choice:  return std::make_unique<Choice> (c, m, p, accent);
        case gx::Param::Kind::Toggle:
        case gx::Param::Kind::Trigger: return std::make_unique<Toggle> (c, m, p, accent);
        default:                       return std::make_unique<Knob> (c, m, p, accent, compact);
    }
}

// Small peak meter
class Meter : public Component
{
public:
    void set (float l, float r) { if (std::fabs (l - vl) > 0.004f || std::fabs (r - vr) > 0.004f) { vl = l; vr = r; repaint(); } }
    void paint (Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour (col::bg); g.fillRect (b); g.setColour (col::line); g.drawRect (b, 1.f);
        auto draw = [&] (Rectangle<float> r, float v) {
            const float db = Decibels::gainToDecibels (v, -60.f), n = jlimit (0.f, 1.f, (db + 60.f) / 60.f);
            auto fill = getHeight() > getWidth() ? r.removeFromBottom (r.getHeight() * n) : r.removeFromLeft (r.getWidth() * n);
            g.setColour (v > 0.98f ? col::rec : col::text.withAlpha (0.85f)); g.fillRect (fill); };
        if (getHeight() > getWidth()) { draw (b.removeFromLeft (b.getWidth() / 2).reduced (0.5f), vl); draw (b.reduced (0.5f), vr); }
        else { draw (b.removeFromTop (b.getHeight() / 2).reduced (0.5f), vl); draw (b.reduced (0.5f), vr); }
    }
private:
    float vl = 0, vr = 0;
};

// ---------------------------------------------------------------------------
//  Live band displays for the spectral modules (makes them readable at a glance)
// ---------------------------------------------------------------------------
class BandDisplay : public Component
{
public:
    explicit BandDisplay (gx::Module& m) : mod (m) {}
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Colours::black); g.fillRect (r);
        g.setColour (col::line); for (int k = 1; k < 4; ++k) g.fillRect (r.getX(), r.getY() + r.getHeight() * (float) k / 4.f, r.getWidth(), 1.f);
        g.setColour (col::frame.withAlpha (0.5f)); g.drawRect (r, 1.f);
        const Colour c = col::forCategory (mod.category);
        g.setFont (uiFont (9.f)); g.setColour (col::dim);
        if (auto* sb = dynamic_cast<gx::SpectralBeauty*> (&mod))
        {
            Path p; const int n = gx::SpectralBeauty::kBands;
            for (int b = 0; b < n; ++b)
            {
                const float x = r.getX() + r.getWidth() * (float) b / (float) (n - 1), y = r.getBottom() - 2.f - (r.getHeight() - 4.f) * sb->bandValue (b);
                if (b == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            g.setColour (c); g.strokePath (p, PathStrokeType (1.5f));
            g.setColour (col::dim); g.drawText ("EQ CURVE  low -> high", r.reduced (4, 2), Justification::topLeft);
        }
        else if (auto* sd = dynamic_cast<gx::SpectralDelay*> (&mod))
        {
            const int n = gx::SpectralDelay::numBands(); const float w = r.getWidth() / (float) n;
            for (int b = 0; b < n; ++b)
                for (int ch = 0; ch < 2; ++ch)
                {
                    const float v = sd->bandDelay (ch, b), h = (r.getHeight() - 4.f) * v;
                    g.setColour (c.withAlpha (ch == 0 ? 0.9f : 0.45f));
                    g.fillRect (r.getX() + w * (float) b + 1.f + (float) ch * w * 0.45f, r.getBottom() - 2.f - h, w * 0.45f - 1.f, h);
                }
            g.setColour (col::dim); g.drawText ("DELAY PER BAND (L / R)  low -> high", r.reduced (4, 2), Justification::topLeft);
        }
        else if (auto* sp = dynamic_cast<gx::SpectralProcessor*> (&mod))
        {
            const int n = gx::SpectralProcessor::kBands; const float w = r.getWidth() / (float) n;
            for (int b = 0; b < n; ++b)
            {
                const float v = jlimit (0.f, 1.f, std::sqrt (sp->bandEnv (b)) * 3.f), h = (r.getHeight() - 4.f) * v;
                g.setColour (c); g.fillRect (r.getX() + w * (float) b + 1.f, r.getBottom() - 2.f - h, w - 2.f, h);
            }
            g.setColour (col::dim); g.drawText ("MODULATOR BANDS  low -> high", r.reduced (4, 2), Justification::topLeft);
        }
    }
    static bool wants (const gx::Module& m) { return m.type == "specbeauty" || m.type == "specdelay" || m.type == "vocoder"; }
private:
    gx::Module& mod;
};

// ---------------------------------------------------------------------------
//  Generic module panel: header (power, name, RND, meter, quick routing) + controls
// ---------------------------------------------------------------------------
class ModulePanel : public Component
{
public:
    static constexpr int kRow = 74, kHead = 64, kDisplay = 64;
    ModulePanel (Ctx& c, gx::Module& m, int columns = 5, bool header = true) : ctx (c), module (m), cols (columns), showHeader (header)
    {
        accent = col::forCategory (m.category);
        for (auto& p : m.params) { auto ctl = makeControl (c, m, *p, accent); addAndMakeVisible (*ctl); controls.push_back (std::move (ctl)); }
        if (BandDisplay::wants (m)) { display = std::make_unique<BandDisplay> (m); addAndMakeVisible (*display); }
        if (showHeader)
        {
            power.setButtonText ("ON"); power.setClickingTogglesState (true); power.setToggleState (m.enabled.load(), dontSendNotification);
            power.setColour (TextButton::buttonOnColourId, accent);
            power.onClick = [this] { module.enabled = power.getToggleState(); };
            power.setTooltip ("Power. Modules without input fall asleep automatically to save CPU.");
            rnd.setButtonText ("RND"); rnd.setTooltip ("Randomize this module (safe ranges; levels stay). Shift-click = only a little.");
            rnd.onClick = [this]
            {
                static gx::Rng r ((uint64) Time::getHighResolutionTicks());
                gx::randomizeModule (module, r, ModifierKeys::currentModifiers.isShiftDown() ? 0.3f : 1.f);
                refresh();
            };
            addAndMakeVisible (power); addAndMakeVisible (rnd); addAndMakeVisible (meter);
            inBox.setTextWhenNothingSelected ("IN <-"); outBox.setTextWhenNothingSelected ("OUT ->");
            inBox.setTooltip ("Quick patch: pick a source to feed this module (adds a matrix connection)");
            outBox.setTooltip ("Quick patch: send this module somewhere (adds a matrix connection)");
            inBox.onChange = [this] { quickPatch (true); }; outBox.onChange = [this] { quickPatch (false); };
            if (! m.ins.empty()) addAndMakeVisible (inBox);
            addAndMakeVisible (outBox);
            fillRoutingBoxes();
        }
    }
    int preferredHeight (int width) const
    {
        const int cw = jmax (1, (width - 8) / cols);
        int x = 0, rows = 1; for (auto& c : controls) { const int span = dynamic_cast<Choice*> (c.get()) ? 2 : 1; if (x + span > cols) { ++rows; x = 0; } x += span; (void) cw; }
        return (showHeader ? kHead : 4) + (display ? kDisplay + 4 : 0) + rows * kRow + 6;
    }
    void paint (Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (col::panel); g.fillRect (b);
        g.setColour (col::frame.withAlpha (module.enabled.load() ? 0.65f : 0.25f)); g.drawRect (b, 1.f);
        if (showHeader)
        {
            // row 1: ON  RND  | NAME ............ | meter
            const String t = String (module.name).toUpperCase();
            const int left = rnd.getRight() + 8, right = meter.getX() - 6;
            auto tr = Rectangle<float> ((float) left, 6.f, (float) jmax (40, right - left), 24.f);
            g.setColour (col::forCategory (module.category)); g.fillRect (tr.withWidth (3.f));
            g.setColour (col::text); g.setFont (headFont (16.f));
            g.drawFittedText (t, tr.withTrimmedLeft (9.f).toNearestInt(), Justification::centredLeft, 1, 0.7f);
            g.setColour (col::line); g.fillRect (6.f, (float) kHead - 1.f, b.getWidth() - 12.f, 1.f);
        }
    }
    void resized() override
    {
        auto b = getLocalBounds().reduced (4);
        if (showHeader)
        {
            auto h = b.removeFromTop (kHead - 6); b.removeFromTop (4);
            auto r1 = h.removeFromTop (28); h.removeFromTop (2);
            power.setBounds (r1.removeFromLeft (40).reduced (0, 2));
            r1.removeFromLeft (4); rnd.setBounds (r1.removeFromLeft (44).reduced (0, 2));
            meter.setBounds (r1.removeFromRight (34).reduced (2, 8));
            // row 2: IN <-  |  OUT ->
            if (! module.ins.empty()) { inBox.setBounds (h.removeFromLeft (h.getWidth() / 2).reduced (0, 1).withTrimmedRight (3)); outBox.setBounds (h.reduced (0, 1).withTrimmedLeft (3)); }
            else outBox.setBounds (h.reduced (0, 1));
        }
        if (display) { display->setBounds (b.removeFromTop (kDisplay).reduced (2, 0)); b.removeFromTop (4); }
        const int cw = b.getWidth() / cols; int x = 0, y = b.getY();
        for (auto& c : controls)
        {
            const int span = dynamic_cast<Choice*> (c.get()) ? 2 : 1;
            if (x + span > cols) { x = 0; y += kRow; }
            c->setBounds (b.getX() + x * cw + 2, y + 2, span * cw - 4, dynamic_cast<Toggle*> (c.get()) ? 44 : kRow - 4);
            if (auto* t = dynamic_cast<Toggle*> (c.get())) t->setBounds (t->getBounds().withTrimmedTop (18));
            x += span;
        }
    }
    void refresh()
    {
        for (auto& c : controls) c->refresh();
        meter.set (module.meter[0], module.meter[1]);
        if (display) display->repaint();
        if (power.getToggleState() != module.enabled.load()) { power.setToggleState (module.enabled.load(), dontSendNotification); repaint(); }
    }
    gx::Module& getModule() { return module; }
    void fillRoutingBoxes()
    {
        inBox.clear (dontSendNotification); outBox.clear (dontSendNotification);
        auto& e = ctx.engine; const int me = e.indexOf (&module);
        for (int s = 0; s < e.numSources(); ++s) if (e.sourceModule (s) != me) inBox.addItem (e.sourceName (s), s + 1);
        for (int d = 0; d < e.numDests(); ++d) if (e.destModule (d) != me) outBox.addItem (e.destName (d), d + 1);
    }
private:
    void quickPatch (bool input)
    {
        auto& e = ctx.engine; const int me = e.indexOf (&module);
        if (input)
        {
            const int s = inBox.getSelectedId() - 1; if (s < 0) return;
            for (int d = 0; d < e.numDests(); ++d) if (e.destModule (d) == me) { e.setConnection (s, d, 1.f); break; }
            inBox.setSelectedId (0, dontSendNotification);
        }
        else
        {
            const int d = outBox.getSelectedId() - 1; if (d < 0) return;
            for (int s = 0; s < e.numSources(); ++s) if (e.sourceModule (s) == me) { e.setConnection (s, d, 1.f); break; }
            outBox.setSelectedId (0, dontSendNotification);
        }
    }
    Ctx& ctx; gx::Module& module; int cols; bool showHeader; Colour accent;
    std::vector<std::unique_ptr<ParamControl>> controls;
    std::unique_ptr<BandDisplay> display;
    TextButton power, rnd; Meter meter; ComboBox inBox, outBox;
};
// Re-tint every widget after a skin change: role colours set at construction are
// translated from the old palette to the new one, fonts follow the skin.
inline void retint (Component& c, int from, int to)
{
    auto fix = [&] (int id) { if (c.isColourSpecified (id)) c.setColour (id, col::translate (c.findColour (id), from, to)); };
    if (dynamic_cast<Slider*> (&c)) { fix (Slider::rotarySliderFillColourId); fix (Slider::trackColourId); fix (Slider::thumbColourId); fix (Slider::backgroundColourId); fix (Slider::textBoxTextColourId); }
    if (dynamic_cast<TextButton*> (&c)) { fix (TextButton::buttonOnColourId); fix (TextButton::buttonColourId); }
    if (auto* l = dynamic_cast<Label*> (&c))
    {
        fix (Label::textColourId);
        const auto f = l->getFont(); l->setFont (uiFont (10.f, f.isBold()).withHeight (f.getHeight()));
    }
    for (auto* ch : c.getChildren()) retint (*ch, from, to);
    c.repaint();
}
} // namespace ui
