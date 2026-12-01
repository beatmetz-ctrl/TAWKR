#pragma once

#include "PluginProcessor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <cmath>
#include <memory>

// 70s studio-gear look: walnut cheeks, brushed metal faceplate, bakelite knobs, schwarzblau lettering, amber lamps.
class RetroLookAndFeel : public juce::LookAndFeel_V4
{
public:
    RetroLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider&) override;

    void drawToggleButton (juce::Graphics&, juce::ToggleButton&,
                           bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    // preset bar: small metal keys and an amber LCD for the preset name (button named "lcd")
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&,
                               bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&,
                         bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
};


// Knob with two controls: drag the knob for HIGH (how much dry top end is mixed in) or the
// outer ring for DE-ESS (how hard that dry top end is held down). Both show LED rings.
class DualKnob : public juce::Component
{
public:
    DualKnob (juce::AudioProcessorValueTreeState& apvts, const juce::String& innerId, const juce::String& outerId);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    // AUTO: the outer ring turns into a live gain-reduction display and cannot be dragged
    void setAuto (bool on, float reduction01) { if (on != autoMode || std::abs (reduction01 - reduction) > 0.01f) { autoMode = on; reduction = reduction01; repaint(); } }

private:
    int regionAt (juce::Point<int>) const;        // 1 = inner knob, 2 = outer ring
    juce::Rectangle<float> dialArea() const;

    juce::RangedAudioParameter* innerParam = nullptr;
    juce::RangedAudioParameter* outerParam = nullptr;
    juce::ParameterAttachment innerAtt, outerAtt;
    float inner = 0.f, outer = 0.f;               // 0..1
    int active = 0, hover = 0;
    bool autoMode = false;
    float reduction = 0.f;
    float dragStart = 0.f;
    int dragY0 = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DualKnob)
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
    void showPresetMenu();
    void askSavePreset();
    void stepPreset (int delta);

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
        juce::ToggleButton button;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
    };

    std::array<Knob, 5> knobs;       // voice, source, out, drive, sat
    std::unique_ptr<DualKnob> highKnob;   // inner knob = HIGH (dry top end), outer LED ring = DE-ESS
    juce::Label highLabel;
    juce::ToggleButton autoButton { "AUTO" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> autoAtt;
    std::array<Switch, 3> switches;  // [0] program cycle (A), [1] bypass (B), [2] synth source
    juce::TextButton prevBtn { "<" }, nextBtn { ">" },
                     saveBtn { "SAVE" }, nameBtn { "" };
    juce::MidiKeyboardComponent keyboard;

    juce::Rectangle<int> headerArea, presetArea;
    int groove1 = 0;
    float lvl = 0.f, voiced = 0.f, unvoiced = 0.f, carr = 0.f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TalkerEditor)
};
