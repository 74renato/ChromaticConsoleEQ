#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace ui
{
namespace Palette
{
    inline const juce::Colour chassisBase   { 0xffb6b8ae }; // Grigio-verde V76/V276
    inline const juce::Colour chassisDark   { 0xff8f9288 };
    inline const juce::Colour chassisLight  { 0xffcfd1c7 };
    inline const juce::Colour panelInset    { 0xffa7a99f };
    inline const juce::Colour inkBlack      { 0xff1c1e1b };
    inline const juce::Colour inkMuted      { 0xff3d403a };
    inline const juce::Colour bakelite      { 0xff161719 };
    inline const juce::Colour bakeliteEdge  { 0xff2d3034 };
    inline const juce::Colour indicatorWht  { 0xfff2f1eb };
    inline const juce::Colour accentAmber   { 0xffc86d1f }; // Spia broadcast calda
    inline const juce::Colour accentGreen   { 0xff2f6f44 };
}

// Disegni condivisi (luce unica dall'alto a sinistra)
inline void drawRaisedShadow (juce::Graphics& g, juce::Rectangle<float> r, float corner, int blur, int dy, float alpha)
{
    juce::Path p;
    p.addRoundedRectangle (r, corner);
    juce::DropShadow (juce::Colours::black.withAlpha (alpha), blur, { dy / 2, dy }).drawForPath (g, p);
}

// Riquadro incassato con cornice incisa
inline void drawRecess (juce::Graphics& g, juce::Rectangle<float> r, float corner, juce::Colour fill)
{
    g.setColour (juce::Colours::white.withAlpha (0.65f));
    g.drawRoundedRectangle (r.translated (0.8f, 1.2f), corner, 1.4f);
    g.setColour (fill);
    g.fillRoundedRectangle (r, corner);

    {
        juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addRoundedRectangle (r, corner);
        g.reduceClipRegion (clip);
        const float d = juce::jmin (10.0f, r.getHeight() * 0.4f);
        g.setGradientFill ({ juce::Colours::black.withAlpha (0.28f), 0.0f, r.getY(),
                             juce::Colours::transparentBlack, 0.0f, r.getY() + d, false });
        g.fillRect (r.withHeight (d));
        g.setGradientFill ({ juce::Colours::black.withAlpha (0.18f), r.getX(), 0.0f,
                             juce::Colours::transparentBlack, r.getX() + d, 0.0f, false });
        g.fillRect (r.withWidth (d));
    }

    g.setColour (Palette::inkBlack.withAlpha (0.65f));
    g.drawRoundedRectangle (r, corner, 1.0f);
}

inline void drawScrew (juce::Graphics& g, float cx, float cy, float rad)
{
    const juce::Rectangle<float> r (cx - rad, cy - rad, rad * 2.0f, rad * 2.0f);
    drawRaisedShadow (g, r, rad, 4, 2, 0.45f);
    g.setGradientFill ({ juce::Colour (0xfff0f0ea), cx - rad, cy - rad,
                         juce::Colour (0xff66695f), cx + rad, cy + rad, false });
    g.fillEllipse (r);
    g.setColour (Palette::inkBlack.withAlpha (0.8f));
    g.drawEllipse (r, 0.8f);
    g.drawLine (cx - rad * 0.7f, cy - rad * 0.3f, cx + rad * 0.7f, cy + rad * 0.3f, rad * 0.28f);
}

class VintageLookAndFeel : public juce::LookAndFeel_V4
{
public:
    VintageLookAndFeel()
    {
        setColour (juce::Label::textColourId, Palette::inkBlack);
        setColour (juce::Label::textWhenEditingColourId, Palette::inkBlack);
        setColour (juce::Label::backgroundWhenEditingColourId, juce::Colour (0xfffffbe6));
        setColour (juce::TextEditor::textColourId, Palette::inkBlack);
        setColour (juce::TextEditor::highlightColourId, Palette::accentAmber.withAlpha (0.45f));
        setColour (juce::CaretComponent::caretColourId, Palette::inkBlack);
        setColour (juce::TextButton::textColourOffId, Palette::inkBlack);
        setColour (juce::TextButton::textColourOnId, Palette::indicatorWht);
        setColour (juce::ComboBox::textColourId, Palette::inkBlack);
        setColour (juce::PopupMenu::backgroundColourId, Palette::chassisLight);
        setColour (juce::PopupMenu::textColourId, Palette::inkBlack);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Palette::inkBlack);
        setColour (juce::PopupMenu::highlightedTextColourId, Palette::indicatorWht);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float startAngle, float endAngle,
                           juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (6.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto c = bounds.getCentre();
        const float angle = startAngle + sliderPos * (endAngle - startAngle);
        const bool isStepped = slider.getProperties().getWithDefault ("stepped", false);

        auto circle = [c] (float r) { return juce::Rectangle<float> (c.x - r, c.y - r, r * 2.0f, r * 2.0f); };
        auto polar  = [c] (float a, float r) { return juce::Point<float> (c.x + std::sin (a) * r, c.y - std::cos (a) * r); };

        // Tacche incise (ombra scura + riflesso chiaro)
        const int numTicks = isStepped ? 13 : 11;
        for (int i = 0; i < numTicks; ++i)
        {
            const float a = startAngle + float (i) / float (numTicks - 1) * (endAngle - startAngle);
            const bool major = (i == 0 || i == numTicks - 1 || i == numTicks / 2);
            const juce::Line<float> tick (polar (a, radius + 1.0f), polar (a, radius + (major ? 6.0f : 4.0f)));
            g.setColour (juce::Colours::white.withAlpha (0.7f));
            g.drawLine ({ tick.getStart().translated (0.7f, 1.0f), tick.getEnd().translated (0.7f, 1.0f) }, 1.2f);
            g.setColour (Palette::inkBlack.withAlpha (0.85f));
            g.drawLine (tick, 1.2f);
        }

        const float knobR = radius * 0.90f;

        // Ombra portata
        drawRaisedShadow (g, circle (knobR), knobR, juce::roundToInt (knobR * 0.45f) + 2,
                          juce::roundToInt (knobR * 0.18f) + 1, 0.55f);

        // Flangia zigrinata
        g.setGradientFill ({ juce::Colour (0xff4a4e54), c.x - knobR * 0.7f, c.y - knobR * 0.7f,
                             juce::Colour (0xff08090a), c.x + knobR * 0.7f, c.y + knobR * 0.7f, false });
        g.fillEllipse (circle (knobR));

        constexpr int flutes = 24;
        for (int i = 0; i < flutes; ++i)
        {
            const float a = angle + float (i) * juce::MathConstants<float>::twoPi / float (flutes);
            const float light = 0.5f + 0.5f * std::cos (a + juce::MathConstants<float>::pi * 0.25f);
            g.setColour (juce::Colours::white.withAlpha (0.06f + 0.30f * light));
            g.drawLine ({ polar (a, knobR * 0.80f), polar (a, knobR * 0.97f) }, 1.4f);
        }

        // Cupola in bachelite
        const float capR = knobR * 0.74f;
        drawRaisedShadow (g, circle (capR), capR, 5, 2, 0.6f);
        g.setGradientFill ({ juce::Colour (0xff4b4f55), c.x - capR * 0.45f, c.y - capR * 0.55f,
                             juce::Colour (0xff101113), c.x + capR * 0.55f, c.y + capR * 0.85f, true });
        g.fillEllipse (circle (capR));
        g.setGradientFill ({ juce::Colours::white.withAlpha (0.35f), c.x - capR, c.y - capR,
                             juce::Colours::black.withAlpha (0.5f), c.x + capR, c.y + capR, false });
        g.drawEllipse (circle (capR - 0.6f), 1.2f);

        juce::Path pointer;
        if (isStepped)
        {
            // Barra selettrice stile V76/V276
            const float barW = knobR * 0.34f;
            const juce::Rectangle<float> bar (c.x - barW * 0.5f, c.y - knobR * 0.84f, barW, knobR * 1.68f);
            pointer.addRoundedRectangle (bar, 3.0f);
            pointer.applyTransform (juce::AffineTransform::rotation (angle, c.x, c.y));
            juce::DropShadow (juce::Colours::black.withAlpha (0.7f), 5, { 2, 3 }).drawForPath (g, pointer);
            g.setGradientFill ({ juce::Colour (0xff5a5e65), c.x - knobR, c.y - knobR,
                                 juce::Colour (0xff1b1d20), c.x + knobR, c.y + knobR, false });
            g.fillPath (pointer);
        }

        g.setColour (Palette::indicatorWht);
        g.drawLine ({ polar (angle, knobR * 0.25f), polar (angle, knobR * (isStepped ? 0.78f : 0.70f)) }, 2.6f);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                               bool highlighted, bool down) override
    {
        auto b = button.getLocalBounds().toFloat().reduced (2.0f);
        const bool isOn = button.getToggleState() && ! button.getProperties().getWithDefault ("neutral", false);

        if (down)
            b.translate (0.0f, 1.0f);
        else
            drawRaisedShadow (g, b, 3.0f, 4, 2, 0.45f);

        auto top    = isOn ? juce::Colour (0xff101110) : juce::Colour (0xffe2e3da);
        auto bottom = isOn ? juce::Colour (0xff2c2e2b) : juce::Colour (0xffb4b6ab);
        if (highlighted)
        {
            top = top.brighter (0.08f);
            bottom = bottom.brighter (0.08f);
        }

        g.setGradientFill ({ top, 0.0f, b.getY(), bottom, 0.0f, b.getBottom(), false });
        g.fillRoundedRectangle (b, 3.0f);
        g.setColour (juce::Colours::white.withAlpha (isOn ? 0.12f : 0.8f));
        g.drawHorizontalLine (juce::roundToInt (b.getY() + 1.0f), b.getX() + 3.0f, b.getRight() - 3.0f);
        g.setColour (Palette::inkBlack);
        g.drawRoundedRectangle (b, 3.0f, 1.0f);

        if (button.getProperties().getWithDefault ("hasLed", false))
        {
            // Nei tab il LED indica lo stadio audio, altrove lo stato del pulsante
            const bool lit = button.getProperties().getWithDefault ("ledOn", isOn);
            const juce::Rectangle<float> led (b.getX() + 6.0f, b.getCentreY() - 3.5f, 7.0f, 7.0f);
            if (lit)
            {
                g.setColour (Palette::accentAmber.withAlpha (0.35f));
                g.fillEllipse (led.expanded (2.5f));
            }
            g.setGradientFill ({ lit ? juce::Colour (0xffffc46a) : juce::Colour (0xff777a72), led.getX(), led.getY(),
                                 lit ? Palette::accentAmber : juce::Colour (0xff3b3d38), led.getRight(), led.getBottom(), false });
            g.fillEllipse (led);
            g.setColour (Palette::inkBlack);
            g.drawEllipse (led, 0.8f);
        }
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool down) override
    {
        auto area = button.getLocalBounds().reduced (4, 2);
        if (button.getProperties().getWithDefault ("hasLed", false))
            area.removeFromLeft (13);
        if (down)
            area.translate (0, 1);

        g.setFont (getTextButtonFont (button, button.getHeight()));
        const bool isOn = button.getToggleState() && ! button.getProperties().getWithDefault ("neutral", false);
        g.setColour (button.findColour (isOn ? juce::TextButton::textColourOnId
                                                                : juce::TextButton::textColourOffId));
        g.drawFittedText (button.getButtonText(), area, juce::Justification::centred, 1);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override
    {
        return juce::FontOptions (juce::jmin (12.5f, float (buttonHeight) * 0.52f), juce::Font::bold);
    }

    // Finestrella valori incassata
    void drawLabel (juce::Graphics& g, juce::Label& label) override
    {
        if (! label.getProperties().getWithDefault ("window", false))
        {
            LookAndFeel_V4::drawLabel (g, label);
            return;
        }

        auto r = label.getLocalBounds().toFloat();
        r = r.withSizeKeepingCentre (juce::jmin (r.getWidth() - 2.0f, 82.0f), r.getHeight() - 2.0f);
        drawRecess (g, r, 2.5f, juce::Colour (0xffd9d8c8));
        g.setColour (Palette::inkBlack);
        g.setFont (label.getFont());
        if (! label.isBeingEdited())
            g.drawFittedText (label.getText(), r.toNearestInt(), juce::Justification::centred, 1);
    }

    void drawComboBox (juce::Graphics& g, int width, int height, bool,
                       int, int, int, int, juce::ComboBox&) override
    {
        const auto b = juce::Rectangle<int> (width, height).toFloat().reduced (2.0f);
        drawRaisedShadow (g, b, 3.0f, 4, 2, 0.45f);
        g.setGradientFill ({ juce::Colour (0xffe2e3da), 0.0f, b.getY(),
                             juce::Colour (0xffb4b6ab), 0.0f, b.getBottom(), false });
        g.fillRoundedRectangle (b, 3.0f);
        g.setColour (Palette::inkBlack);
        g.drawRoundedRectangle (b, 3.0f, 1.0f);

        juce::Path arrow;
        const float ax = b.getRight() - 14.0f, ay = b.getCentreY();
        arrow.addTriangle (ax - 4.5f, ay - 2.5f, ax + 4.5f, ay - 2.5f, ax, ay + 3.5f);
        g.fillPath (arrow);
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override  { return juce::FontOptions (12.5f, juce::Font::bold); }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (6, 2, box.getWidth() - 30, box.getHeight() - 4);
        label.setFont (getComboBoxFont (box));
    }
};
} // namespace ui
