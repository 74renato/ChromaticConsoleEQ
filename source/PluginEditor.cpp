#include "PluginEditor.h"
#include "dsp/ChromaticSSLEQ.h"

namespace
{
void configureVintageButton (juce::TextButton& btn, bool hasLed = true)
{
    btn.setClickingTogglesState (true);
    btn.getProperties().set ("hasLed", hasLed);
}

void layoutKnob (juce::Component& parent, auto& ctrl, juce::Rectangle<int> area)
{
    ctrl.titleLabel.setVisible (true);
    ctrl.slider.setVisible (true);
    ctrl.valueLabel.setVisible (true);

    ctrl.titleLabel.setBounds (area.removeFromTop (18));
    ctrl.valueLabel.setBounds (area.removeFromBottom (18));
    ctrl.slider.setBounds (area.reduced (2));
    juce::ignoreUnused (parent);
}
} // namespace

PluginEditor::PluginEditor (PluginProcessor& p)
    : AudioProcessorEditor (&p), processorRef (p),
      inMeter ("IN", p.inputPeakL, p.inputPeakR),
      outMeter ("OUT", p.outputPeakL, p.outputPeakR)
{
    setLookAndFeel (&lookAndFeel);

    // Tab di navigazione (non sono toggle APVTS, gestiscono solo la vista)
    for (auto* b : { &tabEqBtn, &tabA1Btn, &tabA2Btn, &tabV76Btn, &setupBtn })
    {
        addAndMakeVisible (*b);
        b->setClickingTogglesState (false);
    }
    for (auto* b : { &tabEqBtn, &tabA1Btn, &tabA2Btn, &tabV76Btn })
        b->getProperties().set ("isTab", true);
    for (auto* b : { &tabA1Btn, &tabA2Btn, &tabV76Btn })
        b->getProperties().set ("hasLed", true);
    addAndMakeVisible (inMeter);
    addAndMakeVisible (outMeter);

    addAndMakeVisible (bypassBtn);
    configureVintageButton (bypassBtn);
    bypassAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processorRef.apvts, "global_bypass", bypassBtn);
    addAndMakeVisible (autoTrimBtn);
    configureVintageButton (autoTrimBtn);
    autoTrimAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processorRef.apvts, "auto_trim", autoTrimBtn);

    tabEqBtn.onClick  = [this] { setActiveTab (ActiveTab::EQ); };
    tabA1Btn.onClick  = [this] { setActiveTab (ActiveTab::StageA1); };
    tabA2Btn.onClick  = [this] { setActiveTab (ActiveTab::StageA2); };
    tabV76Btn.onClick = [this] { setActiveTab (ActiveTab::StageV76); };
    setupBtn.onClick  = [this] { toggleSetupOverlay (true); };

    addAndMakeVisible (eqBypassBtn);
    configureVintageButton (eqBypassBtn);
    eqBypassAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processorRef.apvts, "eq_bypass", eqBypassBtn);

    setupRotary (outGainCtrl, "out_gain", "OUTPUT dB", false);

    // --- 10 CONTROLLI EQ SSL CROMATICO ---
    setupRotary (hpfCtrl,     "hpf_freq", "HPF",      false);
    setupRotary (lpfCtrl,     "lpf_freq", "LPF",      false);
    setupRotary (hpfResCtrl,  "hpf_res",  "RES",      false);
    setupRotary (lpfResCtrl,  "lpf_res",  "RES",      false);

    auto setupSlope = [this] (juce::TextButton& b, std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>& att,
                              const char* id)
    {
        addAndMakeVisible (b);
        configureVintageButton (b);
        b.getProperties().set ("neutral", true);       // selettore, non interruttore: resta chiaro
        b.getProperties().set ("hasLed", false);
        b.onStateChange = [&b] { b.setButtonText (b.getToggleState() ? "24 dB" : "12 dB"); };
        att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (processorRef.apvts, id, b);
        b.onStateChange();
    };
    setupSlope (hpfSlopeBtn, hpfSlopeAtt, "hpf_slope");
    setupSlope (lpfSlopeBtn, lpfSlopeAtt, "lpf_slope");

    setupRotary (lfFreqCtrl,  "lf_note",  "LF NOTE",  true, true, dsp::ChromaticSSLEQ::kLfMin);
    setupRotary (lfGainCtrl,  "lf_gain",  "LF GAIN",  false);
    setupRotary (lmfFreqCtrl, "lmf_note", "LMF NOTE", true, true, dsp::ChromaticSSLEQ::kLmfMin);
    setupRotary (lmfGainCtrl, "lmf_gain", "LMF GAIN", false);
    setupRotary (lmfQCtrl,    "lmf_q",    "LMF Q",    false);
    setupRotary (hmfFreqCtrl, "hmf_note", "HMF NOTE", true, true, dsp::ChromaticSSLEQ::kHmfMin);
    setupRotary (hmfGainCtrl, "hmf_gain", "HMF GAIN", false);
    setupRotary (hmfQCtrl,    "hmf_q",    "HMF Q",    false);
    setupRotary (hfFreqCtrl,  "hf_note",  "HF NOTE",  true, true, dsp::ChromaticSSLEQ::kHfMin);
    setupRotary (hfGainCtrl,  "hf_gain",  "HF GAIN",  false);

    addAndMakeVisible (lfBellBtn);
    configureVintageButton (lfBellBtn);
    lfBellAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processorRef.apvts, "lf_bell", lfBellBtn);

    addAndMakeVisible (hfBellBtn);
    configureVintageButton (hfBellBtn);
    hfBellAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processorRef.apvts, "hf_bell", hfBellBtn);

    // --- STADIO A1 ---
    addChildComponent (a1EnableBtn);
    configureVintageButton (a1EnableBtn);
    a1EnableAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processorRef.apvts, "a1_enable", a1EnableBtn);
    setupRotary (a1Drive,  "a1_drive",  "DRIVE",     false);
    setupRotary (a1Asym,   "a1_asym",   "ASYMMETRY", false);
    setupRotary (a1Slew,   "a1_slew",   "SLEW RATE", false);
    setupRotary (a1SlewBase, "a1_slew_base", "S.BASE", false);
    setupRotary (a1Tol,    "a1_tol",    "TOLERANCE", false);
    setupRotary (a1Timing, "a1_timing", "TIMING",    false);
    setupRotary (a1Trim,   "a1_trim",   "TRIM dB",   false);

    // --- STADIO A2 ---
    addChildComponent (a2EnableBtn);
    configureVintageButton (a2EnableBtn);
    a2EnableAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processorRef.apvts, "a2_enable", a2EnableBtn);
    a2ModelBox.addItemList ({ "Tape", "Vinyl", "Console" }, 1);
    addChildComponent (a2ModelBox);
    a2ModelAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        processorRef.apvts, "a2_model", a2ModelBox);
    a2MainsBox.addItemList ({ "Rete 50 Hz", "Rete 60 Hz" }, 1);
    addChildComponent (a2MainsBox);
    a2MainsAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        processorRef.apvts, "a2_mains", a2MainsBox);
    setupRotary (a2Bump,  "a2_bump",  "HEAD BUMP", false);
    setupRotary (a2Sag,   "a2_sag",   "VOLT SAG",  false);
    setupRotary (a2Tape,  "a2_tape",  "SATURATION",false);
    setupRotary (a2Warm,  "a2_warm",  "WARMTH",    false);
    setupRotary (a2Move,  "a2_move",  "WOW/FLUT",  false);
    setupRotary (a2Space, "a2_space", "SPACE", false);
    setupRotary (a2Trim,  "a2_trim",  "TRIM dB",   false);
    setupRotary (a2BumpHz, "a2_bump_hz", "BUMP FREQ", false);
    setupRotary (a2BumpQ, "a2_bump_q", "BUMP Q", false);
    setupRotary (a2SagDb, "a2_sag_db", "SAG DEPTH", false);
    setupRotary (a2Bias, "a2_bias", "BIAS", false);
    setupRotary (a2Hum, "a2_hum", "HUM", false);
    setupRotary (a2Drive, "a2_drive", "DRIVE", false);
    setupRotary (a2Glue, "a2_glue", "GLUE", false);
    setupRotary (a2Xtalk, "a2_xtalk", "XTALK", false);
    setupRotary (a2Pinch, "a2_pinch", "PINCH", false);
    setupRotary (a2WowRate, "a2_wow_rate", "WOW RATE", false);
    setupRotary (a2WowDepth, "a2_wow_depth", "WOW DEPTH", false);
    setupRotary (a2FlutRate, "a2_flut_rate", "FLUT RATE", false);
    setupRotary (a2FlutDepth, "a2_flut_depth", "FLUT DEPTH", false);
    setupRotary (a2Drift, "a2_drift", "DRIFT", false);

    // --- STADIO V76 ---
    addChildComponent (v76EnableBtn);
    configureVintageButton (v76EnableBtn);
    v76EnableAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processorRef.apvts, "v76_enable", v76EnableBtn);
    addChildComponent (v76AutoGainBtn);
    configureVintageButton (v76AutoGainBtn);
    v76AutoGainAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processorRef.apvts, "v76_autogain", v76AutoGainBtn);
    v76LowCutBox.addItemList ({ "Gerade (Off)", "80 Hz", "300 Hz" }, 1);
    addChildComponent (v76LowCutBox);
    v76LowCutAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        processorRef.apvts, "v76_lowcut", v76LowCutBox);
    setupRotary (v76Drive,  "v76_drive",   "DRIVE",      false);
    setupRotary (v76InGain, "v76_in_gain", juce::String::fromUTF8 ("VERST\xc3\x84RKUNG"),false);
    setupRotary (v76Asym,   "v76_asym",    "ASYMMETRY",  false);
    setupRotary (v76Char,   "v76_char",    "CHARACTER",  false);
    setupRotary (v76Sag,    "v76_sag",     "TUBE SAG",   false);
    setupRotary (v76HfRes,  "v76_hf_res",  "3kHz / HF",  false);
    setupRotary (v76Nfb,    "v76_nfb",     "FEEDBACK",   false);
    setupRotary (v76Hyst,   "v76_hyst",    "HYSTERESIS", false);
    setupRotary (v76Bias, "v76_bias", "BIAS", false);
    setupRotary (v76Out, "v76_out", "V76 OUT", false);
    // --- FINESTRA / OVERLAY SETUP ---
    addChildComponent (setupOverlay);
    setupOverlay.addAndMakeVisible (tuning432Btn);
    configureVintageButton (tuning432Btn);
    tuning432Att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processorRef.apvts, "tuning_432", tuning432Btn);

    setupOverlay.addAndMakeVisible (closeSetupBtn);

    osRealtimeBox.addItemList ({ "2x", "4x" }, 1);
    osRenderBox.addItemList ({ "2x", "4x", "8x" }, 1);
    osRealtimeLabel.setText ("Oversampling realtime", juce::dontSendNotification);
    osRenderLabel.setText ("Oversampling render", juce::dontSendNotification);
    for (auto* c : std::initializer_list<juce::Component*> { &osRealtimeLabel, &osRealtimeBox, &osRenderLabel, &osRenderBox })
        setupOverlay.addAndMakeVisible (c);
    osRealtimeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        processorRef.apvts, "os_realtime", osRealtimeBox);
    osRenderAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        processorRef.apvts, "os_render", osRenderBox);
    closeSetupBtn.onClick = [this] { toggleSetupOverlay (false); };

    // Listener sui parametri cromatici e sull'intonazione 432/440 Hz
    for (const auto* id : { "a1_enable", "a2_enable", "v76_enable", "tuning_432", "lf_note", "lmf_note", "hmf_note", "hf_note" })
        processorRef.apvts.addParameterListener (id, this);

    updateChromaticLabels();
    updateStageLeds();
    setActiveTab (ActiveTab::EQ);
    setSize (920, 500);
}

