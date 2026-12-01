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
//   Controls    : Voice, Source, Out, Drive, Sat, High (+ De-Ess ring) knobs; A = program cycle, B = bypass
//   Presets     : factory + user presets (XML in the user's AppData / Application Support)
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

    // ---- presets -------------------------------------------------------------
    struct Preset
    {
        juce::String name;
        bool user = false;
        float program = 0, voice = 0.7f, source = 0.7f, out = 0.f, drive = 0.3f, sat = 0.3f, high = 1.f, deess = 0.f, deessAuto = 0.f;
    };
    void refreshPresets();                              // rescans the user folder
    int  getNumPresets() const { return (int) presets.size(); }
    const Preset& getPreset (int i) const { return presets[(size_t) i]; }
    void loadPreset (int index);
    bool saveUserPreset (const juce::String& name);     // current knob settings -> file + list
    bool deleteUserPreset (int index);
    int  getCurrentPreset() const { return currentPreset; }   // -1 = edited / none
    juce::String getCurrentPresetName() const;
    void markEdited() { currentPreset = -1; }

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
                       *pDrive = nullptr, *pSat = nullptr, *pHigh = nullptr, *pDeEss = nullptr, *pDeEssAuto = nullptr;

    std::vector<Preset> presets;
    int currentPreset = 0;
    static juce::File presetDir();
    void setParam (const char* id, float value);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TalkerAudioProcessor)
};
