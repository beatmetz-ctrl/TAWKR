#include "PluginEditor.h"
#include <cmath>

using juce::Colour;
using juce::Graphics;
using juce::Rectangle;

namespace
{
    const Colour cream  { 0xfff2e3c2 };
    const Colour amber  { 0xffe8a33d };
    const Colour orange { 0xffd9531e };
    const Colour navy   { 0xff152238 };   // schwarzblau lettering

    juce::Font sansBold (float h)
    {
        return juce::Font (juce::FontOptions (h, juce::Font::bold));
    }

    juce::Font serifTitle (float h)
    {
        return juce::Font (juce::FontOptions (juce::Font::getDefaultSerifFontName(), h,
                                              juce::Font::bold | juce::Font::italic));
    }

    void drawLamp (Graphics& g, juce::Point<float> c, float r, Colour col, float brightness)
    {
        brightness = juce::jlimit (0.f, 1.f, brightness);

        if (brightness > 0.02f)
        {
            g.setColour (col.withAlpha (0.22f * brightness));
            g.fillEllipse (Rectangle<float> (r * 4.f, r * 4.f).withCentre (c));
        }

        g.setColour (Colour (0xff0d0a08));
        g.fillEllipse (Rectangle<float> (r * 2.5f, r * 2.5f).withCentre (c));

        const auto lamp = Rectangle<float> (r * 2.f, r * 2.f).withCentre (c);
        g.setGradientFill (juce::ColourGradient (col.brighter (0.5f).withAlpha (0.25f + 0.75f * brightness),
                                                 c.x - r * 0.3f, c.y - r * 0.4f,
                                                 col.darker (0.8f).withAlpha (0.35f + 0.65f * brightness),
                                                 c.x + r, c.y + r, true));
        g.fillEllipse (lamp);
        g.setColour (juce::Colours::white.withAlpha (0.10f + 0.25f * brightness));
        g.fillEllipse (Rectangle<float> (r * 0.7f, r * 0.45f).withCentre ({ c.x - r * 0.3f, c.y - r * 0.5f }));
    }
}

//==============================================================================
RetroLookAndFeel::RetroLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, navy);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, navy);
}

void RetroLookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                                         float startA, float endA, juce::Slider&)
{
    const auto area = Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float size = juce::jmin (area.getWidth(), area.getHeight());
    const auto sq = Rectangle<float> (size, size).withCentre (area.getCentre());
    const auto c = sq.getCentre();
    const float R = size * 0.5f;

    g.setColour (navy.withAlpha (0.7f));
    for (int i = 0; i <= 10; ++i)
    {
        const float a = startA + (endA - startA) * (float) i / 10.f;
        const float r1 = R * 0.80f;
        const float r2 = R * ((i % 5 == 0) ? 1.0f : 0.92f);
        g.drawLine (c.x + std::sin (a) * r1, c.y - std::cos (a) * r1,
                    c.x + std::sin (a) * r2, c.y - std::cos (a) * r2,
                    (i % 5 == 0) ? 1.8f : 1.1f);
    }

    const float knobR = R * 0.58f;

    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (Rectangle<float> (knobR * 2.15f, knobR * 2.15f).withCentre ({ c.x, c.y + size * 0.03f }));

    g.setGradientFill (juce::ColourGradient (Colour (0xff5d554d), c.x, c.y - knobR,
                                             Colour (0xff15110e), c.x, c.y + knobR, false));
    g.fillEllipse (Rectangle<float> (knobR * 2.f, knobR * 2.f).withCentre (c));

    const float capR = knobR * 0.90f;   // bakelite: one dark glossy body, no metal cap

    g.setGradientFill (juce::ColourGradient (Colour (0xff4a2f1c), c.x - capR * 0.4f, c.y - capR,
                                             Colour (0xff0f0804), c.x + capR * 0.3f, c.y + capR, true));
    g.fillEllipse (Rectangle<float> (capR * 2.f, capR * 2.f).withCentre (c));

    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.fillEllipse (Rectangle<float> (capR * 1.1f, capR * 0.7f).withCentre ({ c.x - capR * 0.3f, c.y - capR * 0.5f }));
    g.setColour (juce::Colours::white.withAlpha (0.16f));
    g.drawEllipse (Rectangle<float> (capR * 2.f, capR * 2.f).withCentre (c), 1.0f);
    g.setColour (Colour (0xff000000).withAlpha (0.55f));
    g.drawEllipse (Rectangle<float> (capR * 2.f - 1.2f, capR * 2.f - 1.2f).withCentre (c), 1.0f);

    const float a = startA + pos * (endA - startA);
    juce::Path p;
    p.startNewSubPath (c.x + std::sin (a) * capR * 0.22f, c.y - std::cos (a) * capR * 0.22f);
    p.lineTo          (c.x + std::sin (a) * capR * 0.92f, c.y - std::cos (a) * capR * 0.92f);
    g.setColour (cream);
    g.strokePath (p, juce::PathStrokeType (juce::jmax (2.2f, size * 0.030f),
                                           juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void RetroLookAndFeel::drawToggleButton (Graphics& g, juce::ToggleButton& b, bool highlighted, bool)
{
    const auto r = b.getLocalBounds().toFloat().reduced (2.f);
    const bool on = b.getToggleState();

    g.setGradientFill (juce::ColourGradient (Colour (0xffb7bbc0), r.getX(), r.getY(),
                                             Colour (0xff878c93), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 6.f);
    g.setColour (navy.withAlpha (highlighted ? 0.95f : 0.65f));
    g.drawRoundedRectangle (r, 6.f, 1.2f);

    drawLamp (g, { r.getX() + r.getHeight() * 0.6f, r.getCentreY() }, r.getHeight() * 0.2f, amber, on ? 1.f : 0.f);

    g.setColour (navy);
    g.setFont (sansBold (r.getHeight() * 0.36f).withExtraKerningFactor (0.08f));
    g.drawText (b.getButtonText(), r.withTrimmedLeft (r.getHeight() * 1.15f),
                juce::Justification::centredLeft, false);
}

//==============================================================================
TalkerEditor::TalkerEditor (TalkerAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      keyboard (p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setLookAndFeel (&laf);

    struct Def { const char* id; const char* name; };
    static const Def defs[] = { { "voice", "VOICE" }, { "source", "SOURCE" }, { "out", "OUT" },
                                { "drive", "DRIVE" }, { "sat", "SAT" } };

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto& k = knobs[i];
        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 16);
        k.slider.setRotaryParameters (juce::degreesToRadians (225.f), juce::degreesToRadians (495.f), true);
        k.slider.setColour (juce::Slider::textBoxTextColourId, navy);
        k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        k.slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);

        k.label.setText (defs[i].name, juce::dontSendNotification);
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setColour (juce::Label::textColourId, navy);
        k.label.setInterceptsMouseClicks (false, false);

        addAndMakeVisible (k.slider);
        addAndMakeVisible (k.label);
        k.att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, defs[i].id, k.slider);
    }

    // A: program cycle (Nu Vo -> Talk Box)
    addAndMakeVisible (switches[0].button);
    switches[0].button.onClick = [this]
    {
        const int cur = (int) proc.apvts.getRawParameterValue ("program")->load();
        if (auto* p = proc.apvts.getParameter ("program"))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost ((float) ((cur + 1) % 2));
            p->endChangeGesture();
        }
    };

    // B: bypass
    addAndMakeVisible (switches[1].button);
    switches[1].att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        proc.apvts, "bypass", switches[1].button);

    // source: internal synth or sidechain input
    addAndMakeVisible (switches[2].button);
    switches[2].att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        proc.apvts, "synth", switches[2].button);

    keyboard.setWantsKeyboardFocus (false);
    keyboard.setLowestVisibleKey (36);
    keyboard.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, cream);
    keyboard.setColour (juce::MidiKeyboardComponent::blackNoteColourId, Colour (0xff1c1713));
    keyboard.setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, Colour (0xff8b9097));
    keyboard.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, amber.withAlpha (0.25f));
    keyboard.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, orange.withAlpha (0.7f));
    keyboard.setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::black.withAlpha (0.4f));
    addAndMakeVisible (keyboard);

    setResizable (true, true);
    setResizeLimits (480, 300, 1280, 800);
    getConstrainer()->setFixedAspectRatio (640.0 / 400.0);
    setSize (640, 400);

    timerCallback();
    startTimerHz (30);
}

