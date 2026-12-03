#pragma once

#include "PluginProcessor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <cmath>
#include <functional>
#include <memory>

// deal8-CI look (v0.8.3): walnut side planks + cream gradient face + orange/brown/mustard
// top bar, colourful deal8 knobs (per-knob accent caps), warm brown lettering, amber lamps.
// Buttons: brushed metal, red (#cc0000) when active.
class RetroLookAndFeel : public juce::LookAndFeel_V4
{
public:
    RetroLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider&) override;

    // v0.8.4: Readouts im deal8-Stil (gelb auf schwarz) - nur fuer die
    // Slider-Textboxes, eigene Labels bleiben warm-braun
    void drawLabel (juce::Graphics&, juce::Label&) override;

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

    // v0.9.1: unsichtbare Klick-Flaeche ueber dem TAWKR-Logo (Hand-Cursor) --
    // Klick = eingebettetes TAWKR-Sample einmal durch die Voice-Kette spielen
    // (Carrier-Test, siehe PluginProcessor.h).
    struct LogoButton : juce::Component
    {
        std::function<void()> onClick;
        LogoButton()
        {
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            setInterceptsMouseClicks (true, false);
        }
        void paint (juce::Graphics&) override {}
        void mouseDown (const juce::MouseEvent&) override { if (onClick) onClick(); }
    };

    LogoButton logo;

    std::array<Knob, 12> knobs;      // [0..5] voice, source, drive, sat, high, out (obere Reihe)
                                     // [6..11] release, glide, t.attack, t.sustain, vowel, chorus dry/wet (untere Reihe)
    float alignL = 0.f, alignR = 0.f;   // Ring-Aussenkanten der ersten/letzten Knob-Spalte (Logo/Meter buendig)
    std::array<Switch, 6> switches;  // [0] v bypass, [1] s bypass, [2] intern, [3] extern, [4] mono, [5] chorus
    juce::MidiKeyboardComponent keyboard;

    juce::Rectangle<int> headerArea;
    float lvl = 0.f, voiced = 0.f, unvoiced = 0.f, carr = 0.f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TalkerEditor)
};
