#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "dsp/AnalogStageA1.h"
#include "dsp/AnalogStageA2.h"
#include "dsp/V76TubeStage.h"
#include "dsp/ChromaticSSLEQ.h"

class PluginProcessor : public juce::AudioProcessor,
                        private juce::AudioProcessorValueTreeState::Listener,
                        private juce::AsyncUpdater
{
public:
    PluginProcessor();
    ~PluginProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter ("global_bypass"); }

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

private:
    // Riferimento di intonazione letto dai testi dei parametri (deve precedere apvts)
    const std::atomic<float>* tuningRaw = nullptr;

public:
    juce::AudioProcessorValueTreeState apvts;

    // Picchi d'ingresso e d'uscita letti dai meter della GUI
    std::atomic<float> inputPeakL { 0.0f }, inputPeakR { 0.0f };
    std::atomic<float> outputPeakL { 0.0f }, outputPeakR { 0.0f };
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout (const std::atomic<float>* const& tuning);

    // Helper per la GUI per mostrare il nome della nota e la frequenza in Hz
    static juce::String getMidiNoteName (int midiNote);

private:
    void syncParameters();
    void configureEngine (int newFactor);      // frequenza interna della catena (2x / 4x / 8x)
    int  wantedFactor() const;
    void processChunk (juce::AudioBuffer<float>&);
    void parameterChanged (const juce::String&, float) override;
    void handleAsyncUpdate() override;

    // Catena DSP fissa: In -> [OS: A1 -> ChromaticSSLEQ -> A2 -> V76] -> AutoTrim -> OutGain -> Bypass
    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 3> oversamplers;   // 2x, 4x, 8x
    AnalogStageA1       stageA1;
    dsp::ChromaticSSLEQ stageEQ;
    AnalogStageA2       stageA2;
    tube::V76Stereo     stageV76;

    using Delay = juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None>;
    Delay dryDelay { 1024 };    // dry allineato al wet (bypass e auto trim)
    Delay a2Comp   { 1024 };    // mantiene la latenza costante con A2 spento
    juce::AudioBuffer<float> dryBuffer, compBuffer;

    double hostRate = 48000.0;
    int maxBlock = 512;
    int factor = 0;
    std::atomic<int> pendingLatency { 0 };
    std::atomic<bool> tuningChanged { false };

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smOutputGain, smTrim, smBypass;
    double inPower = 0.0, outPower = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};