TalkerEditor::~TalkerEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void TalkerEditor::timerCallback()
{
    auto smooth = [] (float& cur, float tgt) { cur += (tgt - cur) * 0.35f; };
    smooth (lvl,      proc.meterLevel.load());
    smooth (voiced,   proc.meterVoiced.load());
    smooth (unvoiced, proc.meterUnvoiced.load());
    smooth (carr,     proc.meterCarrier.load());

    static const char* progNames[2] = { "NU VO", "TALK BOX" };
    const int m = (int) proc.apvts.getRawParameterValue ("program")->load();
    switches[0].button.setButtonText (juce::String ("A: ") + progNames[m]);
    switches[0].button.setToggleState (true, juce::dontSendNotification);

    switches[1].button.setButtonText (switches[1].button.getToggleState() ? "BYPASS" : "B: ACTIVE");
    switches[2].button.setButtonText (switches[2].button.getToggleState() ? "SOURCE: SYNTH" : "SOURCE: INPUT");

    repaint (headerArea);
}

void TalkerEditor::resized()
{
    const float s = (float) getWidth() / 640.f;
    auto b = getLocalBounds();

    const int wood = (int) (18.f * s);
    b.removeFromLeft (wood);
    b.removeFromRight (wood);

    headerArea = b.removeFromTop ((int) (80.f * s));
    keyboard.setBounds (b.removeFromBottom ((int) (80.f * s)).reduced ((int) (10.f * s), (int) (8.f * s)));
    keyboard.setKeyWidth (22.f * s);

    auto grid = b.reduced ((int) (12.f * s), (int) (4.f * s));
    auto switchRow = grid.removeFromBottom ((int) (56.f * s));
    groove1 = switchRow.getY() - (int) (2.f * s);

    const int colW = grid.getWidth() / 5;
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto c = Rectangle<int> (grid.getX() + (int) i * colW, grid.getY(), colW, grid.getHeight())
                     .reduced ((int) (4.f * s));
        auto& k = knobs[i];
        k.label.setFont (sansBold (11.f * s));
        k.label.setBounds (c.removeFromTop ((int) (20.f * s)));
        c.removeFromBottom ((int) (16.f * s));   // smaller bakelite knobs
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, (int) (74.f * s), (int) (18.f * s));
        k.slider.setBounds (c);
    }

    switchRow = switchRow.reduced ((int) (4.f * s), (int) (8.f * s));
    const int hw = switchRow.getWidth() / 3;
    switches[0].button.setBounds (switchRow.removeFromLeft (hw).reduced ((int) (6.f * s), 0));
    switches[1].button.setBounds (switchRow.removeFromLeft (hw).reduced ((int) (6.f * s), 0));
    switches[2].button.setBounds (switchRow.reduced ((int) (6.f * s), 0));
}

