#pragma once
#include "VintageLookAndFeel.h"
#include <atomic>

namespace ui
{
// Meter LED stereo (picco, da -36 a 0 dBFS)
class LedMeter : public juce::Component, private juce::Timer
{
public:
    LedMeter (const juce::String& name, std::atomic<float>& l, std::atomic<float>& r) : title (name), peakL (l), peakR (r) { startTimerHz (30); }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (Palette::inkBlack);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (title, area.removeFromTop (15.0f), juce::Justification::centred);
        drawRecess (g, area, 4.0f, juce::Colour (0xff1b1d1a));
        area.reduce (6.0f, 7.0f);

        auto labels = area.removeFromBottom (13.0f);
        const float colW = area.getWidth() / 2.5f;
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));

        const float levels[] = { levelL, levelR };
        const float xs[] = { area.getX(), area.getRight() - colW };
        constexpr int segments = 18;
        const float segH = area.getHeight() / float (segments);

        for (int ch = 0; ch < 2; ++ch)
        {
            for (int i = 0; i < segments; ++i)
            {
                const float db = -36.0f + 2.0f * float (i);
                const auto colour = db >= -4.0f ? juce::Colour (0xffe0432f)
                                  : db >= -12.0f ? juce::Colour (0xffe8a32c)
                                                 : juce::Colour (0xff55b86a);
                g.setColour (levels[ch] > db ? colour : colour.withAlpha (0.16f));
                g.fillRoundedRectangle (xs[ch], area.getBottom() - float (i + 1) * segH + 1.0f,
                                        colW, segH - 2.0f, 1.0f);
            }
            g.setColour (Palette::indicatorWht);
            g.drawText (ch == 0 ? "L" : "R", juce::Rectangle<float> (xs[ch], labels.getY(), colW, labels.getHeight()),
                        juce::Justification::centred);
        }
    }

private:
    void timerCallback() override
    {
        auto next = [] (std::atomic<float>& peak, float current)
        {
            const float db = juce::Decibels::gainToDecibels (peak.exchange (0.0f), -60.0f);
            return juce::jmax (db, current - 1.2f, -60.0f);
        };
        const float l = next (peakL, levelL), r = next (peakR, levelR);
        if (! juce::approximatelyEqual (l, levelL) || ! juce::approximatelyEqual (r, levelR))
        {
            levelL = l;
            levelR = r;
            repaint();
        }
    }

    const juce::String title;
    std::atomic<float>& peakL;
    std::atomic<float>& peakR;
    float levelL = -60.0f, levelR = -60.0f;
};

// Finestra SETUP: componente a tutta finestra, sopra ogni controllo
class SetupOverlay : public juce::Component
{
public:
    static juce::Rectangle<int> modalFor (juce::Rectangle<int> full) { return full.withSizeKeepingCentre (420, 310); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.72f));
        auto modal = modalFor (getLocalBounds());
        const auto m = modal.toFloat();
        drawRaisedShadow (g, m, 7.0f, 22, 10, 0.8f);
        g.setGradientFill ({ Palette::chassisLight, m.getX(), m.getY(), Palette::chassisDark, m.getRight(), m.getBottom(), false });
        g.fillRoundedRectangle (m, 7.0f);
        g.setColour (Palette::inkBlack);
        g.drawRoundedRectangle (m, 7.0f, 1.6f);
        for (float x : { m.getX() + 14.0f, m.getRight() - 14.0f })
            for (float y : { m.getY() + 14.0f, m.getBottom() - 14.0f })
                drawScrew (g, x, y, 5.0f);

        g.setColour (Palette::inkBlack);
        g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
        g.drawText ("SETUP & RIFERIMENTO INTONAZIONE", modal.removeFromTop (48), juce::Justification::centred);
    }
};
} // namespace ui
