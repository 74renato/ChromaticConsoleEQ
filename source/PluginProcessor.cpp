#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
PluginProcessor::PluginProcessor()
    : AudioProcessor (BusesProperties()
                      .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout (tuningRaw))
{
    tuningRaw = apvts.getRawParameterValue ("tuning_432");
    apvts.addParameterListener ("tuning_432", this);
    stageA1.setVoiceIndex (0);
}

PluginProcessor::~PluginProcessor()
{
    apvts.removeParameterListener ("tuning_432", this);
    cancelPendingUpdate();
}

//==============================================================================
juce::String PluginProcessor::getMidiNoteName (int midiNote)
{
    static const char* noteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int note   = ((midiNote % 12) + 12) % 12;
    const int octave = (midiNote / 12) - 1;
    return juce::String (noteNames[note]) + juce::String (octave);
}

enum class Unit { dB, percent, hz, plain };

static std::unique_ptr<juce::AudioParameterFloat> floatParam (const char* id, const char* name,
                                                             juce::NormalisableRange<float> range, float def, Unit unit)
{
    auto attr = juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction ([unit] (float v, int) -> juce::String
        {
            switch (unit)
            {
                case Unit::dB:      return juce::String (v, 1) + " dB";
                case Unit::percent: return juce::String (juce::roundToInt (v * 100.0f)) + " %";
                case Unit::hz:      return juce::String (v, 1) + " Hz";
                case Unit::plain:   break;
            }
            return juce::String (v, 2);
        })
        .withValueFromStringFunction ([unit] (const juce::String& text)
        {
            const float v = text.trim().replaceCharacter (',', '.').getFloatValue();
            return unit == Unit::percent ? v / 100.0f : v;
        });
    return std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, range, def, attr);
}

// Testo dei parametri a step, es. "C#4 (277.2 Hz)" (automazione DAW e controller)
static juce::AudioParameterChoiceAttributes noteText (const std::atomic<float>* const& tuning, int minMidi, bool hasOff)
{
    auto text = [&tuning, minMidi, hasOff] (int index) -> juce::String
    {
        if (hasOff && index <= 0)
            return "Off";
        const int midi = minMidi + index - (hasOff ? 1 : 0);
        const bool is432 = tuning != nullptr && tuning->load() > 0.5f;
        return PluginProcessor::getMidiNoteName (midi) + " ("
             + juce::String (dsp::ChromaticSSLEQ::midiToFreq (midi, is432), 1) + " Hz)";
    };

    return juce::AudioParameterChoiceAttributes()
        .withStringFromValueFunction ([text] (int index, int) { return text (index); })
        .withValueFromStringFunction ([&tuning, minMidi, hasOff] (const juce::String& s)
        {
            const auto token = s.trim().replaceCharacter (',', '.').upToFirstOccurrenceOf (" ", false, false);
            const int offset = hasOff ? 1 : 0;
            if (hasOff && token.equalsIgnoreCase ("Off"))
                return 0;
            for (int m = 0; m < 128; ++m)
                if (PluginProcessor::getMidiNoteName (m).equalsIgnoreCase (token))
                    return juce::jmax (0, m - minMidi + offset);

            double hz = token.getDoubleValue();                 // numero = frequenza in Hz (anche "2k")
            if (token.containsIgnoreCase ("k"))
                hz *= 1000.0;
            if (hz <= 0.0)
                return 0;
            const double ref = tuning != nullptr && tuning->load() > 0.5f ? 432.0 : 440.0;
            const int midi = juce::roundToInt (69.0 + 12.0 * std::log2 (hz / ref));
            return juce::jmax (0, midi - minMidi + offset);
        });
}

