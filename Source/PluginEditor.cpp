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
    setColour (juce::Slider::textBoxTextColourId, cream);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, cream);
}

void RetroLookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                                         float startA, float endA, juce::Slider&)
{
    const auto area = Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float size = juce::jmin (area.getWidth(), area.getHeight());
    const auto sq = Rectangle<float> (size, size).withCentre (area.getCentre());
    const auto c = sq.getCentre();
    const float R = size * 0.5f;

    // scale ticks
    g.setColour (Colour (0xffd8c9a8).withAlpha (0.85f));
    for (int i = 0; i <= 10; ++i)
    {
        const float a = startA + (endA - startA) * (float) i / 10.f;
        const float r1 = R * 0.80f;
        const float r2 = R * ((i % 5 == 0) ? 1.0f : 0.92f);
        g.drawLine (c.x + std::sin (a) * r1, c.y - std::cos (a) * r1,
                    c.x + std::sin (a) * r2, c.y - std::cos (a) * r2,
                    (i % 5 == 0) ? 1.8f : 1.1f);
    }

    const float knobR = R * 0.68f;

    // drop shadow
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (Rectangle<float> (knobR * 2.15f, knobR * 2.15f).withCentre ({ c.x, c.y + size * 0.03f }));

    // skirt
    g.setGradientFill (juce::ColourGradient (Colour (0xff5d554d), c.x, c.y - knobR,
                                             Colour (0xff15110e), c.x, c.y + knobR, false));
    g.fillEllipse (Rectangle<float> (knobR * 2.f, knobR * 2.f).withCentre (c));

    // brushed-metal cap
    const float capR = knobR * 0.84f;
    g.setGradientFill (juce::ColourGradient (Colour (0xffeee5d0), c.x - capR * 0.45f, c.y - capR * 0.55f,
                                             Colour (0xff85795f), c.x + capR * 0.75f, c.y + capR * 0.85f, true));
    g.fillEllipse (Rectangle<float> (capR * 2.f, capR * 2.f).withCentre (c));

    for (int i = 1; i <= 7; ++i)
    {
        g.setColour ((i % 2 ? juce::Colours::white : juce::Colours::black).withAlpha (0.07f));
        const float rr = capR * (float) i / 7.5f;
        g.drawEllipse (Rectangle<float> (rr * 2.f, rr * 2.f).withCentre (c), 0.8f);
    }

    g.setColour (Colour (0xff1a1410).withAlpha (0.8f));
    g.drawEllipse (Rectangle<float> (capR * 2.f, capR * 2.f).withCentre (c), 1.2f);

    // pointer
    const float a = startA + pos * (endA - startA);
    juce::Path p;
    p.startNewSubPath (c.x + std::sin (a) * capR * 0.22f, c.y - std::cos (a) * capR * 0.22f);
    p.lineTo          (c.x + std::sin (a) * capR * 0.92f, c.y - std::cos (a) * capR * 0.92f);
    g.setColour (orange);
    g.strokePath (p, juce::PathStrokeType (juce::jmax (2.5f, size * 0.035f),
                                           juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void RetroLookAndFeel::drawToggleButton (Graphics& g, juce::ToggleButton& b, bool highlighted, bool)
{
    const auto r = b.getLocalBounds().toFloat().reduced (2.f);
    const bool on = b.getToggleState();

    g.setGradientFill (juce::ColourGradient (Colour (0xff4d463f), r.getX(), r.getY(),
                                             Colour (0xff25211d), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 5.f);
    g.setColour (Colour (0xff9a8c78).withAlpha (highlighted ? 1.f : 0.7f));
    g.drawRoundedRectangle (r, 5.f, 1.2f);

    const float lampR = r.getHeight() * 0.20f;
    drawLamp (g, { r.getX() + r.getHeight() * 0.55f, r.getCentreY() }, lampR, amber, on ? 1.f : 0.f);

    g.setColour (on ? cream : cream.withAlpha (0.6f));
    g.setFont (sansBold (r.getHeight() * 0.42f));
    g.drawText (b.getButtonText(), r.withTrimmedLeft (r.getHeight() * 1.05f),
                juce::Justification::centredLeft, false);
}

//==============================================================================
TalkerEditor::TalkerEditor (TalkerAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      keyboard (p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setLookAndFeel (&laf);

    struct Def { const char* id; const char* name; };
    static const Def defs[] = { { "formant", "FORMANT" }, { "order",  "ORDER"    }, { "vuv",    "UNVOICED" },
                                { "noise",   "NOISE"   }, { "gate",   "GATE"     }, { "drive",  "SATURATE" },
                                { "sib",     "SIBILANCE" }, { "dry",  "DRY"      }, { "width",  "WIDTH"    },
                                { "out",     "OUTPUT"  }, { "glide",  "GLIDE"    }, { "detune", "DETUNE"   } };

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto& k = knobs[i];
        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 16);
        k.slider.setRotaryParameters (juce::degreesToRadians (225.f), juce::degreesToRadians (495.f), true);
        k.slider.setColour (juce::Slider::textBoxTextColourId, cream);
        k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        k.slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);

        k.label.setText (defs[i].name, juce::dontSendNotification);
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setColour (juce::Label::textColourId, amber);
        k.label.setInterceptsMouseClicks (false, false);

        addAndMakeVisible (k.slider);
        addAndMakeVisible (k.label);
        k.att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, defs[i].id, k.slider);
    }

    static const Def sw[] = { { "mode", "TALKBOX" }, { "saw", "INT. SAW" }, { "hw", "16 BIT" } };
    for (size_t i = 0; i < switches.size(); ++i)
    {
        auto& s = switches[i];
        s.button.setButtonText (sw[i].name);
        addAndMakeVisible (s.button);
        if (i == 0)
        {
            // 3-position mode selector: click cycles TalkBox -> NuVo -> Vocoder
            s.button.onClick = [this]
            {
                const int cur = (int) proc.apvts.getRawParameterValue ("mode")->load();
                if (auto* p = proc.apvts.getParameter ("mode"))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost ((float) ((cur + 1) % 3) / 2.0f);
                    p->endChangeGesture();
                }
            };
        }
        else
        {
            s.att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, sw[i].id, s.button);
        }
    }

    keyboard.setWantsKeyboardFocus (false);
    keyboard.setLowestVisibleKey (48);
    keyboard.setKeyWidth (20.f);
    keyboard.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, cream);
    keyboard.setColour (juce::MidiKeyboardComponent::blackNoteColourId, Colour (0xff1c1713));
    keyboard.setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, Colour (0xff6e6254));
    keyboard.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, amber.withAlpha (0.25f));
    keyboard.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, orange.withAlpha (0.7f));
    keyboard.setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::black.withAlpha (0.4f));
    addAndMakeVisible (keyboard);

    setResizable (true, true);
    setResizeLimits (540, 375, 1440, 1000);
    getConstrainer()->setFixedAspectRatio (720.0 / 500.0);
    setSize (720, 500);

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

    const int m = (int) proc.apvts.getRawParameterValue ("mode")->load();
    switches[0].button.setButtonText (m == 0 ? "TALKBOX" : (m == 1 ? "NUVO" : "VOCODER"));
    switches[0].button.setToggleState (true, juce::dontSendNotification);

    repaint (headerArea);
}