void TalkerEditor::paint (Graphics& g)
{
    const float s = (float) getWidth() / 640.f;
    const auto all = getLocalBounds().toFloat();
    const float wood = 18.f * s;

    g.fillAll (Colour (0xff120f0c));

    auto drawWood = [&] (Rectangle<float> r)
    {
        g.setGradientFill (juce::ColourGradient (Colour (0xff7d4e29), r.getX(), 0.f,
                                                 Colour (0xff4a2b16), r.getRight(), 0.f, false));
        g.fillRect (r);
        juce::Random rnd (42);
        for (float x = r.getX(); x < r.getRight(); x += 2.f * s)
        {
            g.setColour ((rnd.nextBool() ? Colour (0xff2a190c) : Colour (0xffa4713f))
                             .withAlpha (0.10f + 0.15f * rnd.nextFloat()));
            g.drawLine (x, r.getY(), x + (rnd.nextFloat() - 0.5f) * 3.f, r.getBottom(), 1.f);
        }
    };
    drawWood (all.withWidth (wood));
    drawWood (all.withLeft (all.getRight() - wood));

    const auto face = all.reduced (wood, 0.f);
    g.setGradientFill (juce::ColourGradient (Colour (0xffa9aeb4), 0.f, face.getY(),
                                             Colour (0xff767c84), 0.f, face.getBottom(), false));
    g.fillRect (face);
    {   // horizontal brushed streaks
        juce::Random rnd (7);
        for (float y = face.getY(); y < face.getBottom(); y += 1.5f * s)
        {
            g.setColour ((rnd.nextBool() ? juce::Colours::white : juce::Colours::black)
                             .withAlpha (0.04f + 0.05f * rnd.nextFloat()));
            g.drawLine (face.getX(), y, face.getRight(), y + (rnd.nextFloat() - 0.5f) * 2.f, 1.f);
        }
    }
    g.setColour (navy.withAlpha (0.30f));
    g.drawRect (face.reduced (4.f * s), 1.2f);

    // header
    const auto h = headerArea.toFloat();
    const auto titleArea = Rectangle<float> (h.getX() + 22.f * s, h.getY() + 4.f * s, 260.f * s, 50.f * s);
    g.setFont (serifTitle (44.f * s));
    g.setColour (juce::Colours::white.withAlpha (0.5f));
    g.drawText ("TAWKR", titleArea.translated (1.5f * s, 1.5f * s), juce::Justification::centredLeft, false);
    g.setColour (navy);
    g.drawText ("TAWKR", titleArea, juce::Justification::centredLeft, false);

    g.setFont (sansBold (9.5f * s).withExtraKerningFactor (0.25f));
    g.setColour (navy.withAlpha (0.9f));
    g.drawText ("TALKBOX / VOCODER",
                Rectangle<float> (h.getX() + 24.f * s, h.getY() + 54.f * s, 260.f * s, 14.f * s),
                juce::Justification::centredLeft, false);

    // lamps: voiced / unvoiced / carrier
    const float lampR = 8.f * s, ly = h.getY() + 24.f * s;
    const float lx[3] = { h.getRight() - 200.f * s, h.getRight() - 132.f * s, h.getRight() - 64.f * s };
    drawLamp (g, { lx[0], ly }, lampR, Colour (0xff7bd34a), voiced);
    drawLamp (g, { lx[1], ly }, lampR, Colour (0xffe0412a), unvoiced);
    drawLamp (g, { lx[2], ly }, lampR, amber, carr > 0.12f ? 1.f : 0.f);

    g.setFont (sansBold (8.f * s).withExtraKerningFactor (0.15f));
    g.setColour (navy.withAlpha (0.85f));
    const char* names[3] = { "VOICED", "UNVOICED", "CARRIER" };
    for (int i = 0; i < 3; ++i)
        g.drawText (names[i], Rectangle<float> (lx[i] - 32.f * s, ly + 12.f * s, 64.f * s, 12.f * s),
                    juce::Justification::centred, false);

    // voice level bar
    const int segs = 12;
    const float bx = h.getRight() - 232.f * s, by = h.getY() + 56.f * s, bw = 190.f * s, bh = 8.f * s;
    for (int i = 0; i < segs; ++i)
    {
        const auto seg = Rectangle<float> (bx + (float) i * (bw / segs), by, bw / segs - 2.f * s, bh);
        const Colour col = i < 8 ? amber : (i < 10 ? Colour (0xffe0652a) : Colour (0xffc9261e));
        g.setColour (lvl * (float) segs > (float) i + 0.5f ? col : col.withAlpha (0.14f));
        g.fillRoundedRectangle (seg, 1.5f * s);
    }

    // short hint when something is missing
    const bool synthOn = switches[2].button.getToggleState();
    auto* scBus = proc.getBus (true, 1);
    const bool scOn = scBus != nullptr && scBus->isEnabled();
    juce::String hint;
    if (lvl < 0.04f)
        hint = "NO VOICE SIGNAL - PUT THIS ON THE VOICE/MIC TRACK";
    else if (carr < 0.04f)
    {
        if (synthOn)  hint = scOn ? "PLAY A KEY - OR SWITCH SOURCE TO INPUT" : "PLAY A KEY";
        else          hint = scOn ? "NO SOURCE SIGNAL"
                                  : "ROUTE SYNTH TO SIDESCHAIN + ACTIVATE IT IN THE PLUGIN HEADER";
    }
    else if (synthOn)
        hint = "HEARING THE SYNTH DIRECTLY? MUTE ITS TRACK - SIDESCHAIN ONLY";
    if (hint.isNotEmpty())
    {
        g.setFont (sansBold (8.5f * s).withExtraKerningFactor (0.12f));
        g.setColour (Colour (0xffb34700));
        g.drawText (hint, Rectangle<float> (face.getX() + 14.f * s, by + 10.f * s,
                                            face.getWidth() - 28.f * s, 12.f * s),
                    juce::Justification::centredRight, false);
    }

    auto groove = [&] (float y)
    {
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.drawLine (face.getX() + 10.f * s, y, face.getRight() - 10.f * s, y, 1.4f);
        g.setColour (juce::Colours::white.withAlpha (0.30f));
        g.drawLine (face.getX() + 10.f * s, y + 1.5f, face.getRight() - 10.f * s, y + 1.5f, 1.f);
    };
    groove ((float) headerArea.getBottom());
    groove ((float) groove1);
    groove ((float) keyboard.getY() - 8.f * s);
}
