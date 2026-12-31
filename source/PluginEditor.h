#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "ui/VintageLookAndFeel.h"
#include "ui/ConsoleWidgets.h"

class PluginEditor : public juce::AudioProcessorEditor,
                     private juce::AudioProcessorValueTreeState::Listener
{
public:
    explicit PluginEditor (PluginProcessor&);
    ~PluginEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    enum class ActiveTab { EQ = 0, StageA1, StageA2, StageV76 };

    struct RotaryControl
    {
        juce::Slider slider;
        juce::Label  titleLabel;
        juce::Label  valueLabel;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void setupRotary (RotaryControl& ctrl, const juce::String& paramId, const juce::String& title,
                      bool isStepped, bool isChromaticNote = false, int midiOffset = 0);
    void updateChromaticLabels();
    void setActiveTab (ActiveTab tab);
    void toggleSetupOverlay (bool show);
    void renderBackgroundCache();
    void updateStageLeds();
    juce::Rectangle<int> mainPanelBounds() const;
    juce::Rectangle<int> outputPanelBounds() const;
    void parameterChanged (const juce::String& parameterID, float newValue) override;

    PluginProcessor& processorRef;
    ui::VintageLookAndFeel lookAndFeel;
    juce::Image backgroundCache;

    ActiveTab currentTab = ActiveTab::EQ;

    // --- Barra superiore & Master ---
    juce::TextButton tabEqBtn   { "EQ" };
    juce::TextButton tabA1Btn   { "A1 PRE" };
    juce::TextButton tabA2Btn   { "A2 TAPE" };
    juce::TextButton tabV76Btn  { "V76 TUBE" };
    juce::TextButton setupBtn   { "SETUP" };
    juce::TextButton eqBypassBtn { "EQ BYPASS" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> eqBypassAtt;

    RotaryControl outGainCtrl;
    ui::LedMeter inMeter, outMeter;
    juce::TextButton bypassBtn { "BYPASS" }, autoTrimBtn { "AUTO TRIM" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAtt, autoTrimAtt;
    ui::SetupOverlay setupOverlay;
    juce::Label osRealtimeLabel, osRenderLabel;
    juce::ComboBox osRealtimeBox, osRenderBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> osRealtimeAtt, osRenderAtt;

    // --- 10 Controlli EQ SSL Cromatico + Bell ---
    RotaryControl hpfCtrl, lpfCtrl;
    RotaryControl hpfResCtrl, lpfResCtrl;
    juce::TextButton hpfSlopeBtn, lpfSlopeBtn;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> hpfSlopeAtt, lpfSlopeAtt;
    RotaryControl lfFreqCtrl, lfGainCtrl;
    RotaryControl lmfFreqCtrl, lmfGainCtrl, lmfQCtrl;
    RotaryControl hmfFreqCtrl, hmfGainCtrl, hmfQCtrl;
    RotaryControl hfFreqCtrl, hfGainCtrl;

    juce::TextButton lfBellBtn { "BELL" }, hfBellBtn { "BELL" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> lfBellAtt, hfBellAtt;

    // --- Controlli Stadio A1 ---
    juce::TextButton a1EnableBtn { "A1 ACTIVE" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> a1EnableAtt;
    RotaryControl a1Drive, a1Asym, a1Slew, a1SlewBase, a1Tol, a1Timing, a1Trim;

    // --- Controlli Stadio A2 ---
    juce::TextButton a2EnableBtn { "A2 ACTIVE" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> a2EnableAtt;
    juce::ComboBox a2ModelBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> a2ModelAtt;
    juce::ComboBox a2MainsBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> a2MainsAtt;
    RotaryControl a2Bump, a2BumpHz, a2BumpQ, a2Sag, a2SagDb, a2Bias, a2Hum;
    RotaryControl a2Tape, a2Drive, a2Glue, a2Warm, a2Space, a2Xtalk, a2Pinch;
    RotaryControl a2Move, a2WowRate, a2WowDepth, a2FlutRate, a2FlutDepth, a2Drift, a2Trim;

    // --- Controlli Stadio V76 ---
    juce::TextButton v76EnableBtn { "V76 ACTIVE" }, v76AutoGainBtn { "AUTO GAIN" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> v76EnableAtt, v76AutoGainAtt;
    juce::ComboBox v76LowCutBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> v76LowCutAtt;
    RotaryControl v76Drive, v76InGain, v76Asym, v76Char, v76Bias, v76Sag, v76HfRes, v76Nfb, v76Hyst, v76Out;

    // --- Finestra / Overlay SETUP (432 Hz / 440 Hz) ---
    juce::TextButton tuning432Btn { "432 Hz / 440 Hz" };
    juce::TextButton closeSetupBtn { "CHIUDI" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> tuning432Att;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginEditor)
};
