#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
PluginProcessor::PluginProcessor()
    : AudioProcessor (BusesProperties()
                      .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    stageA1.setVoiceIndex (0);
}

PluginProcessor::~PluginProcessor() = default;

//==============================================================================
juce::String PluginProcessor::getMidiNoteName (int midiNote)
{
    static const char* noteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int note   = ((midiNote % 12) + 12) % 12;
    const int octave = (midiNote / 12) - 1;
    return juce::String (noteNames[note]) + juce::String (octave);
}

juce::AudioProcessorValueTreeState::ParameterLayout PluginProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // --- SETUP & MASTER ---
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "tuning_432", 1 }, "Tuning 432 Hz", false));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "out_gain", 1 }, "Output Volume",
        juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f));

    // --- EQ STILE SSL (CROMATICO C1..C8) ---
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "eq_bypass", 1 }, "EQ Bypass", false));

    // HPF (0 = Off, 1..37 = C1..C4)
    {
        juce::StringArray hpfChoices;
        hpfChoices.add ("Off");
        for (int m = dsp::ChromaticSSLEQ::kHpfMin; m <= dsp::ChromaticSSLEQ::kHpfMax; ++m)
            hpfChoices.add (getMidiNoteName (m));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { "hpf_step", 1 }, "HPF", hpfChoices, 0));
    }

    // LPF (0 = Off, 1..37 = C5..C8)
    {
        juce::StringArray lpfChoices;
        lpfChoices.add ("Off");
        for (int m = dsp::ChromaticSSLEQ::kLpfMin; m <= dsp::ChromaticSSLEQ::kLpfMax; ++m)
            lpfChoices.add (getMidiNoteName (m));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { "lpf_step", 1 }, "LPF", lpfChoices, 0));
    }

    // LF (C1..G3)
    {
        juce::StringArray lfChoices;
        for (int m = dsp::ChromaticSSLEQ::kLfMin; m <= dsp::ChromaticSSLEQ::kLfMax; ++m)
            lfChoices.add (getMidiNoteName (m));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { "lf_note", 1 }, "LF Freq", lfChoices, 12)); // C2
    }
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "lf_gain", 1 }, "LF Gain",
        juce::NormalisableRange<float> (-15.0f, 15.0f, 0.1f), 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "lf_bell", 1 }, "LF Bell", false));

    // LMF (G2..G5)
    {
        juce::StringArray lmfChoices;
        for (int m = dsp::ChromaticSSLEQ::kLmfMin; m <= dsp::ChromaticSSLEQ::kLmfMax; ++m)
            lmfChoices.add (getMidiNoteName (m));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { "lmf_note", 1 }, "LMF Freq", lmfChoices, 17)); // C4
    }
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "lmf_gain", 1 }, "LMF Gain",
        juce::NormalisableRange<float> (-15.0f, 15.0f, 0.1f), 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "lmf_q", 1 }, "LMF Q",
        juce::NormalisableRange<float> (0.4f, 4.0f, 0.01f, 0.6f), 1.0f));
    // HMF (G4..G7)
    {
        juce::StringArray hmfChoices;
        for (int m = dsp::ChromaticSSLEQ::kHmfMin; m <= dsp::ChromaticSSLEQ::kHmfMax; ++m)
            hmfChoices.add (getMidiNoteName (m));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { "hmf_note", 1 }, "HMF Freq", hmfChoices, 17)); // C6
    }
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "hmf_gain", 1 }, "HMF Gain",
        juce::NormalisableRange<float> (-15.0f, 15.0f, 0.1f), 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "hmf_q", 1 }, "HMF Q",
        juce::NormalisableRange<float> (0.4f, 4.0f, 0.01f, 0.6f), 1.0f));

    // HF (C5..C8)
    {
        juce::StringArray hfChoices;
        for (int m = dsp::ChromaticSSLEQ::kHfMin; m <= dsp::ChromaticSSLEQ::kHfMax; ++m)
            hfChoices.add (getMidiNoteName (m));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { "hf_note", 1 }, "HF Freq", hfChoices, 24)); // C7
    }
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "hf_gain", 1 }, "HF Gain",
        juce::NormalisableRange<float> (-15.0f, 15.0f, 0.1f), 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "hf_bell", 1 }, "HF Bell", false));

    // --- STADIO A1 (PRE) ---
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "a1_enable", 1 }, "A1 Enable", true));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "a1_drive", 1 }, "A1 Drive", 0.0f, 1.0f, 0.25f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "a1_asym", 1 }, "A1 Asymmetry", 0.0f, 1.0f, 0.35f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "a1_slew", 1 }, "A1 Slew", 0.0f, 1.0f, 0.30f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "a1_tol", 1 }, "A1 Tolerance", 0.0f, 1.0f, 0.30f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "a1_timing", 1 }, "A1 Timing", 0.0f, 1.0f, 0.20f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "a1_trim", 1 }, "A1 Trim dB", -12.0f, 12.0f, 0.0f));

    // --- STADIO A2 (MASTER / TAPE / CONSOLE) ---
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "a2_enable", 1 }, "A2 Enable", true));
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "a2_model", 1 }, "A2 Model", juce::StringArray { "Tape", "Vinyl", "Console" }, 2));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "a2_bump", 1 }, "A2 Head Bump", 0.0f, 1.0f, 0.25f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "a2_sag", 1 }, "A2 Sag", 0.0f, 1.0f, 0.25f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "a2_tape", 1 }, "A2 Saturation", 0.0f, 1.0f, 0.30f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "a2_warm", 1 }, "A2 Warmth", 0.0f, 1.0f, 0.20f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "a2_move", 1 }, "A2 Wow/Flutter", 0.0f, 1.0f, 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "a2_space", 1 }, "A2 Crosstalk", 0.0f, 1.0f, 0.25f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "a2_trim", 1 }, "A2 Out Trim dB", -12.0f, 12.0f, 0.0f));

    // --- STADIO V76 (TUBE) ---
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "v76_enable", 1 }, "V76 Enable", true));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "v76_drive", 1 }, "V76 Drive", 0.0f, 1.0f, 0.30f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "v76_in_gain", 1 }, "V76 Input dB", -12.0f, 24.0f, 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "v76_asym", 1 }, "V76 Asymmetry", 0.0f, 1.0f, 0.50f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "v76_char", 1 }, "V76 Character", 0.0f, 1.0f, 0.50f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "v76_sag", 1 }, "V76 Sag", 0.0f, 1.0f, 0.40f));
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "v76_lowcut", 1 }, "V76 Low Cut", juce::StringArray { "Off", "80 Hz", "300 Hz" }, 0));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "v76_hf_res", 1 }, "V76 HF Res", 0.0f, 1.0f, 0.40f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "v76_nfb", 1 }, "V76 Feedback", 0.0f, 1.0f, 0.50f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "v76_hyst", 1 }, "V76 Hysteresis", 0.0f, 1.0f, 0.50f));
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "v76_autogain", 1 }, "V76 AutoGain", true));

    return { params.begin(), params.end() };
}
//==============================================================================
const juce::String PluginProcessor::getName() const { return JucePlugin_Name; }
bool PluginProcessor::acceptsMidi() const { return false; }
bool PluginProcessor::producesMidi() const { return false; }
bool PluginProcessor::isMidiEffect() const { return false; }
double PluginProcessor::getTailLengthSeconds() const { return 0.05; }
int PluginProcessor::getNumPrograms() { return 1; }
int PluginProcessor::getCurrentProgram() { return 0; }
void PluginProcessor::setCurrentProgram (int) {}
const juce::String PluginProcessor::getProgramName (int) { return "Default"; }
void PluginProcessor::changeProgramName (int, const juce::String&) {}

