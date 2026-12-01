#pragma once

#include "PluginProcessor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <cmath>
#include <memory>

// 70s studio-gear look: light wood faceplate + side boards (#ffffcc grain), graphite knobs,
// warm brown lettering, amber lamps. Buttons: brushed metal, red (#cc0000) when active.
class RetroLookAndFeel : public juce::LookAndFeel_V4
{
public:
    RetroLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider&) override;

    void drawToggleButton (juce::Graphics&, juce::ToggleButton&,
                           bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
};

class TalkerEditor : public juce::AudioProcessorEditor,
                     private juce::Timer
{
public:
    explicit TalkerEditor (TalkerAudioProcessor&);
    ~TalkerEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    TalkerAudioProcessor& proc;
    RetroLookAndFeel laf;

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;   // destroyed first
    };

    struct Switch
    {
        juce::ToggleButton button;   // tiny blank knurl: state = silver / #cc0000
        juce::Label label;           // caption lives UNDER the switch, not on it
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
    };

    std::array<Knob, 6> knobs;       // voice, source, out, drive, sat, high
    std::array<Switch, 4> switches;  // [0] bypass (B), [1] synth source, [2] mono, [3] chorus
    juce::MidiKeyboardComponent keyboard;

    juce::Rectangle<int> headerArea;
    int groove1 = 0;
    float lvl = 0.f, voiced = 0.f, unvoiced = 0.f, carr = 0.f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TalkerEditor)
};
