#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "dsp/AnalogStageA1.h"
#include "dsp/AnalogStageA2.h"
#include "dsp/V76TubeStage.h"
#include "dsp/ChromaticSSLEQ.h"

class PluginProcessor : public juce::AudioProcessor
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

    juce::AudioProcessorValueTreeState apvts;

    // Picchi d'uscita letti dal meter della GUI
    std::atomic<float> outputPeakL { 0.0f }, outputPeakR { 0.0f };
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Helper per la GUI per mostrare il nome della nota e la frequenza in Hz
    static juce::String getMidiNoteName (int midiNote);

private:
    void syncParameters();

    // Catena DSP fissa: In -> A1 (2x OS) -> ChromaticSSLEQ -> A2 -> V76 -> OutGain
    juce::dsp::Oversampling<float> oversamplingA1 { 2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true };
    AnalogStageA1       stageA1;
    dsp::ChromaticSSLEQ stageEQ;
    AnalogStageA2       stageA2;
    tube::V76Stereo     stageV76;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smOutputGain;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};