juce::AudioProcessorValueTreeState::ParameterLayout PluginProcessor::createParameterLayout (const std::atomic<float>* const& tuning)
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // --- SETUP & MASTER ---
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "tuning_432", 1 }, "Tuning 432 Hz", false));
    params.push_back (floatParam ("out_gain", "Output Volume",
        juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, Unit::dB));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "global_bypass", 1 }, "Bypass", false));
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "auto_trim", 1 }, "Auto Trim", false));
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "os_realtime", 1 }, "Oversampling Realtime", juce::StringArray { "2x", "4x" }, 0,
        juce::AudioParameterChoiceAttributes().withAutomatable (false)));
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "os_render", 1 }, "Oversampling Render", juce::StringArray { "2x", "4x", "8x" }, 1,
        juce::AudioParameterChoiceAttributes().withAutomatable (false)));

    // --- EQ STILE SSL (CROMATICO C1..C8) ---
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "eq_bypass", 1 }, "EQ Bypass", false));

    // HPF / LPF continui, scala logaritmica 20 Hz .. 20 kHz
    auto filterParams = [&params] (const juce::String& prefix, const juce::String& name, bool highPass)
    {
        juce::NormalisableRange<float> range (20.0f, 20000.0f,
            [] (float lo, float hi, float x) { return lo * std::pow (hi / lo, x); },
            [] (float lo, float hi, float v) { return juce::jlimit (0.0f, 1.0f, std::log (v / lo) / std::log (hi / lo)); });

        auto text = juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction ([highPass] (float v, int) -> juce::String
            {
                if (highPass ? v <= 20.1f : v >= 19900.0f)
                    return "Off";
                return v >= 1000.0f ? juce::String (v / 1000.0f, 2) + " kHz" : juce::String (v, 1) + " Hz";
            })
            .withValueFromStringFunction ([highPass] (const juce::String& s)
            {
                const auto t = s.trim().replaceCharacter (',', '.');
                if (t.equalsIgnoreCase ("Off"))
                    return highPass ? 20.0f : 20000.0f;
                const float v = t.getFloatValue() * (t.containsIgnoreCase ("k") ? 1000.0f : 1.0f);
                return juce::jlimit (20.0f, 20000.0f, v);
            });

        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { prefix + "_freq", 1 }, name, range, highPass ? 20.0f : 20000.0f, text));
        params.push_back (floatParam ((prefix + "_res").toRawUTF8(), (name + " Resonance").toRawUTF8(),
            juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, Unit::percent));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { prefix + "_slope", 1 }, name + " Slope",
            juce::StringArray { "12 dB/oct", "24 dB/oct" }, highPass ? 1 : 0));
    };
    filterParams ("hpf", "HPF", true);
    filterParams ("lpf", "LPF", false);

    // LF (C1..G3)
    {
        juce::StringArray lfChoices;
        for (int m = dsp::ChromaticSSLEQ::kLfMin; m <= dsp::ChromaticSSLEQ::kLfMax; ++m)
            lfChoices.add (getMidiNoteName (m));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { "lf_note", 1 }, "LF Freq", lfChoices, 12, noteText (tuning, dsp::ChromaticSSLEQ::kLfMin, false))); // C2
    }
    params.push_back (floatParam ("lf_gain", "LF Gain",
        juce::NormalisableRange<float> (-15.0f, 15.0f, 0.1f), 0.0f, Unit::dB));
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "lf_bell", 1 }, "LF Bell", false));

    // LMF (G2..G5)
    {
        juce::StringArray lmfChoices;
        for (int m = dsp::ChromaticSSLEQ::kLmfMin; m <= dsp::ChromaticSSLEQ::kLmfMax; ++m)
            lmfChoices.add (getMidiNoteName (m));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { "lmf_note", 1 }, "LMF Freq", lmfChoices, 17, noteText (tuning, dsp::ChromaticSSLEQ::kLmfMin, false))); // C4
    }
    params.push_back (floatParam ("lmf_gain", "LMF Gain",
        juce::NormalisableRange<float> (-15.0f, 15.0f, 0.1f), 0.0f, Unit::dB));
    params.push_back (floatParam ("lmf_q", "LMF Q",
        juce::NormalisableRange<float> (0.4f, 4.0f, 0.01f, 0.6f), 1.0f, Unit::plain));
    // HMF (G4..G7)
    {
        juce::StringArray hmfChoices;
        for (int m = dsp::ChromaticSSLEQ::kHmfMin; m <= dsp::ChromaticSSLEQ::kHmfMax; ++m)
            hmfChoices.add (getMidiNoteName (m));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { "hmf_note", 1 }, "HMF Freq", hmfChoices, 17, noteText (tuning, dsp::ChromaticSSLEQ::kHmfMin, false))); // C6
    }
    params.push_back (floatParam ("hmf_gain", "HMF Gain",
        juce::NormalisableRange<float> (-15.0f, 15.0f, 0.1f), 0.0f, Unit::dB));
    params.push_back (floatParam ("hmf_q", "HMF Q",
        juce::NormalisableRange<float> (0.4f, 4.0f, 0.01f, 0.6f), 1.0f, Unit::plain));

    // HF (C5..C8)
    {
        juce::StringArray hfChoices;
        for (int m = dsp::ChromaticSSLEQ::kHfMin; m <= dsp::ChromaticSSLEQ::kHfMax; ++m)
            hfChoices.add (getMidiNoteName (m));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { "hf_note", 1 }, "HF Freq", hfChoices, 24, noteText (tuning, dsp::ChromaticSSLEQ::kHfMin, false))); // C7
    }
    params.push_back (floatParam ("hf_gain", "HF Gain",
        juce::NormalisableRange<float> (-15.0f, 15.0f, 0.1f), 0.0f, Unit::dB));
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "hf_bell", 1 }, "HF Bell", false));

    // --- STADIO A1 (PRE) ---
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "a1_enable", 1 }, "A1 Enable", true));
    params.push_back (floatParam ("a1_drive", "A1 Drive",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.25f, Unit::percent));
    params.push_back (floatParam ("a1_asym", "A1 Asymmetry",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.35f, Unit::percent));
    params.push_back (floatParam ("a1_slew", "A1 Slew",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.30f, Unit::percent));
    params.push_back (floatParam ("a1_tol", "A1 Tolerance",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.30f, Unit::percent));
    params.push_back (floatParam ("a1_timing", "A1 Timing",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.20f, Unit::percent));
    params.push_back (floatParam ("a1_trim", "A1 Trim dB",
        juce::NormalisableRange<float> (-12.0f, 12.0f), 0.0f, Unit::dB));

    params.push_back (floatParam ("a1_slew_base", "A1 Slew Base", juce::NormalisableRange<float> (0.02f, 1.0f), 0.25f, Unit::plain));

    // --- STADIO A2 (MASTER / TAPE / CONSOLE) ---
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "a2_enable", 1 }, "A2 Enable", true));
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "a2_model", 1 }, "A2 Model", juce::StringArray { "Tape", "Vinyl", "Console" }, 2));
    params.push_back (floatParam ("a2_bump", "A2 Head Bump",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.25f, Unit::percent));
    params.push_back (floatParam ("a2_sag", "A2 Sag",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.25f, Unit::percent));
    params.push_back (floatParam ("a2_tape", "A2 Saturation",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.30f, Unit::percent));
    params.push_back (floatParam ("a2_warm", "A2 Warmth",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.20f, Unit::percent));
    params.push_back (floatParam ("a2_move", "A2 Wow/Flutter",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, Unit::percent));
    params.push_back (floatParam ("a2_space", "A2 Space",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.25f, Unit::percent));
    params.push_back (floatParam ("a2_trim", "A2 Out Trim dB",
        juce::NormalisableRange<float> (-12.0f, 12.0f), 0.0f, Unit::dB));

    params.push_back (floatParam ("a2_bump_hz", "A2 Bump Freq", juce::NormalisableRange<float> (50.0f, 120.0f), 80.0f, Unit::hz));
    params.push_back (floatParam ("a2_bump_q", "A2 Bump Q", juce::NormalisableRange<float> (0.3f, 3.0f), 0.9f, Unit::plain));
    params.push_back (floatParam ("a2_sag_db", "A2 Sag Depth", juce::NormalisableRange<float> (0.0f, 6.0f), 1.5f, Unit::dB));
    params.push_back (floatParam ("a2_bias", "A2 Bias", juce::NormalisableRange<float> (0.0f, 0.5f), 0.15f, Unit::plain));
    params.push_back (floatParam ("a2_hum", "A2 Hum", juce::NormalisableRange<float> (0.0f, 1.0f), 0.3f, Unit::percent));
    params.push_back (floatParam ("a2_drive", "A2 Drive", juce::NormalisableRange<float> (-12.0f, 12.0f), 0.0f, Unit::dB));
    params.push_back (floatParam ("a2_glue", "A2 Glue", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f, Unit::percent));
    params.push_back (floatParam ("a2_wow_rate", "A2 Wow Rate", juce::NormalisableRange<float> (0.1f, 4.0f), 0.6f, Unit::hz));
    params.push_back (floatParam ("a2_wow_depth", "A2 Wow Depth", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f, Unit::percent));
    params.push_back (floatParam ("a2_flut_rate", "A2 Flutter Rate", juce::NormalisableRange<float> (3.0f, 20.0f), 9.0f, Unit::hz));
    params.push_back (floatParam ("a2_flut_depth", "A2 Flutter Depth", juce::NormalisableRange<float> (0.0f, 1.0f), 0.4f, Unit::percent));
    params.push_back (floatParam ("a2_drift", "A2 Drift", juce::NormalisableRange<float> (0.0f, 1.0f), 0.3f, Unit::percent));
    params.push_back (floatParam ("a2_xtalk", "A2 Xtalk Level", juce::NormalisableRange<float> (0.0f, 1.0f), 0.4f, Unit::percent));
    params.push_back (floatParam ("a2_pinch", "A2 Pinch", juce::NormalisableRange<float> (0.0f, 1.0f), 0.4f, Unit::percent));
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "a2_mains", 1 }, "A2 Mains", juce::StringArray { "50 Hz", "60 Hz" }, 0));

    // --- STADIO V76 (TUBE) ---
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "v76_enable", 1 }, "V76 Enable", true));
    params.push_back (floatParam ("v76_drive", "V76 Drive",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.30f, Unit::percent));
    params.push_back (floatParam ("v76_in_gain", "V76 Input dB",
        juce::NormalisableRange<float> (-12.0f, 24.0f), 0.0f, Unit::dB));
    params.push_back (floatParam ("v76_asym", "V76 Asymmetry",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.50f, Unit::percent));
    params.push_back (floatParam ("v76_char", "V76 Character",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.50f, Unit::percent));
    params.push_back (floatParam ("v76_sag", "V76 Sag",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.40f, Unit::percent));
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "v76_lowcut", 1 }, "V76 Low Cut", juce::StringArray { "Off", "80 Hz", "300 Hz" }, 0));
    params.push_back (floatParam ("v76_hf_res", "V76 HF Res",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.40f, Unit::percent));
    params.push_back (floatParam ("v76_nfb", "V76 Feedback",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.50f, Unit::percent));
    params.push_back (floatParam ("v76_hyst", "V76 Hysteresis",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.50f, Unit::percent));
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "v76_autogain", 1 }, "V76 AutoGain", true));

    params.push_back (floatParam ("v76_bias", "V76 Bias", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f, Unit::percent));
    params.push_back (floatParam ("v76_out", "V76 Output", juce::NormalisableRange<float> (-24.0f, 24.0f), 0.0f, Unit::dB));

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
    hostRate = sampleRate;
    maxBlock = juce::jmax (64, samplesPerBlock);

    // Tutti gli oversampler allocati qui: il cambio di fattore non alloca nel thread audio
    for (size_t i = 0; i < oversamplers.size(); ++i)
    {
        oversamplers[i] = std::make_unique<juce::dsp::Oversampling<float>> (
            2, i + 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
        oversamplers[i]->initProcessing (static_cast<size_t> (maxBlock));
    }

    dryDelay.prepare ({ sampleRate, (juce::uint32) maxBlock, 2 });
    a2Comp.prepare ({ sampleRate * 8.0, (juce::uint32) maxBlock * 8, 2 });
    dryBuffer.setSize (2, maxBlock);
    compBuffer.setSize (2, maxBlock * 8);

    smOutputGain.reset (sampleRate, 0.015);
    smOutputGain.setCurrentAndTargetValue (1.0f);
    smTrim.reset (sampleRate, 0.05);
    smTrim.setCurrentAndTargetValue (1.0f);
    smBypass.reset (sampleRate, 0.02);
    smBypass.setCurrentAndTargetValue (apvts.getRawParameterValue ("global_bypass")->load() > 0.5f ? 1.0f : 0.0f);
    inPower = outPower = 0.0;

    factor = 0;
    syncParameters();
    configureEngine (wantedFactor());
    setLatencySamples (pendingLatency.load());
}