//==============================================================================
void TalkerEditor::resized()
{
    const float s = (float) getWidth() / 720.f;
    auto b = getLocalBounds();

    const int wood = (int) (18.f * s);
    b.removeFromLeft (wood);
    b.removeFromRight (wood);

    headerArea = b.removeFromTop ((int) (84.f * s));

    keyboard.setBounds (b.removeFromBottom ((int) (78.f * s)).reduced ((int) (10.f * s), (int) (8.f * s)));
    keyboard.setKeyWidth (20.f * s);

    const auto grid = b.reduced ((int) (8.f * s), (int) (2.f * s));
    const int rowH = grid.getHeight() / 3;
    const int colW = grid.getWidth() / 5;
    midY = grid.getY() + rowH;

    auto cell = [&] (int col, int row)
    {
        return Rectangle<int> (grid.getX() + col * colW, grid.getY() + row * rowH, colW, rowH)
                   .reduced ((int) (4.f * s));
    };

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto c = cell ((int) (i % 5), (int) (i / 5));
        auto& k = knobs[i];
        k.label.setFont (sansBold (11.5f * s));
        k.label.setBounds (c.removeFromTop ((int) (18.f * s)));
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, (int) (84.f * s), (int) (16.f * s));
        k.slider.setBounds (c);
    }

    // three switches in the bottom row (columns 3-5)
    for (size_t i = 0; i < switches.size(); ++i)
        switches[i].button.setBounds (cell ((int) (2 + i), 2).reduced ((int) (2.f * s), (int) (10.f * s)));
}

