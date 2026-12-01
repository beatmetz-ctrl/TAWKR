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
    const Colour ink    { 0xff0e2318 };   // dunkelgruenes Lettering auf gruener Platte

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
    // segmented LED arc, lit up to 'pos' (0..1); the segment at the end fades in smoothly
    void drawLedRing (Graphics& g, juce::Point<float> c, float rr, float thick, float startA, float endA,
                      float pos, int N, Colour colA, Colour colB)
    {
        const float step = (endA - startA) / (float) N;
        for (int i = 0; i < N; ++i)
        {
            const float lit = juce::jlimit (0.f, 1.f, pos * (float) N - (float) i);
            const float a0 = startA + step * ((float) i + 0.14f), a1 = startA + step * ((float) i + 0.86f);
            juce::Path seg;
            seg.addCentredArc (c.x, c.y, rr, rr, 0.f, a0, a1, true);
            const Colour on = colA.interpolatedWith (colB, (float) i / (float) (N - 1));
            const auto butt = juce::PathStrokeType::butt;

            g.setColour (Colour (0xff0b140e).withAlpha (0.85f));
            g.strokePath (seg, juce::PathStrokeType (thick * 1.25f, juce::PathStrokeType::curved, butt));
            g.setColour (on.darker (0.9f).withAlpha (0.35f));
            g.strokePath (seg, juce::PathStrokeType (thick, juce::PathStrokeType::curved, butt));
            if (lit > 0.01f)
            {
                g.setColour (on.withAlpha (0.28f * lit));
                g.strokePath (seg, juce::PathStrokeType (thick * 2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (on.withAlpha (0.35f + 0.65f * lit));
                g.strokePath (seg, juce::PathStrokeType (thick, juce::PathStrokeType::curved, butt));
                g.setColour (juce::Colours::white.withAlpha (0.35f * lit));
                g.strokePath (seg, juce::PathStrokeType (thick * 0.30f, juce::PathStrokeType::curved, butt));
            }
        }
    }
}

//==============================================================================
RetroLookAndFeel::RetroLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, ink);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, ink);
}

void RetroLookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                                         float startA, float endA, juce::Slider&)
{
    const auto area = Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float size = juce::jmin (area.getWidth(), area.getHeight());
    const auto sq = Rectangle<float> (size, size).withCentre (area.getCentre());
    const auto c = sq.getCentre();
    const float R = size * 0.5f;

    g.setColour (ink.withAlpha (0.7f));
    for (int i = 0; i <= 10; ++i)
    {
        const float a = startA + (endA - startA) * (float) i / 10.f;
        const float r1 = R * 0.84f;
        const float r2 = R * ((i % 5 == 0) ? 1.0f : 0.92f);
        g.drawLine (c.x + std::sin (a) * r1, c.y - std::cos (a) * r1,
                    c.x + std::sin (a) * r2, c.y - std::cos (a) * r2,
                    (i % 5 == 0) ? 1.8f : 1.1f);
    }

    drawLedRing (g, c, R * 0.715f, R * 0.085f, startA, endA, pos, 21, amber, orange);   // between knob and ticks

    const float knobR = R * 0.54f;   // slightly smaller: room for the LED ring

    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (Rectangle<float> (knobR * 2.15f, knobR * 2.15f).withCentre ({ c.x, c.y + size * 0.03f }));

    g.setGradientFill (juce::ColourGradient (Colour (0xff4a5f52), c.x, c.y - knobR,
                                             Colour (0xff121a15), c.x, c.y + knobR, false));
    g.fillEllipse (Rectangle<float> (knobR * 2.f, knobR * 2.f).withCentre (c));

    const float capR = knobR * 0.90f;   // bakelite: one dark glossy body, no metal cap

    g.setGradientFill (juce::ColourGradient (Colour (0xff35543f), c.x - capR * 0.4f, c.y - capR,
                                             Colour (0xff0b120c), c.x + capR * 0.3f, c.y + capR, true));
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

    g.setGradientFill (juce::ColourGradient (Colour (0xffa9c4ae), r.getX(), r.getY(),
                                             Colour (0xff6d8a75), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 6.f);
    g.setColour (ink.withAlpha (highlighted ? 0.95f : 0.65f));
    g.drawRoundedRectangle (r, 6.f, 1.2f);

    drawLamp (g, { r.getX() + r.getHeight() * 0.6f, r.getCentreY() }, r.getHeight() * 0.2f, amber, on ? 1.f : 0.f);

    g.setColour (ink);
    g.setFont (sansBold (r.getHeight() * 0.36f).withExtraKerningFactor (0.08f));
    g.drawText (b.getButtonText(), r.withTrimmedLeft (r.getHeight() * 1.15f),
                juce::Justification::centredLeft, false);
}

void RetroLookAndFeel::drawButtonBackground (Graphics& g, juce::Button& b, const Colour&, bool highlighted, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (1.f);
    if (b.getName() == "lcd")
    {
        g.setColour (Colour (0xff0b130e));
        g.fillRoundedRectangle (r, 5.f);
        g.setColour (Colour (0xff1c2c22));
        g.fillRoundedRectangle (r.reduced (2.f), 4.f);
        g.setColour (ink.withAlpha (0.8f));
        g.drawRoundedRectangle (r, 5.f, 1.3f);
        if (highlighted) { g.setColour (amber.withAlpha (0.10f)); g.fillRoundedRectangle (r, 5.f); }
        return;
    }
    g.setGradientFill (juce::ColourGradient (down ? Colour (0xff6d8a75) : Colour (0xffa9c4ae), r.getX(), r.getY(),
                                             down ? Colour (0xffa9c4ae) : Colour (0xff6d8a75), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 5.f);
    g.setColour (ink.withAlpha (highlighted ? 0.95f : 0.65f));
    g.drawRoundedRectangle (r, 5.f, 1.2f);
}

void RetroLookAndFeel::drawButtonText (Graphics& g, juce::TextButton& b, bool, bool)
{
    const bool lcd = b.getName() == "lcd";
    g.setColour (lcd ? amber : ink);
    g.setFont (sansBold ((float) b.getHeight() * (lcd ? 0.46f : 0.40f)).withExtraKerningFactor (0.10f));
    g.drawText (b.getButtonText(), b.getLocalBounds().reduced (6, 0), juce::Justification::centred, true);
}

//==============================================================================
DualKnob::DualKnob (juce::AudioProcessorValueTreeState& apvts, const juce::String& innerId, const juce::String& outerId)
    : innerParam (apvts.getParameter (innerId)), outerParam (apvts.getParameter (outerId)),
      innerAtt (*innerParam, [this] (float v) { inner = innerParam->convertTo0to1 (v); repaint(); }, nullptr),
      outerAtt (*outerParam, [this] (float v) { outer = outerParam->convertTo0to1 (v); repaint(); }, nullptr)
{
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    innerAtt.sendInitialUpdate();
    outerAtt.sendInitialUpdate();
}

juce::Rectangle<float> DualKnob::dialArea() const
{
    auto r = getLocalBounds().toFloat();
    r.removeFromBottom (r.getHeight() * 0.16f);          // value read-out underneath
    const float size = juce::jmin (r.getWidth(), r.getHeight());
    return Rectangle<float> (size, size).withCentre (r.getCentre());
}

int DualKnob::regionAt (juce::Point<int> p) const
{
    const auto d = dialArea();
    const float dist = p.toFloat().getDistanceFrom (d.getCentre()) / (d.getWidth() * 0.5f);
    return dist > 0.80f ? 2 : 1;
}

void DualKnob::paint (Graphics& g)
{
    const auto d = dialArea();
    const auto c = d.getCentre();
    const float R = d.getWidth() * 0.5f;
    const float sA = juce::degreesToRadians (225.f), eA = juce::degreesToRadians (495.f);

    // outer ring: DE-ESS (cool colours so it reads as a different control)
    drawLedRing (g, c, R * 0.90f, R * 0.075f, sA, eA, autoMode ? reduction : outer, 24, Colour (0xff5fe0c8), Colour (0xff3a8cff));
    // inner ring: HIGH
    drawLedRing (g, c, R * 0.66f, R * 0.075f, sA, eA, inner, 17, amber, orange);

    const float knobR = R * 0.46f;
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (Rectangle<float> (knobR * 2.15f, knobR * 2.15f).withCentre ({ c.x, c.y + R * 0.03f }));
    g.setGradientFill (juce::ColourGradient (Colour (0xff4a5f52), c.x, c.y - knobR, Colour (0xff121a15), c.x, c.y + knobR, false));
    g.fillEllipse (Rectangle<float> (knobR * 2.f, knobR * 2.f).withCentre (c));
    const float capR = knobR * 0.90f;
    g.setGradientFill (juce::ColourGradient (Colour (0xff35543f), c.x - capR * 0.4f, c.y - capR,
                                             Colour (0xff0b120c), c.x + capR * 0.3f, c.y + capR, true));
    g.fillEllipse (Rectangle<float> (capR * 2.f, capR * 2.f).withCentre (c));
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.fillEllipse (Rectangle<float> (capR * 1.1f, capR * 0.7f).withCentre ({ c.x - capR * 0.3f, c.y - capR * 0.5f }));

    const float a = sA + inner * (eA - sA);
    juce::Path p;
    p.startNewSubPath (c.x + std::sin (a) * capR * 0.22f, c.y - std::cos (a) * capR * 0.22f);
    p.lineTo          (c.x + std::sin (a) * capR * 0.92f, c.y - std::cos (a) * capR * 0.92f);
    g.setColour (cream);
    g.strokePath (p, juce::PathStrokeType (juce::jmax (2.0f, R * 0.05f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // read-out: both values, the one being touched is highlighted
    const int which = active != 0 ? active : hover;
    auto txt = getLocalBounds().toFloat().removeFromBottom (getHeight() * 0.16f);
    g.setFont (sansBold (txt.getHeight() * 0.62f).withExtraKerningFactor (0.06f));
    g.setColour (which == 1 ? ink : ink.withAlpha (0.65f));
    g.drawText ("HIGH " + juce::String (juce::roundToInt (inner * 100.f)), txt.removeFromLeft (txt.getWidth() * 0.5f),
                juce::Justification::centred, false);
    g.setColour (which == 2 ? ink : ink.withAlpha (0.65f));
    g.drawText (autoMode ? juce::String ("DS AUTO") : "DS " + juce::String (juce::roundToInt (outer * 100.f)), txt,
                juce::Justification::centred, false);
}

void DualKnob::mouseMove (const juce::MouseEvent& e)
{
    const int r = regionAt (e.getPosition());
    if (r != hover) { hover = r; repaint(); }
}

void DualKnob::mouseExit (const juce::MouseEvent&) { hover = 0; repaint(); }

void DualKnob::mouseDown (const juce::MouseEvent& e)
{
    active = regionAt (e.getPosition());
    if (active == 2 && autoMode) { active = 0; return; }   // ring is a meter in AUTO
    dragStart = active == 1 ? inner : outer;
    dragY0 = e.y;
    (active == 1 ? innerAtt : outerAtt).beginGesture();
    repaint();
}

void DualKnob::mouseDrag (const juce::MouseEvent& e)
{
    if (active == 0) return;
    const float speed = e.mods.isShiftDown() ? 0.2f : 1.0f;
    const float v = juce::jlimit (0.f, 1.f, dragStart + (float) (dragY0 - e.y) / 160.f * speed);
    auto* prm = active == 1 ? innerParam : outerParam;
    (active == 1 ? innerAtt : outerAtt).setValueAsPartOfGesture (prm->convertFrom0to1 (v));
}

void DualKnob::mouseUp (const juce::MouseEvent&)
{
    if (active != 0) (active == 1 ? innerAtt : outerAtt).endGesture();
    active = 0;
    repaint();
}

void DualKnob::mouseDoubleClick (const juce::MouseEvent& e)
{
    const bool in = regionAt (e.getPosition()) == 1;
    if (! in && autoMode) return;
    auto* prm = in ? innerParam : outerParam;
    (in ? innerAtt : outerAtt).setValueAsCompleteGesture (prm->convertFrom0to1 (prm->getDefaultValue()));
}

void DualKnob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const bool in = regionAt (e.getPosition()) == 1;
    if (! in && autoMode) return;
    auto* prm = in ? innerParam : outerParam;
    const float v = juce::jlimit (0.f, 1.f, prm->getValue() + w.deltaY * 0.15f);
    (in ? innerAtt : outerAtt).setValueAsCompleteGesture (prm->convertFrom0to1 (v));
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
        k.slider.setColour (juce::Slider::textBoxTextColourId, ink);
        k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        k.slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);

        k.label.setText (defs[i].name, juce::dontSendNotification);
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setColour (juce::Label::textColourId, ink);
        k.label.setInterceptsMouseClicks (false, false);

        addAndMakeVisible (k.slider);
        addAndMakeVisible (k.label);
        k.att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, defs[i].id, k.slider);
    }

    highKnob = std::make_unique<DualKnob> (proc.apvts, "high", "deess");
    addAndMakeVisible (*highKnob);
    highLabel.setText ("HIGH / DE-ESS", juce::dontSendNotification);
    highLabel.setJustificationType (juce::Justification::centred);
    highLabel.setColour (juce::Label::textColourId, ink);
    highLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (highLabel);
    addAndMakeVisible (autoButton);
    autoAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "deessauto", autoButton);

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

    nameBtn.setName ("lcd");
    for (auto* b : { &prevBtn, &nextBtn, &saveBtn, &nameBtn })
        addAndMakeVisible (*b);
    prevBtn.onClick = [this] { stepPreset (-1); };
    nextBtn.onClick = [this] { stepPreset (+1); };
    nameBtn.onClick = [this] { showPresetMenu(); };
    saveBtn.onClick = [this] { askSavePreset(); };

    keyboard.setWantsKeyboardFocus (false);
    keyboard.setLowestVisibleKey (36);
    keyboard.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, Colour (0xfff4f0e4));
    keyboard.setColour (juce::MidiKeyboardComponent::blackNoteColourId, Colour (0xff16211a));
    keyboard.setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, Colour (0xff6f8a76));
    keyboard.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, amber.withAlpha (0.25f));
    keyboard.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, orange.withAlpha (0.7f));
    keyboard.setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::black.withAlpha (0.4f));
    addAndMakeVisible (keyboard);

    setResizable (true, true);
    setResizeLimits (480, 322, 1280, 860);
    getConstrainer()->setFixedAspectRatio (640.0 / 430.0);
    setSize (640, 430);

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

    {
        juce::String txt = "-- USER --";
        const int cur = proc.getCurrentPreset();
        if (cur >= 0 && cur < proc.getNumPresets())
        {
            const auto& p = proc.getPreset (cur);
            auto val = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
            const bool same = std::abs (val ("program") - p.program) < 0.5f && std::abs (val ("voice") - p.voice) < 0.006f
                           && std::abs (val ("source") - p.source) < 0.006f && std::abs (val ("out") - p.out) < 0.06f
                           && std::abs (val ("drive") - p.drive) < 0.006f && std::abs (val ("sat") - p.sat) < 0.006f
                           && std::abs (val ("high") - p.high) < 0.006f && std::abs (val ("deess") - p.deess) < 0.006f
                           && std::abs (val ("deessauto") - p.deessAuto) < 0.5f;
            txt = p.name + (same ? "" : " *");
        }
        if (nameBtn.getButtonText() != txt) nameBtn.setButtonText (txt);
    }

    highKnob->setAuto (autoButton.getToggleState(), proc.meterDeEss.load());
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
    presetArea = b.removeFromTop ((int) (34.f * s));
    {
        auto r = presetArea.withSizeKeepingCentre ((int) (400.f * s), (int) (26.f * s));
        const int kw = (int) (34.f * s), gap = (int) (6.f * s);
        prevBtn.setBounds (r.removeFromLeft (kw)); r.removeFromLeft (gap);
        saveBtn.setBounds (r.removeFromRight ((int) (62.f * s))); r.removeFromRight (gap);
        nextBtn.setBounds (r.removeFromRight (kw)); r.removeFromRight (gap);
        nameBtn.setBounds (r);
    }
    keyboard.setBounds (b.removeFromBottom ((int) (80.f * s)).reduced ((int) (10.f * s), (int) (8.f * s)));
    keyboard.setKeyWidth (22.f * s);

    auto grid = b.reduced ((int) (12.f * s), (int) (4.f * s));
    auto switchRow = grid.removeFromBottom ((int) (56.f * s));
    groove1 = switchRow.getY() - (int) (2.f * s);

    const int colW = grid.getWidth() / 6;
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto c = Rectangle<int> (grid.getX() + (int) i * colW, grid.getY(), colW, grid.getHeight())
                     .reduced ((int) (4.f * s));
        auto& k = knobs[i];
        k.label.setFont (sansBold (11.f * s));
        k.label.setColour (juce::Label::textColourId, ink);
        k.label.setBounds (c.removeFromTop ((int) (20.f * s)));
        c.removeFromBottom ((int) (16.f * s));   // smaller bakelite knobs
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, (int) (74.f * s), (int) (18.f * s));
        k.slider.setBounds (c);
    }

    {
        auto c = Rectangle<int> (grid.getX() + 5 * colW, grid.getY(), colW, grid.getHeight()).reduced ((int) (4.f * s));
        highLabel.setFont (sansBold (11.f * s));
        highLabel.setBounds (c.removeFromTop ((int) (20.f * s)));
        autoButton.setBounds (c.removeFromBottom ((int) (16.f * s)).withSizeKeepingCentre ((int) (62.f * s), (int) (16.f * s)));
        highKnob->setBounds (c);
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

    auto drawWood = [&] (Rectangle<float> r)   // dark green brushed metal side panels
    {
        g.setGradientFill (juce::ColourGradient (Colour (0xff33503c), r.getX(), 0.f,
                                                 Colour (0xff1b2b21), r.getRight(), 0.f, false));
        g.fillRect (r);
        juce::Random rnd (42);
        for (float x = r.getX(); x < r.getRight(); x += 1.5f * s)
        {
            g.setColour ((rnd.nextBool() ? juce::Colours::white : juce::Colours::black)
                             .withAlpha (0.05f + 0.06f * rnd.nextFloat()));
            g.drawLine (x, r.getY(), x + (rnd.nextFloat() - 0.5f) * 2.f, r.getBottom(), 1.f);
        }
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.drawRect (r, 1.f);
    };
    drawWood (all.withWidth (wood));
    drawWood (all.withLeft (all.getRight() - wood));

    const auto face = all.reduced (wood, 0.f);
    g.setGradientFill (juce::ColourGradient (Colour (0xff93b898), 0.f, face.getY(),
                                             Colour (0xff5d7f66), 0.f, face.getBottom(), false));
    g.fillRect (face);
    {   // horizontal brushed streaks
        juce::Random rnd (7);
        for (float y = face.getY(); y < face.getBottom(); y += 1.5f * s)
        {
            g.setColour ((rnd.nextBool() ? juce::Colours::white : juce::Colours::black)
                             .withAlpha (0.04f + 0.05f * rnd.nextFloat()));
            g.drawLine (face.getX(), y, face.getRight(), y + (rnd.nextFloat() - 0.5f) * 2.f, 1.f);
        }
        // two wide vertical sheen bands for the metal look
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.fillRect (face.getX() + face.getWidth() * 0.18f, face.getY(), face.getWidth() * 0.10f, face.getHeight());
        g.setColour (juce::Colours::black.withAlpha (0.05f));
        g.fillRect (face.getX() + face.getWidth() * 0.56f, face.getY(), face.getWidth() * 0.08f, face.getHeight());
    }
    g.setColour (ink.withAlpha (0.30f));
    g.drawRect (face.reduced (4.f * s), 1.2f);

    // header
    const auto h = headerArea.toFloat();
    const auto titleArea = Rectangle<float> (h.getX() + 22.f * s, h.getY() + 4.f * s, 260.f * s, 50.f * s);
    g.setFont (serifTitle (44.f * s));
    g.setColour (juce::Colours::white.withAlpha (0.5f));
    g.drawText ("TAWKR", titleArea.translated (1.5f * s, 1.5f * s), juce::Justification::centredLeft, false);
    g.setColour (ink);
    g.drawText ("TAWKR", titleArea, juce::Justification::centredLeft, false);

    g.setFont (sansBold (9.5f * s).withExtraKerningFactor (0.25f));
    g.setColour (ink.withAlpha (0.9f));
    g.drawText ("TALKBOX / VOCODER",
                Rectangle<float> (h.getX() + 24.f * s, h.getY() + 54.f * s, 260.f * s, 14.f * s),
                juce::Justification::centredLeft, false);

    // lamps: voiced / unvoiced / carrier
    const float lampR = 8.f * s, ly = h.getY() + 24.f * s;
    const float lx[3] = { h.getRight() - 200.f * s, h.getRight() - 132.f * s, h.getRight() - 64.f * s };
    drawLamp (g, { lx[0], ly }, lampR, Colour (0xff9be04a), voiced);
    drawLamp (g, { lx[1], ly }, lampR, Colour (0xffe0412a), unvoiced);
    drawLamp (g, { lx[2], ly }, lampR, amber, carr > 0.12f ? 1.f : 0.f);

    g.setFont (sansBold (8.f * s).withExtraKerningFactor (0.15f));
    g.setColour (ink.withAlpha (0.85f));
    const char* names[3] = { "VOICED", "UNVOICED", "CARRIER" };
    for (int i = 0; i < 3; ++i)
        g.drawText (names[i], Rectangle<float> (lx[i] - 32.f * s, ly + 12.f * s, 64.f * s, 12.f * s),
                    juce::Justification::centred, false);

    // voice level bar
    const int segs = 12;
    const float bx = h.getRight() - 232.f * s, by = h.getY() + 56.f * s, bw = 190.f * s, bh = 8.f * s;
    const Colour lvlCol1 { 0xffb7d977 };   // Segmentfarben: gruen bis rot auf der gruenen Platte
    const Colour lvlCol2 { 0xffe8a33d };
    for (int i = 0; i < segs; ++i)
    {
        const auto seg = Rectangle<float> (bx + (float) i * (bw / segs), by, bw / segs - 2.f * s, bh);
        const Colour col = i < 7 ? lvlCol1 : (i < 10 ? lvlCol2 : Colour (0xffc9261e));        g.setColour (lvl * (float) segs > (float) i + 0.5f ? col : col.withAlpha (0.14f));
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
        g.setColour (Colour (0xff7a2f00));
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
    groove ((float) presetArea.getBottom());
    groove ((float) groove1);
    groove ((float) keyboard.getY() - 8.f * s);
}

//==============================================================================
void TalkerEditor::stepPreset (int delta)
{
    const int n = proc.getNumPresets();
    if (n == 0) return;
    int cur = proc.getCurrentPreset();
    cur = cur < 0 ? (delta > 0 ? 0 : n - 1) : (cur + delta + n) % n;
    proc.loadPreset (cur);
}

void TalkerEditor::showPresetMenu()
{
    proc.refreshPresets();   // pick up files copied into the folder meanwhile
    juce::PopupMenu m, del;
    bool anyUser = false, firstUser = true;
    for (int i = 0; i < proc.getNumPresets(); ++i)
    {
        const auto& p = proc.getPreset (i);
        if (p.user && firstUser) { m.addSeparator(); firstUser = false; }
        m.addItem (1 + i, p.name, true, i == proc.getCurrentPreset());
        if (p.user) { del.addItem (1000 + i, p.name); anyUser = true; }
    }
    if (anyUser) { m.addSeparator(); m.addSubMenu ("DELETE USER PRESET", del); }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&nameBtn),
                     [safe = juce::Component::SafePointer<TalkerEditor> (this)] (int id)
                     {
                         if (safe == nullptr || id == 0) return;
                         if (id >= 1000) safe->proc.deleteUserPreset (id - 1000);
                         else            safe->proc.loadPreset (id - 1);
                     });
}

void TalkerEditor::askSavePreset()
{
    auto* w = new juce::AlertWindow ("SAVE PRESET", "Name for the current knob settings:",
                                     juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", proc.getCurrentPresetName(), "");
    w->addButton ("SAVE",   1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("CANCEL", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true,
        juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<TalkerEditor> (this), w] (int r)
        {
            if (r == 1 && safe != nullptr)
                safe->proc.saveUserPreset (w->getTextEditorContents ("name"));
        }),
        true);
}
