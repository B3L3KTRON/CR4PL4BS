// =============================================================================
//  Help.h  —  quick guide overlay: numbered markers on the real controls plus a
//  panel with short explanations. Toggle with "?" or the H key.
// =============================================================================
#pragma once
#include "Ui.h"

namespace ui
{
class HelpOverlay : public Component
{
public:
    struct Item { Rectangle<int> area; String text; };

    HelpOverlay()
    {
        closeB.setButtonText (String (CharPointer_UTF8 ("SCHLIESSEN  (H)")));
        closeB.onClick = [this] { if (onClose) onClose(); };
        startB.setButtonText ("BEIM START ZEIGEN");
        startB.setClickingTogglesState (true);
        startB.onClick = [this] { if (onShowAtStart) onShowAtStart (startB.getToggleState()); };
        addAndMakeVisible (closeB); addAndMakeVisible (startB);
        setWantsKeyboardFocus (false);
    }
    std::function<void()> onClose;
    std::function<void (bool)> onShowAtStart;

    void setItems (std::vector<Item> it) { items = std::move (it); resized(); repaint(); }
    void setShowAtStart (bool b) { startB.setToggleState (b, dontSendNotification); }

    void paint (Graphics& g) override
    {
        g.fillAll (Colours::black.withAlpha (0.72f));
        // markers on the real controls
        for (size_t i = 0; i < items.size(); ++i)
        {
            const auto r = items[i].area.toFloat();
            g.setColour (col::amber); g.drawRect (r.expanded (2.f), 2.f);
            auto badge = Rectangle<float> (r.getX() - 4.f, r.getY() - 12.f, 24.f, 24.f);
            g.setColour (col::amber); g.fillEllipse (badge);
            g.setColour (Colours::black); g.setFont (uiFont (11.f, true));
            g.drawText (String ((int) i + 1), badge, Justification::centred);
        }
        // explanation panel
        auto p = panelBounds().toFloat();
        g.setColour (col::bg); g.fillRect (p);
        g.setColour (col::text); g.drawRect (p, 1.5f);
        auto inner = p.reduced (18.f, 14.f);
        g.setFont (headFont (20.f)); g.drawText ("KURZANLEITUNG", inner.removeFromTop (28.f), Justification::centredLeft);
        inner.removeFromTop (6.f);
        for (size_t i = 0; i < items.size(); ++i)
        {
            auto row = inner.removeFromTop (rowH);
            g.setColour (col::amber); g.setFont (uiFont (11.f, true));
            g.drawText (String ((int) i + 1), row.removeFromLeft (26.f).withHeight (18.f), Justification::centredLeft);
            g.setColour (col::text); g.setFont (uiFont (10.5f));
            g.drawFittedText (items[i].text, row.toNearestInt(), Justification::topLeft, 3, 1.f);
        }
    }
    void resized() override
    {
        auto p = panelBounds().reduced (18, 14);
        auto bottom = p.removeFromBottom (30);
        closeB.setBounds (bottom.removeFromRight (150));
        bottom.removeFromRight (10);
        startB.setBounds (bottom.removeFromRight (170));
    }
    void mouseDown (const MouseEvent& e) override
    {
        if (! panelBounds().contains (e.getPosition()) && onClose) onClose();   // click anywhere else closes
    }
private:
    static constexpr float rowH = 44.f;
    Rectangle<int> panelBounds() const
    {
        const int w = jmin (560, getWidth() - 40), h = jmin (getHeight() - 40, 28 + 6 + (int) (items.size() * rowH) + 80);
        return { getWidth() - w - 24, getHeight() - h - 24, w, h };
    }
    std::vector<Item> items;
    TextButton closeB, startB;
};
} // namespace ui
