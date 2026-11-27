#include "PluginEditor.h"
#include <cmath>

static const juce::Colour kBgDark { 0xff0d1117 };
static const juce::Colour kPanel  { 0xff161b22 };
static const juce::Colour kLine   { 0xff30363d };
static const juce::Colour kAccent { 0xfffb923c };
static const juce::Colour kCyan   { 0xff22d3ee };
static const juce::Colour kText   { 0xffe6edf3 };

static const char* kKnobIds[10]   = { "vuv", "order", "form", "noise", "gate",
                                      "sib", "drive", "dry", "width", "out" };
static const char* kKnobNames[10] = { "VOICING", "ORDER", "FORMANT", "BREATH", "GATE",
                                      "SIBILANCE", "SATURATION", "DRY", "WIDTH", "OUTPUT" };

//==============================================================================
TalkerAudioProcessorEditor::TalkerAudioProcessorEditor (TalkerAudioProcessor& p)
    : AudioProcessorEditor (p), proc (p)
{
    setResizable (false, false);

    for (int i = 0; i < 3; ++i)
    {
        addAndMakeVisible (modeBtns[i]);
        modeBtns[i].setClickingTogglesState (true);
        modeBtns[i].setRadioGroupId (1234);
        modeBtns[i].setColour (juce::TextButton::buttonColourId, kPanel);
        modeBtns[i].setColour (juce::TextButton::buttonOnColourId, kAccent.darker (0.4f));
        modeBtns[i].setColour (juce::TextButton::textColourOffId, kText);
        modeBtns[i].setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        modeBtns[i].setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    }

    addAndMakeVisible (hwBtn);
    hwBtn.setColour (juce::ToggleButton::textColourId, kText);
    hwBtn.setColour (juce::ToggleButton::tickColourId, kAccent);
    hwBtn.setColour (juce::ToggleButton::tickDisabledColourId, kLine);

    for (int i = 0; i < 10; ++i)
    {
        auto& k = knobs[i];
        addAndMakeVisible (k.slider);
        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f,
                                      juce::MathConstants<float>::pi * 2.75f, true);
        k.slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        k.slider.setColour (juce::Slider::rotarySliderFillColourId, kAccent);
        k.slider.setColour (juce::Slider::rotarySliderOutlineColourId, kLine);
        k.slider.setColour (juce::Slider::thumbColourId, kText);

        k.label.setText (kKnobNames[i], juce::dontSendNotification);
        k.label.setColour (juce::Label::textColourId, kText.withAlpha (0.7f));
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        addAndMakeVisible (k.label);
    }

    // mode buttons drive the "mode" choice parameter (0..1 normalised)
    const int numModes = 3;
    for (int i = 0; i < numModes; ++i)
    {
        modeBtns[i].onClick = [this, i]
        {
            if (auto* par = proc.apvts.getParameter ("mode"))
                par->setValueNotifyingHost ((float) i / (float) (numModes - 1));
        };
    }
    modeAtt = std::make_unique<juce::ParameterAttachment> (
        *proc.apvts.getParameter ("mode"),
        [this] (float v) { syncModeButtons (juce::roundToInt (v * 2.0f)); },
        proc.apvts.undoManager);
    syncModeButtons (juce::roundToInt (proc.apvts.getRawParameterValue ("mode")->load() * 2.0f));

    hwAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        proc.apvts, "hw", hwBtn);
    for (int i = 0; i < 10; ++i)
        knobs[i].att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            proc.apvts, kKnobIds[i], knobs[i].slider);

    addAndMakeVisible (spectrum);
    addAndMakeVisible (voiceMeter);
    addAndMakeVisible (carrierMeter);
    addAndMakeVisible (pitchLabel);
    pitchLabel.setColour (juce::Label::textColourId, kCyan);
    pitchLabel.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    pitchLabel.setJustificationType (juce::Justification::centred);

    setSize (760, 520);
    startTimerHz (30);
}

TalkerAudioProcessorEditor::~TalkerAudioProcessorEditor() {}

void TalkerAudioProcessorEditor::syncModeButtons (int index)
{
    for (int i = 0; i < 3; ++i)
        modeBtns[i].setToggleState (i == index, juce::dontSendNotification);
}

//==============================================================================
void TalkerAudioProcessorEditor::timerCallback()
{
    spectrum.repaint();
    voiceMeter.repaint();
    carrierMeter.repaint();

    const float hz = proc.pitchHz.load();
    pitchLabel.setText (hz > 0.f ? juce::String (hz, 1) + juce::CharPointer_UTF8 (" Hz")
                                 : juce::String ("--"),
                        juce::dontSendNotification);
}