int PluginProcessor::wantedFactor() const
{
    const char* id = isNonRealtime() ? "os_render" : "os_realtime";
    return 2 << static_cast<int> (apvts.getRawParameterValue (id)->load());
}

void PluginProcessor::configureEngine (int newFactor)
{
    factor = newFactor;
    const double rate = hostRate * factor;
    auto& os = *oversamplers[factor == 8 ? 2u : (factor == 4 ? 1u : 0u)];
    os.reset();

    stageA1.setRateScale (factor);
    syncParameters();                       // aggiorna lo slew di A1 per il nuovo rate
    stageA1.prepare (rate, maxBlock * factor);
    stageEQ.prepare (rate);
    stageA2.setRateScale (factor);          // A2 non sovracampiona una seconda volta
    stageA2.prepare (hostRate * factor, maxBlock * 8);
    stageV76.prepare (rate);

    a2Comp.reset();
    a2Comp.setDelay (static_cast<float> (stageA2.getLatencySamplesScaled()));

    const int latency = static_cast<int> (std::lround (os.getLatencyInSamples())) + AnalogStageA2::getLatencySamples();
    dryDelay.reset();
    dryDelay.setDelay (static_cast<float> (latency));
    pendingLatency = latency;
}

void PluginProcessor::parameterChanged (const juce::String&, float)
{
    tuningChanged = true;
    triggerAsyncUpdate();
}