//==============================================================================
void TalkerEditor::paint (Graphics& g)
{
    const float s = (float) getWidth() / 720.f;
    const auto all = getLocalBounds().toFloat();
    const float wood = 18.f * s;

    g.fillAll (Colour (0xff120f0c));

    // walnut side cheeks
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

    // faceplate
    const auto face = all.reduced (wood, 0.f);
    g.setGradientFill (juce::ColourGradient (Colour (0xff35302b), 0.f, face.getY(),
                                             Colour (0xff1a1613), 0.f, face.getBottom(), false));
    g.fillRect (face);
    g.setColour (Colour (0xff7a6d5c).withAlpha (0.55f));
    g.drawRect (face.reduced (4.f * s), 1.2f);

    // header: title
    const auto h = headerArea.toFloat();
    const auto titleArea = Rectangle<float> (h.getX() + 22.f * s, h.getY() + 6.f * s, 320.f * s, 54.f * s);
    g.setFont (serifTitle (46.f * s));
    g.setColour (orange.withAlpha (0.85f));
    g.drawText ("Talker", titleArea.translated (2.f * s, 2.f * s), juce::Justification::centredLeft, false);
    g.setColour (cream);
    g.drawText ("Talker", titleArea, juce::Justification::centredLeft, false);

    g.setFont (sansBold (10.f * s).withExtraKerningFactor (0.25f));
    g.setColour (amber.withAlpha (0.9f));
    g.drawText ("LPC + BANDBANK  -  TALKBOX / NUVO / VOCODER",
                Rectangle<float> (h.getX() + 24.f * s, h.getY() + 58.f * s, 320.f * s, 14.f * s),
                juce::Justification::centredLeft, false);

    // header: lamps + level bar
    const float lampR = 9.f * s;
    const float lx1 = h.getRight() - 150.f * s, lx2 = h.getRight() - 78.f * s, ly = h.getY() + 26.f * s;
    drawLamp (g, { lx1, ly }, lampR, Colour (0xff7bd34a), voiced);
    drawLamp (g, { lx2, ly }, lampR, Colour (0xffe0412a), unvoiced);

    g.setFont (sansBold (8.5f * s).withExtraKerningFactor (0.15f));
    g.setColour (cream.withAlpha (0.75f));
    g.drawText ("VOICED",   Rectangle<float> (lx1 - 34.f * s, ly + 14.f * s, 68.f * s, 12.f * s), juce::Justification::centred, false);
    g.drawText ("UNVOICED", Rectangle<float> (lx2 - 34.f * s, ly + 14.f * s, 68.f * s, 12.f * s), juce::Justification::centred, false);

    const int segs = 12;
    const float bx = h.getRight() - 176.f * s, by = h.getY() + 58.f * s, bw = 72.f * s, bh = 9.f * s;
    auto levelBar = [&] (float val, float x)
    {
        for (int i = 0; i < segs; ++i)
        {
            const auto seg = Rectangle<float> (x + (float) i * (bw / segs), by, bw / segs - 2.f * s, bh);
            const Colour col = i < 8 ? amber : (i < 10 ? Colour (0xffe0652a) : Colour (0xffc9261e));
            const bool lit = val * (float) segs > (float) i + 0.5f;
            g.setColour (lit ? col : col.withAlpha (0.14f));
            g.fillRoundedRectangle (seg, 1.5f * s);
        }
    };
    levelBar (lvl, bx);
    levelBar (carr, bx + 78.f * s);
    g.setFont (sansBold (8.f * s).withExtraKerningFactor (0.15f));
    g.setColour (cream.withAlpha (0.6f));
    g.drawText ("VOICE",   Rectangle<float> (bx, by + 11.f * s, bw, 11.f * s), juce::Justification::centredLeft, false);
    g.drawText ("CARRIER", Rectangle<float> (bx + 78.f * s, by + 11.f * s, bw + 10.f * s, 11.f * s), juce::Justification::centredLeft, false);

    // grooves
    auto groove = [&] (float y)
    {
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.drawLine (face.getX() + 10.f * s, y, face.getRight() - 10.f * s, y, 1.4f);
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.drawLine (face.getX() + 10.f * s, y + 1.5f, face.getRight() - 10.f * s, y + 1.5f, 1.f);
    };
    groove ((float) headerArea.getBottom());
    groove ((float) midY);
    groove ((float) keyboard.getY() - 8.f * s);
}
