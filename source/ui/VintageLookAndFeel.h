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

class VintageLookAndFeel : public juce::LookAndFeel_V4
{
public:
    VintageLookAndFeel()
    {
        setColour (juce::Label::textColourId, Palette::inkBlack);
        setColour (juce::TextButton::buttonColourId, Palette::chassisDark);
        setColour (juce::TextButton::buttonOnColourId, Palette::inkBlack);
        setColour (juce::TextButton::textColourOffId, Palette::inkBlack);
        setColour (juce::TextButton::textColourOnId, Palette::indicatorWht);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<float> (float (x), float (y), float (width), float (height)).reduced (4.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre  = bounds.getCentre();
        const float angle  = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
        const bool isStepped = slider.getProperties().getWithDefault ("stepped", false);

        // Tacche radiali incise sul pannello V76
        const int numTicks = isStepped ? 13 : 11;
        g.setColour (Palette::inkBlack.withAlpha (0.75f));
        for (int i = 0; i < numTicks; ++i)
        {
            const float t = float (i) / float (numTicks - 1);
            const float a = rotaryStartAngle + t * (rotaryEndAngle - rotaryStartAngle);
            const float rIn  = radius + 1.5f;
            const float rOut = radius + ((i == 0 || i == numTicks - 1 || i == numTicks / 2) ? 5.5f : 3.5f);
            g.drawLine (centre.x + std::sin (a) * rIn,  centre.y - std::cos (a) * rIn,
                        centre.x + std::sin (a) * rOut, centre.y - std::cos (a) * rOut, 1.2f);
        }

        const float knobR = radius * 0.84f;

        // Ombra proiettata sul pannello metallico
        g.setColour (juce::Colours::black.withAlpha (0.32f));
        g.fillEllipse (centre.x - knobR + 2.0f, centre.y - knobR + 3.0f, knobR * 2.0f, knobR * 2.0f);

        // Corpo manopola in bachelite nera
        juce::ColourGradient bodyGrad (Palette::bakeliteEdge, centre.x - knobR * 0.5f, centre.y - knobR * 0.5f,
                                       Palette::bakelite,     centre.x + knobR * 0.7f, centre.y + knobR * 0.7f, true);
        g.setGradientFill (bodyGrad);
        g.fillEllipse (centre.x - knobR, centre.y - knobR, knobR * 2.0f, knobR * 2.0f);

        // Zigrinatura perimetrale tipica dei potenziometri Siemens/TAB
        g.saveState();
        g.addTransform (juce::AffineTransform::rotation (angle, centre.x, centre.y));

        g.setColour (juce::Colours::black.withAlpha (0.55f));
        constexpr int flutes = 20;
        for (int i = 0; i < flutes; ++i)
        {
            const float fa = float (i) * juce::MathConstants<float>::twoPi / float (flutes);
            g.drawLine (centre.x + std::sin (fa) * (knobR * 0.78f), centre.y - std::cos (fa) * (knobR * 0.78f),
                        centre.x + std::sin (fa) * (knobR * 0.98f), centre.y - std::cos (fa) * (knobR * 0.98f), 1.4f);
        }

        // Ghiera interna
        const float capR = knobR * 0.72f;
        g.setColour (Palette::bakelite);
        g.fillEllipse (centre.x - capR, centre.y - capR, capR * 2.0f, capR * 2.0f);
        g.setColour (Palette::bakeliteEdge);
        g.drawEllipse (centre.x - capR, centre.y - capR, capR * 2.0f, capR * 2.0f, 1.0f);

        if (isStepped)
        {
            // Selettore con barra centrale stile V76/V276
            const float barW = knobR * 0.34f;
            const float barH = knobR * 1.72f;
            g.setColour (Palette::bakeliteEdge);
            g.fillRoundedRectangle (centre.x - barW * 0.5f, centre.y - barH * 0.5f, barW, barH, 2.0f);
            g.setColour (Palette::indicatorWht);
            g.fillRect (centre.x - 1.3f, centre.y - barH * 0.46f, 2.6f, barH * 0.52f);
        }
        else
        {
            // Indice lineare bianco inciso
            g.setColour (Palette::indicatorWht);
            g.fillRoundedRectangle (centre.x - 1.4f, centre.y - knobR * 0.90f, 2.8f, knobR * 0.68f, 1.0f);
        }

        g.restoreState();
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& button,
                               const juce::Colour&, bool shouldDrawButtonAsHighlighted,
                               bool shouldDrawButtonAsDown) override
    {
        auto b = button.getLocalBounds().toFloat().reduced (1.0f);
        const bool isOn = button.getToggleState();

        juce::Colour fill = isOn ? Palette::inkBlack : Palette::chassisLight;
        if (shouldDrawButtonAsHighlighted && ! isOn)
            fill = fill.brighter (0.06f);
        if (shouldDrawButtonAsDown)
            b.translate (0.0f, 1.0f);

        g.setColour (juce::Colours::black.withAlpha (0.25f));
        g.fillRoundedRectangle (b.translated (0.0f, 1.5f), 2.5f);

        g.setColour (fill);
        g.fillRoundedRectangle (b, 2.5f);

        g.setColour (Palette::inkBlack);
        g.drawRoundedRectangle (b, 2.5f, 1.2f);

        // LED / Spia di stato broadcast
        if (button.getProperties().getWithDefault ("hasLed", false))
        {
            auto led = juce::Rectangle<float> (b.getX() + 6.0f, b.getCentreY() - 3.0f, 6.0f, 6.0f);
            g.setColour (isOn ? Palette::accentAmber : Palette::chassisDark);
            g.fillEllipse (led);
            g.setColour (Palette::inkBlack);
            g.drawEllipse (led, 0.8f);
        }
    }

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override
    {
        return juce::FontOptions (juce::jmin (12.5f, float (buttonHeight) * 0.52f), juce::Font::bold);
    }
};
} // namespace ui