void PluginProcessor::handleAsyncUpdate()
{
    setLatencySamples (pendingLatency.load());
    if (tuningChanged.exchange (false))
        updateHostDisplay (ChangeDetails().withParameterInfoChanged (true));
}

void PluginProcessor::releaseResources()
{
    for (auto& os : oversamplers)
        if (os != nullptr)
            os->reset();
    dryDelay.reset();
    a2Comp.reset();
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
    eqP.hpfHz      = apvts.getRawParameterValue ("hpf_freq")->load();
    eqP.lpfHz      = apvts.getRawParameterValue ("lpf_freq")->load();
    eqP.hpfRes     = apvts.getRawParameterValue ("hpf_res")->load();
    eqP.lpfRes     = apvts.getRawParameterValue ("lpf_res")->load();
    eqP.hpfSteep   = apvts.getRawParameterValue ("hpf_slope")->load() > 0.5f;
    eqP.lpfSteep   = apvts.getRawParameterValue ("lpf_slope")->load() > 0.5f;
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
    // Lo slew e' definito per campione a 2x: riscalato per suonare uguale a ogni fattore
    a1P.slewBase    = apvts.getRawParameterValue ("a1_slew_base")->load() * 2.0f / static_cast<float> (juce::jmax (2, factor));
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
    a2P.bumpHz       = apvts.getRawParameterValue ("a2_bump_hz")->load();
    a2P.bumpQ        = apvts.getRawParameterValue ("a2_bump_q")->load();
    a2P.sagDb        = apvts.getRawParameterValue ("a2_sag_db")->load();
    a2P.bias         = apvts.getRawParameterValue ("a2_bias")->load();
    a2P.hum          = apvts.getRawParameterValue ("a2_hum")->load();
    a2P.driveTrimDb  = apvts.getRawParameterValue ("a2_drive")->load();
    a2P.glue         = apvts.getRawParameterValue ("a2_glue")->load();
    a2P.wowRate      = apvts.getRawParameterValue ("a2_wow_rate")->load();
    a2P.wowDepth     = apvts.getRawParameterValue ("a2_wow_depth")->load();
    a2P.flutterRate  = apvts.getRawParameterValue ("a2_flut_rate")->load();
    a2P.flutterDepth = apvts.getRawParameterValue ("a2_flut_depth")->load();
    a2P.drift        = apvts.getRawParameterValue ("a2_drift")->load();
    a2P.crosstalk    = apvts.getRawParameterValue ("a2_xtalk")->load();
    a2P.pinch        = apvts.getRawParameterValue ("a2_pinch")->load();
    a2P.humHz        = apvts.getRawParameterValue ("a2_mains")->load() > 0.5f ? 60.0f : 50.0f;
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
    stageV76.setBiasTrim (apvts.getRawParameterValue ("v76_bias")->load());
    stageV76.setOutputGainDb (apvts.getRawParameterValue ("v76_out")->load());
    stageV76.setAutoGain (apvts.getRawParameterValue ("v76_autogain")->load() > 0.5f);

    // 5. Volume finale
    const float outDb = apvts.getRawParameterValue ("out_gain")->load();
    smOutputGain.setTargetValue (juce::Decibels::decibelsToGain (outDb));
}

void PluginProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused (midiMessages);
    juce::ScopedNoDenormals noDenormals;

    const int total = buffer.getNumSamples();
    if (total <= 0 || buffer.getNumChannels() < 2 || factor == 0)
        return;

    // Passaggio realtime/render o cambio nel SETUP, anche se l'host non richiama prepareToPlay
    if (const int wanted = wantedFactor(); wanted != factor)
    {
        configureEngine (wanted);
        if (isNonRealtime())
            setLatencySamples (pendingLatency.load());
        else
            triggerAsyncUpdate();
    }

    syncParameters();

    for (int start = 0; start < total; start += maxBlock)
    {
        juce::AudioBuffer<float> chunk (buffer.getArrayOfWritePointers(), 2, start,
                                        juce::jmin (maxBlock, total - start));
        processChunk (chunk);
    }
}

void PluginProcessor::processChunk (juce::AudioBuffer<float>& buffer)
{
    const int numSamples = buffer.getNumSamples();
    float* left  = buffer.getWritePointer (0);
    float* right = buffer.getWritePointer (1);

    auto meter = [numSamples, &buffer] (std::atomic<float>& l, std::atomic<float>& r)
    {
        l.store (juce::jmax (l.load(), buffer.getMagnitude (0, 0, numSamples)));
        r.store (juce::jmax (r.load(), buffer.getMagnitude (1, 0, numSamples)));
    };
    meter (inputPeakL, inputPeakR);

    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < numSamples; ++i)
        {
            dryDelay.pushSample (c, buffer.getSample (c, i));
            dryBuffer.setSample (c, i, dryDelay.popSample (c));
        }

    // --- CATENA SOVRACAMPIONATA ---
    auto& os = *oversamplers[factor == 8 ? 2u : (factor == 4 ? 1u : 0u)];
    juce::dsp::AudioBlock<float> block (buffer);
    auto up = os.processSamplesUp (block);
    float* l = up.getChannelPointer (0);
    float* r = up.getChannelPointer (1);
    const int n = static_cast<int> (up.getNumSamples());

    stageA1.process (l, r, n);
    stageEQ.process (l, r, n);

    float* chans[] = { l, r };
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i)
        {
            a2Comp.pushSample (c, chans[c][i]);
            compBuffer.setSample (c, i, a2Comp.popSample (c));
        }
    stageA2.process (l, r, n);
    if (apvts.getRawParameterValue ("a2_enable")->load() < 0.5f)
        for (int c = 0; c < 2; ++c)
            juce::FloatVectorOperations::copy (chans[c], compBuffer.getReadPointer (c), n);

    stageV76.process (l, r, n);
    os.processSamplesDown (block);

    // --- AUTO TRIM (RMS uscita = RMS ingresso), VOLUME FINALE, BYPASS ---
    const bool trimOn = apvts.getRawParameterValue ("auto_trim")->load() > 0.5f;
    smBypass.setTargetValue (apvts.getRawParameterValue ("global_bypass")->load() > 0.5f ? 1.0f : 0.0f);
    const double k = 1.0 - std::exp (-1.0 / (0.3 * hostRate));

    for (int i = 0; i < numSamples; ++i)
    {
        const float dl = dryBuffer.getSample (0, i), dr = dryBuffer.getSample (1, i);
        const double pIn  = 0.5 * (dl * dl + dr * dr);
        const double pOut = 0.5 * (left[i] * left[i] + right[i] * right[i]);

        // ferma sotto -60 dBFS e con HP/LP attivi, per non annullare lo sweep
        if (pIn > 1.0e-6 && ! stageEQ.filtersActive())
        {
            inPower  += k * (pIn - inPower);
            outPower += k * (pOut - outPower);
        }
        if ((i & 31) == 0)
        {
            float trim = 1.0f;
            if (trimOn && inPower > 1.0e-9 && outPower > 1.0e-9)
                trim = juce::jlimit (0.063f, 15.8f, static_cast<float> (std::sqrt (inPower / outPower)));
            smTrim.setTargetValue (trim);
        }

        const float g = smTrim.getNextValue() * smOutputGain.getNextValue();
        const float dryMix = smBypass.getNextValue();
        left[i]  = left[i]  * g * (1.0f - dryMix) + dl * dryMix;
        right[i] = right[i] * g * (1.0f - dryMix) + dr * dryMix;
    }

    meter (outputPeakL, outputPeakR);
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