//==============================================================================
void TalkerAudioProcessorEditor::Spectrum::paint (juce::Graphics& g)
{
    g.fillAll (kPanel);
    g.setColour (kLine);
    g.drawRect (getLocalBounds().toFloat(), 1.0f);

    const int n = TalkerAudioProcessor::kNumBands;
    const auto r = getLocalBounds().toFloat().reduced (6.0f, 8.0f);
    const float bw = r.getWidth() / (float) n;
    const float floorDb = -48.0f;

    for (int i = 0; i < n; ++i)
    {
        const float vb = juce::jlimit (0.0f, 4.0f, p.bandEnv[i].load());
        const float cb = juce::jlimit (0.0f, 4.0f, p.cBandEnv[i].load());
        const float vDb = 20.0f * std::log10 (juce::jmax (vb, 1e-4f));
        const float cDb = 20.0f * std::log10 (juce::jmax (cb, 1e-4f));

        const float vh = r.getHeight() * juce::jlimit (0.0f, 1.0f, (vDb - floorDb) / -floorDb);
        const float ch = r.getHeight() * juce::jlimit (0.0f, 1.0f, (cDb - floorDb) / -floorDb);

        const float x = r.getX() + (float) i * bw;
        g.setColour (kCyan.withAlpha (0.55f));
        g.fillRect (x + bw * 0.15f, r.getBottom() - vh, bw * 0.28f, vh);
        g.setColour (kAccent.withAlpha (0.55f));
        g.fillRect (x + bw * 0.57f, r.getBottom() - ch, bw * 0.28f, ch);
    }
}

void TalkerAudioProcessorEditor::Meter::paint (juce::Graphics& g)
{
    g.fillAll (kPanel.darker (0.2f));
    g.setColour (kLine);
    g.drawRect (getLocalBounds().toFloat(), 1.0f);

    const float db = level.load();
    const float h = getLocalBounds().toFloat().getHeight() - 2.0f;
    const float frac = juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f);
    g.setColour (col);
    g.fillRect (2.0f, getLocalBounds().toFloat().getBottom() - 1.0f - h * frac,
                (float) getWidth() - 4.0f, h * frac);
}

//==============================================================================
void TalkerAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBgDark);
    g.setColour (kText);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("TLKR", 16, 8, 120, 30, juce::Justification::centredLeft);
    g.setFont (juce::FontOptions (11.0f));
    g.setColour (kText.withAlpha (0.6f));
    g.drawText ("LPC VOCODER", 16, 34, 160, 16, juce::Justification::centredLeft);
}

void TalkerAudioProcessorEditor::resized()
{
    auto bounds = getLocalBounds().reduced (12);
    bounds.removeFromTop (44);

    // mode buttons + hw toggle row
    auto topRow = bounds.removeFromTop (28);
    const int btnW = (topRow.getWidth() - 240) / 3;
    modeBtns[0].setBounds (topRow.removeFromLeft (btnW));
    modeBtns[1].setBounds (topRow.removeFromLeft (btnW));
    modeBtns[2].setBounds (topRow.removeFromLeft (btnW));
    topRow.removeFromLeft (16);
    hwBtn.setBounds (topRow.removeFromRight (86).withSizeKeepingCentre (86, 24));

    // spectrum + meters + pitch
    auto specRow = bounds.removeFromTop (150);
    spectrum.setBounds (specRow.removeFromLeft (specRow.getWidth() - 140).withSizeKeepingCentre (
        specRow.getWidth() - 140, 140));
    voiceMeter.setBounds (specRow.removeFromRight (28).withSizeKeepingCentre (28, 120));
    specRow.removeFromRight (8);
    carrierMeter.setBounds (specRow.removeFromRight (28).withSizeKeepingCentre (28, 120));
    specRow.removeFromRight (8);
    pitchLabel.setBounds (specRow.removeFromRight (52).withSizeKeepingCentre (52, 140));

    // knob grid 5 x 2
    auto knobsArea = bounds.reduced (0, 10);
    const int kw = knobsArea.getWidth() / 5;
    const int kh = knobsArea.getHeight() / 2;
    for (int i = 0; i < 10; ++i)
    {
        const int col = i % 5, row = i / 5;
        auto cell = juce::Rectangle<int> (knobsArea.getX() + col * kw,
                                          knobsArea.getY() + row * kh, kw, kh).reduced (8, 4);
        knobs[i].slider.setBounds (cell.withSizeKeepingCentre (cell.getWidth(), cell.getHeight() - 14));
        knobs[i].label.setBounds (cell.removeFromBottom (14));
    }
}