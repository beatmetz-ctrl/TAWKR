#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include "TalkerCore.h"

//==============================================================================
// Talker-style LPC vocoder.
//   Main input : VOICE (put the plugin on the vocal track)
//   Carrier    : internal 6-voice saw synth (MIDI / on-screen keys) or the
//                optional sidechain input (any synth/guitar audio)
//==============================================================================
class TalkerAudioProcessor : public juce::AudioProcessor
{
public:
    TalkerAudioProcessor();
    ~TalkerAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "TalkerLPC"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.3; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboardState;   // on-screen keyboard
    std::atomic<float> meterLevel { 0.f }, meterVoiced { 0.f }, meterUnvoiced { 0.f }, meterCarrier { 0.f };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void handleMidi (const juce::MidiMessage& m);

    talker::Core core;
    talker::PolySaw saw;
    juce::SmoothedValue<float> outGain;

    std::atomic<float> *pMode = nullptr, *pSynth = nullptr, *pCons = nullptr,
                       *pFormant = nullptr, *pDrive = nullptr, *pOut = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TalkerAudioProcessor)
};
