#pragma once

#include "PluginProcessor.h"

//==============================================================================
// TLKR editor: dark hardware look, 16-band spectrum, pitch display, meters.
//==============================================================================
class TalkerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   private juce::Timer
{
public:
    explicit TalkerAudioProcessorEditor (TalkerAudioProcessor&);
    ~TalkerAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    TalkerAudioProcessor& proc;

    // mode buttons (radio behaviour; syncs the "mode" choice parameter)
    juce::TextButton modeBtns[3] { "TALKBOX", "NUVO", "VOCODER" };
    void syncModeButtons (int index);
    std::unique_ptr<juce::ParameterAttachment> modeAtt;

    // 16-bit hardware toggle
    juce::ToggleButton hwBtn { "16-BIT" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> hwAtt;

    // rotary knobs
    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };
    Knob knobs[10];

    // spectrum panel (reads the band envelope atomics directly)
    struct Spectrum : juce::Component
    {
        TalkerAudioProcessor& p;
        explicit Spectrum (TalkerAudioProcessor& q) : p (q) {}
        void paint (juce::Graphics& g) override;
    };
    Spectrum spectrum { proc };

    // meters + pitch read-out
    struct Meter : juce::Component
    {
        const std::atomic<float>& level;
        juce::Colour col;
        Meter (const std::atomic<float>& l, juce::Colour c) : level (l), col (c) {}
        void paint (juce::Graphics& g) override;
    };
    Meter voiceMeter { proc.voiceLevel, juce::Colour (0xff22d3ee) };
    Meter carrierMeter { proc.carrierLevel, juce::Colour (0xfffb923c) };

    juce::Label pitchLabel;

    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE (TalkerAudioProcessorEditor)
};