PluginEditor::~PluginEditor()
{
    for (const auto* id : { "a1_enable", "a2_enable", "v76_enable", "tuning_432", "lf_note", "lmf_note", "hmf_note", "hf_note" })
        processorRef.apvts.removeParameterListener (id, this);
    setLookAndFeel (nullptr);
}

void PluginEditor::parameterChanged (const juce::String&, float)
{
    juce::MessageManager::callAsync ([safeThis = juce::Component::SafePointer<PluginEditor> (this)]
    {
        if (safeThis != nullptr)
        {
            safeThis->updateChromaticLabels();
            safeThis->updateStageLeds();
        }
    });
}

void PluginEditor::setupRotary (RotaryControl& ctrl, const juce::String& paramId, const juce::String& title,
                                bool isStepped, bool isChromaticNote, int midiOffset)
{
    ctrl.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    ctrl.slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    ctrl.slider.getProperties().set ("stepped", isStepped);
    ctrl.slider.getProperties().set ("isChromatic", isChromaticNote);
    ctrl.slider.getProperties().set ("midiOffset", midiOffset);

    ctrl.titleLabel.setText (title, juce::dontSendNotification);
    ctrl.titleLabel.setJustificationType (juce::Justification::centred);
    ctrl.titleLabel.setFont (juce::FontOptions (11.5f, juce::Font::bold));

    ctrl.valueLabel.setJustificationType (juce::Justification::centred);
    ctrl.valueLabel.setFont (juce::FontOptions (11.0f, juce::Font::plain));

    addAndMakeVisible (ctrl.slider);
    addAndMakeVisible (ctrl.titleLabel);
    addAndMakeVisible (ctrl.valueLabel);
    ctrl.valueLabel.getProperties().set ("window", true);

    ctrl.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        processorRef.apvts, paramId, ctrl.slider);

    if (! isChromaticNote)
    {
        ctrl.slider.onValueChange = [&ctrl]
        {
            ctrl.valueLabel.setText (ctrl.slider.getTextFromValue (ctrl.slider.getValue()), juce::dontSendNotification);
        };
        ctrl.slider.onValueChange();
    }
    else
    {
        ctrl.slider.onValueChange = [this] { updateChromaticLabels(); };
    }

    // Doppio click sul valore per scriverlo
    ctrl.valueLabel.setEditable (false, true, false);
    ctrl.valueLabel.onTextChange = [this, &ctrl, isChromaticNote]
    {
        ctrl.slider.setValue (ctrl.slider.getValueFromText (ctrl.valueLabel.getText()), juce::sendNotificationSync);
        if (isChromaticNote)
            updateChromaticLabels();
        else
            ctrl.slider.onValueChange();
    };
}