//==============================================================================
void PluginProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    oversamplingA1.initProcessing (static_cast<size_t> (samplesPerBlock));
    oversamplingA1.reset();

    stageA1.prepare (sampleRate * 2.0, samplesPerBlock * 2);
    stageEQ.prepare (sampleRate);
    stageA2.prepare (sampleRate, samplesPerBlock);
    stageV76.prepare (sampleRate);

    smOutputGain.reset (sampleRate, 0.015);
    smOutputGain.setCurrentAndTargetValue (1.0f);

    const int osA1Latency = static_cast<int> (std::lround (oversamplingA1.getLatencyInSamples()));
    const int osA2Latency = static_cast<int> (std::lround (stageA2.getOversamplingLatency()));
    const int a2WowLatency = stageA2.getLatencySamplesScaled();
    setLatencySamples (osA1Latency + osA2Latency + a2WowLatency);
}

void PluginProcessor::releaseResources()
{
    oversamplingA1.reset();
    stageA1.reset();
    stageEQ.reset();
    stageA2.reset();
    stageV76.reset();
}

bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainOutputChannelSet() == layouts.getMainInputChannelSet();
}

void PluginProcessor::syncParameters()
{
    const bool t432 = apvts.getRawParameterValue ("tuning_432")->load() > 0.5f;

    // 1. EQ
    dsp::ChromaticSSLEQ::Params eqP;
    eqP.bypass     = apvts.getRawParameterValue ("eq_bypass")->load() > 0.5f;
    eqP.tuning432  = t432;
    eqP.hpfStep    = static_cast<int> (apvts.getRawParameterValue ("hpf_step")->load());
    eqP.lpfStep    = static_cast<int> (apvts.getRawParameterValue ("lpf_step")->load());
    eqP.lfNoteIdx  = static_cast<int> (apvts.getRawParameterValue ("lf_note")->load());
    eqP.lfGainDb   = apvts.getRawParameterValue ("lf_gain")->load();
    eqP.lfBell     = apvts.getRawParameterValue ("lf_bell")->load() > 0.5f;
    eqP.lmfNoteIdx = static_cast<int> (apvts.getRawParameterValue ("lmf_note")->load());
    eqP.lmfGainDb  = apvts.getRawParameterValue ("lmf_gain")->load();
    eqP.lmfQ       = apvts.getRawParameterValue ("lmf_q")->load();
    eqP.hmfNoteIdx = static_cast<int> (apvts.getRawParameterValue ("hmf_note")->load());
    eqP.hmfGainDb  = apvts.getRawParameterValue ("hmf_gain")->load();
    eqP.hmfQ       = apvts.getRawParameterValue ("hmf_q")->load();
    eqP.hfNoteIdx  = static_cast<int> (apvts.getRawParameterValue ("hf_note")->load());
    eqP.hfGainDb   = apvts.getRawParameterValue ("hf_gain")->load();
    eqP.hfBell     = apvts.getRawParameterValue ("hf_bell")->load() > 0.5f;
    stageEQ.setParams (eqP);

    // 2. Stadio A1
    AnalogStageA1::Params a1P;
    a1P.enable      = apvts.getRawParameterValue ("a1_enable")->load() > 0.5f;
    a1P.drive       = apvts.getRawParameterValue ("a1_drive")->load();
    a1P.asym        = apvts.getRawParameterValue ("a1_asym")->load();
    a1P.slew        = apvts.getRawParameterValue ("a1_slew")->load();
    a1P.tolerance   = apvts.getRawParameterValue ("a1_tol")->load();
    a1P.timing      = apvts.getRawParameterValue ("a1_timing")->load();
    a1P.driveTrimDb = apvts.getRawParameterValue ("a1_trim")->load();
    stageA1.setParams (a1P);

    // 3. Stadio A2
    AnalogStageA2::Params a2P;
    a2P.enable    = apvts.getRawParameterValue ("a2_enable")->load() > 0.5f;
    a2P.model     = static_cast<int> (apvts.getRawParameterValue ("a2_model")->load());
    a2P.bump      = apvts.getRawParameterValue ("a2_bump")->load();
    a2P.sag       = apvts.getRawParameterValue ("a2_sag")->load();
    a2P.tape      = apvts.getRawParameterValue ("a2_tape")->load();
    a2P.warm      = apvts.getRawParameterValue ("a2_warm")->load();
    a2P.move      = apvts.getRawParameterValue ("a2_move")->load();
    a2P.space     = apvts.getRawParameterValue ("a2_space")->load();
    a2P.outTrimDb = apvts.getRawParameterValue ("a2_trim")->load();
    stageA2.setParams (a2P);

    // 4. Stadio V76
    const bool v76On = apvts.getRawParameterValue ("v76_enable")->load() > 0.5f;
    stageV76.setBypass (! v76On);
    stageV76.setParameters (
        apvts.getRawParameterValue ("v76_drive")->load(),
        apvts.getRawParameterValue ("v76_in_gain")->load());
    stageV76.setAsymmetry (apvts.getRawParameterValue ("v76_asym")->load());
    stageV76.setCharacter (apvts.getRawParameterValue ("v76_char")->load());
    stageV76.setSagAmount (apvts.getRawParameterValue ("v76_sag")->load());
    stageV76.setLowCut (static_cast<int> (apvts.getRawParameterValue ("v76_lowcut")->load()));
    stageV76.setHFResonance (apvts.getRawParameterValue ("v76_hf_res")->load());
    stageV76.setFeedbackAmount (apvts.getRawParameterValue ("v76_nfb")->load());
    stageV76.setHysteresis (apvts.getRawParameterValue ("v76_hyst")->load());
    stageV76.setAutoGain (apvts.getRawParameterValue ("v76_autogain")->load() > 0.5f);

    // 5. Volume finale
    const float outDb = apvts.getRawParameterValue ("out_gain")->load();
    smOutputGain.setTargetValue (juce::Decibels::decibelsToGain (outDb));
}

void PluginProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused (midiMessages);
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || buffer.getNumChannels() < 2)
        return;

    syncParameters();

    // --- 1. STADIO A1 (con Oversampling 2x) ---
    juce::dsp::AudioBlock<float> block (buffer);
    auto osBlock = oversamplingA1.processSamplesUp (block);
    stageA1.process (osBlock.getChannelPointer (0),
                     osBlock.getChannelPointer (1),
                     static_cast<int> (osBlock.getNumSamples()));
    oversamplingA1.processSamplesDown (block);

    float* left  = buffer.getWritePointer (0);
    float* right = buffer.getWritePointer (1);

    // --- 2. EQ CROMATICO STILE SSL ---
    stageEQ.process (left, right, numSamples);

    // --- 3. STADIO A2 ---
    stageA2.process (left, right, numSamples);

    // --- 4. STADIO VALVOLARE V76 ---
    stageV76.process (left, right, numSamples);

    // --- 5. VOLUME FINALE ---
    for (int i = 0; i < numSamples; ++i)
    {
        const float g = smOutputGain.getNextValue();
        left[i]  *= g;
        right[i] *= g;
    }

    outputPeakL.store (juce::jmax (outputPeakL.load(), buffer.getMagnitude (0, 0, numSamples)));
    outputPeakR.store (juce::jmax (outputPeakR.load(), buffer.getMagnitude (1, 0, numSamples)));
}

//==============================================================================
bool PluginProcessor::hasEditor() const { return true; }
juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor (*this); }

//==============================================================================
void PluginProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void PluginProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xmlState));
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PluginProcessor();
}
