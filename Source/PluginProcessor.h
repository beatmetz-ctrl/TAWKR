#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <vector>
#include "TalkerCore.h"

//==============================================================================
// DigiTech Talker clone.
//   Main input  : VOICE (mic / vocal track)
//   Source      : internal synth (keys) or the optional sidechain input
//   Programs    : Nu Vo, Talk Box (both LPC; hidden voice compressor in the core)
//   Controls    : Voice, Source, Out, Drive, Sat, High (+ De-Ess ring) knobs; A = program cycle,
//                 B = bypass, SOURCE = synth/input, AUTO = de-esser auto, MONO = mono synth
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

    const juce::String getName() const override { return "TAWKR"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.3; }

    int getNumPrograms() override { return 2; }
    int getCurrentProgram() override { return (int) pProgram->load(); }
    void setCurrentProgram (int index) override
    {
        if (auto* p = apvts.getParameter ("program"))
            p->setValueNotifyingHost (p->convertTo0to1 ((float) index));
    }
    const juce::String getProgramName (int index) override
    {
        static const char* names[2] = { "Nu Vo", "Talk Box" };
        return names[index % 2];
    }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboardState;   // on-screen keyboard
    std::atomic<float> meterLevel { 0.f }, meterVoiced { 0.f }, meterUnvoiced { 0.f }, meterCarrier { 0.f }, meterDeEss { 0.f };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void handleMidi (const juce::MidiMessage& m);

    talker::Core core;
    talker::PolySaw saw;
    juce::SmoothedValue<float> outGain;

    std::atomic<float> *pProgram = nullptr, *pVoice = nullptr, *pSource = nullptr,
                       *pSynth = nullptr, *pBypass = nullptr, *pOut = nullptr,
                       *pDrive = nullptr, *pSat = nullptr, *pHigh = nullptr, *pDeEss = nullptr,
                       *pDeEssAuto = nullptr, *pMono = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TalkerAudioProcessor)
};