void PluginEditor::updateChromaticLabels()
{
    const bool is432 = processorRef.apvts.getRawParameterValue ("tuning_432")->load() > 0.5f;
    tuning432Btn.setButtonText (is432 ? "INTONAZIONE: 432 Hz" : "INTONAZIONE: 440 Hz");

    auto formatBand = [is432] (RotaryControl& c, int minMidi)
    {
        const int idx = static_cast<int> (std::lround (c.slider.getValue()));
        const int midi = minMidi + idx;
        const double hz = dsp::ChromaticSSLEQ::midiToFreq (midi, is432);
        c.valueLabel.setText (PluginProcessor::getMidiNoteName (midi) + " " + juce::String (std::lround (hz)) + "Hz",
                              juce::dontSendNotification);
    };

    formatBand (lfFreqCtrl,  dsp::ChromaticSSLEQ::kLfMin);
    formatBand (lmfFreqCtrl, dsp::ChromaticSSLEQ::kLmfMin);
    formatBand (hmfFreqCtrl, dsp::ChromaticSSLEQ::kHmfMin);
    formatBand (hfFreqCtrl,  dsp::ChromaticSSLEQ::kHfMin);
}
void PluginEditor::setActiveTab (ActiveTab tab)
{
    currentTab = tab;
    setupOverlay.setVisible (false);

    tabEqBtn.setToggleState  (tab == ActiveTab::EQ,       juce::dontSendNotification);
    tabA1Btn.setToggleState  (tab == ActiveTab::StageA1,  juce::dontSendNotification);
    tabA2Btn.setToggleState  (tab == ActiveTab::StageA2,  juce::dontSendNotification);
    tabV76Btn.setToggleState (tab == ActiveTab::StageV76, juce::dontSendNotification);

    auto setGroupVisible = [] (std::initializer_list<RotaryControl*> list, bool vis)
    {
        for (auto* c : list)
        {
            c->slider.setVisible (vis);
            c->titleLabel.setVisible (vis);
            c->valueLabel.setVisible (vis);
        }
    };

    const bool isEq  = (tab == ActiveTab::EQ);
    const bool isA1  = (tab == ActiveTab::StageA1);
    const bool isA2  = (tab == ActiveTab::StageA2);
    const bool isV76 = (tab == ActiveTab::StageV76);

    hpfSlopeBtn.setVisible (isEq);
    lpfSlopeBtn.setVisible (isEq);
    setGroupVisible ({ &hpfCtrl, &lpfCtrl, &hpfResCtrl, &lpfResCtrl, &lfFreqCtrl, &lfGainCtrl,
                       &lmfFreqCtrl, &lmfGainCtrl, &lmfQCtrl,
                       &hmfFreqCtrl, &hmfGainCtrl, &hmfQCtrl,
                       &hfFreqCtrl, &hfGainCtrl }, isEq);
    lfBellBtn.setVisible (isEq);
    hfBellBtn.setVisible (isEq);

    a1EnableBtn.setVisible (isA1);
    setGroupVisible ({ &a1Drive, &a1Asym, &a1Slew, &a1SlewBase, &a1Tol, &a1Timing, &a1Trim }, isA1);

    a2EnableBtn.setVisible (isA2);
    a2ModelBox.setVisible (isA2);
    a2MainsBox.setVisible (isA2);
    setGroupVisible ({ &a2Bump, &a2BumpHz, &a2BumpQ, &a2Sag, &a2SagDb, &a2Bias, &a2Hum,
                       &a2Tape, &a2Drive, &a2Glue, &a2Warm, &a2Space, &a2Xtalk, &a2Pinch,
                       &a2Move, &a2WowRate, &a2WowDepth, &a2FlutRate, &a2FlutDepth, &a2Drift, &a2Trim }, isA2);

    v76EnableBtn.setVisible (isV76);
    v76AutoGainBtn.setVisible (isV76);
    v76LowCutBox.setVisible (isV76);
    setGroupVisible ({ &v76Drive, &v76InGain, &v76Asym, &v76Char, &v76Bias, &v76Sag, &v76HfRes, &v76Nfb, &v76Hyst, &v76Out }, isV76);

    resized();
    repaint();
}

void PluginEditor::toggleSetupOverlay (bool show)
{
    setupOverlay.setVisible (show);
    if (show)
        setupOverlay.toFront (false);
}

void PluginEditor::updateStageLeds()
{
    auto set = [this] (juce::Button& b, const char* id)
    {
        b.getProperties().set ("ledOn", processorRef.apvts.getRawParameterValue (id)->load() > 0.5f);
        b.repaint();
    };
    set (tabA1Btn,  "a1_enable");
    set (tabA2Btn,  "a2_enable");
    set (tabV76Btn, "v76_enable");
}

void PluginEditor::renderBackgroundCache()
{
    const int w = getWidth(), h = getHeight();
    if (w <= 0 || h <= 0) return;

    backgroundCache = juce::Image (juce::Image::RGB, w, h, true);
    juce::Graphics g (backgroundCache);
    const float fw = float (w), fh = float (h);

    // Chassis con luce diffusa dall'alto a sinistra
    g.setGradientFill ({ ui::Palette::chassisLight, 0.0f, 0.0f, ui::Palette::chassisDark, fw, fh, false });
    g.fillAll();
    g.setColour (ui::Palette::chassisBase.withAlpha (0.55f));
    g.fillAll();

    // Vernice martellata
    juce::Random rnd (76);
    for (int i = 0; i < w * h / 16; ++i)
    {
        const float x = rnd.nextFloat() * fw, y = rnd.nextFloat() * fh, d = 1.5f + rnd.nextFloat() * 3.0f;
        g.setColour (juce::Colours::black.withAlpha (0.035f));
        g.fillEllipse (x + 0.7f, y + 0.9f, d, d);
        g.setColour (juce::Colours::white.withAlpha (0.055f));
        g.fillEllipse (x, y, d, d);
    }

    // Smusso dello chassis
    g.setColour (juce::Colours::white.withAlpha (0.75f));
    g.fillRect (0, 0, w, 2);
    g.fillRect (0, 0, 2, h);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillRect (0, h - 3, w, 3);
    g.fillRect (w - 3, 0, 3, h);

    for (float x : { 16.0f, fw - 16.0f })
        for (float y : { 16.0f, fh - 16.0f })
            ui::drawScrew (g, x, y, 7.0f);

    // Separatore inciso
    g.setColour (ui::Palette::inkBlack.withAlpha (0.6f));
    g.fillRect (28.0f, 55.0f, fw - 56.0f, 1.2f);
    g.setColour (juce::Colours::white.withAlpha (0.7f));
    g.fillRect (28.0f, 56.4f, fw - 56.0f, 1.0f);

    // Targhetta metallica con rivetti
    const juce::Rectangle<float> plate (30.0f, 14.0f, 252.0f, 32.0f);
    ui::drawRaisedShadow (g, plate, 3.0f, 6, 3, 0.45f);
    g.setGradientFill ({ juce::Colour (0xffe9e9e2), 0.0f, plate.getY(),
                         juce::Colour (0xffaaaca3), 0.0f, plate.getBottom(), false });
    g.fillRoundedRectangle (plate, 3.0f);
    g.setColour (ui::Palette::inkBlack);
    g.drawRoundedRectangle (plate, 3.0f, 1.5f);
    for (float x : { plate.getX() + 9.0f, plate.getRight() - 9.0f })
        ui::drawScrew (g, x, plate.getCentreY(), 3.0f);
    g.setFont (juce::FontOptions (14.5f, juce::Font::bold));
    g.setColour (juce::Colours::white.withAlpha (0.8f));
    g.drawText ("V76 / CHROMATIC CONSOLE", plate.translated (0.8f, 1.0f), juce::Justification::centred);
    g.setColour (ui::Palette::inkBlack);
    g.drawText ("V76 / CHROMATIC CONSOLE", plate, juce::Justification::centred);

    // Riquadro principale e modulo d'uscita
    const auto fill = ui::Palette::panelInset.withAlpha (0.55f);
    ui::drawRecess (g, mainPanelBounds().toFloat(), 5.0f, fill);
    ui::drawRecess (g, outputPanelBounds().toFloat(), 5.0f, fill);

    // Flusso audio
    const char* stages[] = { "IN", "A1", "EQ", "A2", "V76", "OUT" };
    float x = fw * 0.5f - 177.0f;
    g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
    for (int i = 0; i < 6; ++i)
    {
        g.setColour (ui::Palette::inkBlack);
        g.drawText (stages[i], juce::Rectangle<float> (x, fh - 22.0f, 34.0f, 14.0f), juce::Justification::centred);
        if (i < 5)
            g.drawArrow ({ x + 40.0f, fh - 15.0f, x + 58.0f, fh - 15.0f }, 1.2f, 6.0f, 5.0f);
        x += 64.0f;
    }
}

juce::Rectangle<int> PluginEditor::mainPanelBounds() const   { return { 28, 66, getWidth() - 188, getHeight() - 92 }; }
juce::Rectangle<int> PluginEditor::outputPanelBounds() const { return { getWidth() - 148, 66, 120, getHeight() - 92 }; }

void PluginEditor::paint (juce::Graphics& g)
{
    if (backgroundCache.isNull() || backgroundCache.getWidth() != getWidth() || backgroundCache.getHeight() != getHeight())
        renderBackgroundCache();

    g.drawImageAt (backgroundCache, 0, 0);
}

void PluginEditor::resized()
{
    auto area = getLocalBounds().reduced (32, 14);
    auto topBar = area.removeFromTop (36);

    topBar.removeFromLeft (255); // spazio titolo
    const int tabW = 82;
    tabEqBtn.setBounds  (topBar.removeFromLeft (tabW).reduced (2));
    tabA1Btn.setBounds  (topBar.removeFromLeft (tabW).reduced (2));
    tabA2Btn.setBounds  (topBar.removeFromLeft (tabW).reduced (2));
    tabV76Btn.setBounds (topBar.removeFromLeft (tabW).reduced (2));
    setupBtn.setBounds  (topBar.removeFromRight (74).reduced (2));
    eqBypassBtn.setBounds (topBar.removeFromRight (94).reduced (2));
    topBar.removeFromRight (6);
    bypassBtn.setBounds (topBar.removeFromRight (90).reduced (2));

    auto output = outputPanelBounds().reduced (8, 10);
    layoutKnob (*this, outGainCtrl, output.removeFromTop (130).withSizeKeepingCentre (96, 130));
    output.removeFromTop (6);
    autoTrimBtn.setBounds (output.removeFromTop (28));
    output.removeFromTop (8);
    inMeter.setBounds (output.removeFromLeft (output.getWidth() / 2).reduced (1, 0));
    outMeter.setBounds (output.reduced (1, 0));

    auto mainArea = mainPanelBounds().reduced (8, 6);

    if (currentTab == ActiveTab::EQ)
    {
        const int colW = mainArea.getWidth() / 5;
        auto cFilt = mainArea.removeFromLeft (colW);
        auto cLf   = mainArea.removeFromLeft (colW);
        auto cLmf  = mainArea.removeFromLeft (colW);
        auto cHmf  = mainArea.removeFromLeft (colW);
        auto cHf   = mainArea;

        // Filtri: cutoff, sotto mini RES con valore e selettore 12/24
        auto filterBlock = [this, &cFilt] (RotaryControl& freq, RotaryControl& resonance, juce::TextButton& slope)
        {
            auto block = cFilt.removeFromTop (cFilt.getHeight() > 250 ? 199 : cFilt.getHeight());
            layoutKnob (*this, freq, block.removeFromTop (125).reduced (20, 1));
            auto row = block.reduced (6, 2);
            layoutKnob (*this, resonance, row.removeFromLeft (58).withSizeKeepingCentre (58, 70));
            resonance.valueLabel.setBounds (row.removeFromTop (row.getHeight() / 2).withSizeKeepingCentre (66, 18));
            resonance.slider.setBounds (resonance.slider.getBounds().withBottom (resonance.slider.getBottom() + 16));
            slope.setBounds (row.withSizeKeepingCentre (66, 24));
        };
        filterBlock (hpfCtrl, hpfResCtrl, hpfSlopeBtn);
        filterBlock (lpfCtrl, lpfResCtrl, lpfSlopeBtn);

        layoutKnob (*this, lfFreqCtrl, cLf.removeFromTop (135).reduced (10, 4));
        layoutKnob (*this, lfGainCtrl, cLf.removeFromTop (135).reduced (10, 4));
        lfBellBtn.setBounds (cLf.removeFromTop (34).reduced (22, 4));

        layoutKnob (*this, lmfFreqCtrl, cLmf.removeFromTop (125).reduced (10, 2));
        layoutKnob (*this, lmfGainCtrl, cLmf.removeFromTop (125).reduced (10, 2));
        layoutKnob (*this, lmfQCtrl,    cLmf.removeFromTop (125).reduced (10, 2));

        layoutKnob (*this, hmfFreqCtrl, cHmf.removeFromTop (125).reduced (10, 2));
        layoutKnob (*this, hmfGainCtrl, cHmf.removeFromTop (125).reduced (10, 2));
        layoutKnob (*this, hmfQCtrl,    cHmf.removeFromTop (125).reduced (10, 2));

        layoutKnob (*this, hfFreqCtrl, cHf.removeFromTop (135).reduced (10, 4));
        layoutKnob (*this, hfGainCtrl, cHf.removeFromTop (135).reduced (10, 4));
        hfBellBtn.setBounds (cHf.removeFromTop (34).reduced (22, 4));
    }
    else
    {
        auto top = mainArea.removeFromTop (40);
        auto grid = [this, &mainArea] (std::initializer_list<RotaryControl*> list, int columns, int rowHeight, int inset)
        {
            const int w = mainArea.getWidth() / columns;
            juce::Rectangle<int> row;
            int i = 0;
            for (auto* c : list)
            {
                if (i++ % columns == 0)
                    row = mainArea.removeFromTop (rowHeight);
                layoutKnob (*this, *c, row.removeFromLeft (w).reduced (inset, 3));
            }
        };

        if (currentTab == ActiveTab::StageA1)
        {
            a1EnableBtn.setBounds (top.removeFromLeft (130).reduced (4));
            grid ({ &a1Drive, &a1Asym, &a1Slew, &a1SlewBase, &a1Tol, &a1Timing, &a1Trim }, 4, 155, 24);
        }
        else if (currentTab == ActiveTab::StageA2)
        {
            a2EnableBtn.setBounds (top.removeFromLeft (130).reduced (4));
            a2ModelBox.setBounds  (top.removeFromLeft (140).reduced (4));
            a2MainsBox.setBounds  (top.removeFromLeft (140).reduced (4));
            grid ({ &a2Bump, &a2BumpHz, &a2BumpQ, &a2Sag, &a2SagDb, &a2Bias, &a2Hum,
                    &a2Tape, &a2Drive, &a2Glue, &a2Warm, &a2Space, &a2Xtalk, &a2Pinch,
                    &a2Move, &a2WowRate, &a2WowDepth, &a2FlutRate, &a2FlutDepth, &a2Drift, &a2Trim }, 7, 118, 5);
        }
        else
        {
            v76EnableBtn.setBounds   (top.removeFromLeft (130).reduced (4));
            v76AutoGainBtn.setBounds (top.removeFromLeft (130).reduced (4));
            v76LowCutBox.setBounds   (top.removeFromLeft (140).reduced (4));
            grid ({ &v76Drive, &v76InGain, &v76Asym, &v76Char, &v76Bias,
                    &v76Sag, &v76HfRes, &v76Nfb, &v76Hyst, &v76Out }, 5, 155, 14);
        }
    }

    setupOverlay.setBounds (getLocalBounds());
    auto modal = ui::SetupOverlay::modalFor (getLocalBounds()).reduced (48, 0);
    modal.removeFromTop (52);
    tuning432Btn.setBounds (modal.removeFromTop (44));
    modal.removeFromTop (16);
    auto row = modal.removeFromTop (32);
    osRealtimeBox.setBounds (row.removeFromRight (100));
    osRealtimeLabel.setBounds (row);
    modal.removeFromTop (10);
    row = modal.removeFromTop (32);
    osRenderBox.setBounds (row.removeFromRight (100));
    osRenderLabel.setBounds (row);
    modal.removeFromTop (20);
    closeSetupBtn.setBounds (modal.removeFromTop (34).withSizeKeepingCentre (120, 34));
}
