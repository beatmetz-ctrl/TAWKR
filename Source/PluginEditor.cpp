#include "PluginEditor.h"
#include "BinaryData.h"   // Campana.otf + BarlowSemiCondensed-SemiBold.ttf (TalkerData)
#include <cmath>

using juce::Colour;
using juce::Graphics;
using juce::Rectangle;

namespace
{
    const Colour cream  { 0xfff2e3c2 };
    const Colour amber  { 0xffe8a33d };
    const Colour orange { 0xffd9531e };
    const Colour ink    { 0xff3f2d16 };    // warmes dunkles Lettering auf hellem Holz
    const Colour faceCol  { 0xffffffcc };  // Plattenfarbe Holz #ffffcc
    const Colour sideCol1 { 0xfff6efc0 };  // Seitenbretter: etwas dunkler
    const Colour sideCol2 { 0xffe5d894 };
    const Colour grainCol { 0xff8a6b34 };  // Maserung

    // Fonts (OFL, eingebettet per juce_add_binary_data): Campana nur fuer den
    // TAWKR-Titel, Barlow SemiCondensed SemiBold fuer alles Uebrige. Eingebettet,
    // damit die UI auf jedem Rechner identisch aussieht.
    juce::Typeface::Ptr titleTypeface()
    {
        static auto tf = juce::Typeface::createSystemTypefaceFor (
            BinaryData::Campana_otf, BinaryData::Campana_otfSize);
        return tf;
    }

    juce::Typeface::Ptr uiTypeface()
    {
        static auto tf = juce::Typeface::createSystemTypefaceFor (
            BinaryData::BarlowSemiCondensedSemiBold_ttf, BinaryData::BarlowSemiCondensedSemiBold_ttfSize);
        return tf;
    }

    juce::Font sansBold (float h)  { return juce::Font (juce::FontOptions (uiTypeface()).withHeight (h)); }
    juce::Font titleFont (float h) { return juce::Font (juce::FontOptions (titleTypeface()).withHeight (h)); }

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

            g.setColour (Colour (0xff0d0f11).withAlpha (0.85f));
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

    // brushed-metal face for the toggle buttons: silver when off, red (#cc0000) when on
    void drawBrushedFace (Graphics& g, juce::Rectangle<float> r, bool on, bool highlighted)
    {
        g.setGradientFill (juce::ColourGradient (Colour (on ? 0xffd23030 : 0xffe6e6e6), r.getX(), r.getY(),
                                                 Colour (on ? 0xff8f0505 : 0xffa4a4a4), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 4.f);

        g.saveState();
        g.reduceClipRegion (r.toNearestInt());   // fine horizontal brushing
        for (float y = r.getY() + 1.5f; y < r.getBottom() - 1.f; y += 2.5f)
        {
            g.setColour (juce::Colours::black.withAlpha (0.07f));
            g.drawLine (r.getX() + 2.f, y, r.getRight() - 2.f, y, 0.8f);
            g.setColour (juce::Colours::white.withAlpha (0.06f));
            g.drawLine (r.getX() + 2.f, y + 0.8f, r.getRight() - 2.f, y + 0.8f, 0.8f);
        }
        g.restoreState();

        g.setColour (Colour (0xff1c1c1c).withAlpha (0.85f));
        g.drawRoundedRectangle (r, 4.f, 1.1f);
        if (highlighted && ! on)
        {
            g.setColour (juce::Colours::white.withAlpha (0.35f));
            g.drawRoundedRectangle (r.reduced (1.f), 4.f, 0.8f);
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

    drawLedRing (g, c, R * 0.715f, R * 0.085f, startA, endA, pos, 21,
                 Colour (0xffcccccc), Colour (0xffcc0000));   // aus silbergrau, voll aufgedreht knallrot

    const float knobR = R * 0.54f;   // slightly smaller: room for the LED ring

    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (Rectangle<float> (knobR * 2.15f, knobR * 2.15f).withCentre ({ c.x, c.y + size * 0.03f }));

    g.setGradientFill (juce::ColourGradient (Colour (0xff565a5c), c.x, c.y - knobR,
                                             Colour (0xff131415), c.x, c.y + knobR, false));
    g.fillEllipse (Rectangle<float> (knobR * 2.f, knobR * 2.f).withCentre (c));

    const float capR = knobR * 0.90f;   // graphite body, one dark glossy cap

    g.setGradientFill (juce::ColourGradient (Colour (0xff3e4245), c.x - capR * 0.4f, c.y - capR,
                                             Colour (0xff0a0b0c), c.x + capR * 0.3f, c.y + capR, true));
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
    // winziger blanker Knopf: kein Text, keine Lampe - die Beschriftung sitzt
    // als Label darunter, der Zustand zeigt sich nur Silber -> #cc0000
    drawBrushedFace (g, b.getLocalBounds().toFloat().reduced (2.f), b.getToggleState(), highlighted);
}

//==============================================================================
//==============================================================================
TalkerEditor::TalkerEditor (TalkerAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      keyboard (p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setLookAndFeel (&laf);

    struct Def { const char* id; const char* name; };
    static const Def defs[] = { { "voice", "VOICE" }, { "source", "SOURCE" }, { "drive", "DRIVE" },
                                { "sat", "SAT" }, { "high", "SIBILANTS" }, { "out", "OUT" } };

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

    // [0] V BYPASS: geformter Carrier direkt auf den Ausgang (Synth als reiner Synth)
    switches[0].att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        proc.apvts, "voiceBypass", switches[0].button);

    // [1] S BYPASS: trockene Stimme durch
    switches[1].att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        proc.apvts, "bypass", switches[1].button);

    // [2] INTERN / [3] EXTERN: exklusive Carrier-Quelle
    switches[2].att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        proc.apvts, "synth", switches[2].button);
    switches[3].att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        proc.apvts, "extern", switches[3].button);

    // [4] MONOPHON: internes Synth mit Lowest-Note-Priority (siehe PolySaw)
    switches[4].att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        proc.apvts, "mono", switches[4].button);

    // [5] CHORUS: Juno-artiger Fix-Chorus, nur AN/AUS
    switches[5].att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        proc.apvts, "chorus", switches[5].button);

    // die Knuepfe selbst bleiben blank (winzig), die Beschriftung sitzt darunter;
    // der Button-Text dient nur der Barrierefreiheit
    static const char* const swNames[6] = { "V BYPASS", "S BYPASS", "INTERN", "EXTERN", "MONOPHON", "CHORUS" };
    for (size_t i = 0; i < switches.size(); ++i)
    {
        switches[i].button.setButtonText (swNames[i]);
        addAndMakeVisible (switches[i].button);
        switches[i].label.setText (swNames[i], juce::dontSendNotification);
        switches[i].label.setJustificationType (juce::Justification::centred);
        switches[i].label.setColour (juce::Label::textColourId, ink);
        switches[i].label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (switches[i].label);
    }

    // INTERN und EXTERN schliessen sich gegenseitig aus (reagiert nur auf "an")
    switches[2].button.onStateChange = [this]
    {
        if (switches[2].button.getToggleState())
            if (auto* p = proc.apvts.getParameter ("extern"))
                p->setValueNotifyingHost (0.f);
    };
    switches[3].button.onStateChange = [this]
    {
        if (switches[3].button.getToggleState())
            if (auto* p = proc.apvts.getParameter ("synth"))
                p->setValueNotifyingHost (0.f);
    };

    keyboard.setWantsKeyboardFocus (false);
    keyboard.setLowestVisibleKey (36);
    keyboard.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, Colour (0xfff4f0e4));
    keyboard.setColour (juce::MidiKeyboardComponent::blackNoteColourId, Colour (0xff141414));
    keyboard.setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, Colour (0xff8a744e));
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

    repaint (headerArea);
}

void TalkerEditor::resized()
{
    const float s = (float) getWidth() / 640.f;
    auto b = getLocalBounds();

    const int wood = (int) (18.f * s);
    b.removeFromLeft (wood);
    b.removeFromRight (wood);

    headerArea = b.removeFromTop ((int) (64.f * s));
    keyboard.setBounds (b.removeFromBottom ((int) (120.f * s)).reduced ((int) (10.f * s), (int) (8.f * s)));
    keyboard.setKeyWidth (22.f * s);

    auto grid = b.reduced ((int) (10.f * s), (int) (2.f * s));
    auto switchRow = grid.removeFromBottom ((int) (32.f * s));

    const int colW = grid.getWidth() / 6;
    // Dial maximal gross (breitenlimitiert), Label/Readout direkt dran, Block vertikal zentriert
    const int labelH = (int) (13.f * s);
    const int txtH   = (int) (13.f * s);   // Readout direkt am Dial gezogen
    const int dialD  = juce::jmin (colW - (int) (6.f * s), grid.getHeight() - labelH - txtH);
    const int blockH = labelH + dialD + txtH;
    const int yOff   = (grid.getHeight() - blockH) * 3 / 4;   // Block naeher an den Knuepfen (Abstand halbiert)
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto c = Rectangle<int> (grid.getX() + (int) i * colW, grid.getY() + yOff, colW, blockH)
                     .reduced ((int) (3.f * s), 0);
        auto& k = knobs[i];
        k.label.setFont (sansBold (10.5f * s));
        k.label.setColour (juce::Label::textColourId, ink);
        k.label.setBounds (c.removeFromTop (labelH));   // Headline direkt am Dial
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, (int) (74.f * s), txtH);
        k.slider.setBounds (c);   // Dial fuellt die Zelle, Readout sitzt direkt unterm Dial
    }

    // Knuepfe: halbe Hoehe x halbe Breite, blank (Zustand = Silber/#cc0000),
    // Beschriftung als Label direkt darunter
    // Knuepfe: blank, 25 % schmaler als die 4er-Variante, einer je Knopf-Spalte;
    // Beschriftung als Label direkt darunter
    const int colW6 = grid.getWidth() / 6;      // gleiche Spalten wie die Drehregler
    const int bw = colW6 / 2;                   // 25 % schmaler als der 4er-Wert
    const int bh = (int) (16.f * s);            // halbe Hoehe
    const int labH = (int) (12.f * s);
    for (size_t i = 0; i < switches.size(); ++i)
    {
        const int cx = grid.getX() + (int) i * colW6 + colW6 / 2;
        switches[i].label.setFont (sansBold (9.5f * s));
        switches[i].label.setBounds (grid.getX() + (int) i * colW6,
                                     switchRow.getBottom() - labH, colW6, labH);
        switches[i].button.setBounds (juce::Rectangle<int> (bw, bh)
            .withCentre (juce::Point<int> (cx, switchRow.getBottom() - labH - bh / 2)));
    }
}

void TalkerEditor::paint (Graphics& g)
{
    const float s = (float) getWidth() / 640.f;
    const auto all = getLocalBounds().toFloat();
    const float wood = 18.f * s;

    g.fillAll (Colour (0xff120f0c));

    // wood grain: a gently waving line across (or down) the panel
    auto woodGrain = [&] (juce::Random& rnd, Rectangle<float> r, bool vertical)
    {
        juce::Path grain;
        if (vertical)
        {
            grain.startNewSubPath (r.getX(), r.getY());
            for (float y = r.getY(); y < r.getBottom(); y += 30.f * s)
                grain.lineTo (r.getX() + (rnd.nextFloat() - 0.5f) * 4.f * s, y);
            grain.lineTo (r.getX(), r.getBottom());
        }
        else
        {
            grain.startNewSubPath (r.getX(), r.getY());
            for (float x = r.getX(); x < r.getRight(); x += 30.f * s)
                grain.lineTo (x, r.getY() + (rnd.nextFloat() - 0.5f) * 4.f * s);
            grain.lineTo (r.getRight(), r.getY());
        }
        g.setColour (grainCol.withAlpha (0.08f + 0.14f * rnd.nextFloat()));
        g.strokePath (grain, juce::PathStrokeType ((0.6f + rnd.nextFloat() * 1.4f) * s,
                                                   juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    auto drawWood = [&] (juce::Random& rnd, Rectangle<float> r)   // hell getoente Seitenbretter, vertikale Maserung
    {
        g.setGradientFill (juce::ColourGradient (sideCol1, r.getX(), 0.f, sideCol2, r.getRight(), 0.f, false));
        g.fillRect (r);
        for (float x = r.getX() + 1.f * s; x < r.getRight(); x += 3.f * s)
            woodGrain (rnd, Rectangle<float> (x, r.getY(), 0.f, r.getHeight()), true);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.drawRect (r, 1.f);
    };
    juce::Random rndWood (42);
    drawWood (rndWood, all.withWidth (wood));
    drawWood (rndWood, all.withLeft (all.getRight() - wood));

    const auto face = all.reduced (wood, 0.f);
    g.setColour (faceCol);   // Holzplatte #ffffcc
    g.fillRect (face);
    {   // horizontale Holzmaserung ueber die ganze Platte
        juce::Random rnd (7);
        for (float y = face.getY() + 2.f * s; y < face.getBottom(); y += 3.f * s)
            woodGrain (rnd, Rectangle<float> (face.getX(), y, face.getWidth(), 0.f), false);
    }
    g.setColour (ink.withAlpha (0.30f));
    g.drawRect (face.reduced (4.f * s), 1.2f);

    // header
    const auto h = headerArea.toFloat();
    const auto titleArea = Rectangle<float> (h.getX() + 18.f * s, h.getY() + 2.f * s, 340.f * s, 60.f * s);
    g.setFont (titleFont (55.f * s));   // Campana, gefuellt (kein Outline mehr), ~30 % groesser
    g.setColour (ink);
    g.drawText ("TAWKR", titleArea, juce::Justification::centredLeft, false);

    // Pegel-Kasten: schwarze Segment-Anzeige; die 3 LEDs als Kaestchen derselben
    // Anzeige-Familie (VOICED gruen / UNVOICED rot / CARRIER amber)
    const auto box = Rectangle<float> (h.getRight() - 238.f * s, h.getY() + 6.f * s, 226.f * s, 52.f * s);
    g.setColour (Colour (0xff0d0a08));
    g.fillRoundedRectangle (box, 3.f * s);
    g.setColour (juce::Colours::white.withAlpha (0.13f));
    g.drawRoundedRectangle (box, 3.f * s, 1.f);

    const float cellW = 62.f * s, cellH = 14.f * s, cellGap = 8.f * s;
    const float cx0 = box.getX() + 12.f * s;
    const float cy = box.getY() + 8.f * s;
    const Colour cellCols[3] = { Colour (0xff9be04a), Colour (0xffe0412a), amber };
    const float cellLit[3] = { voiced, unvoiced, carr > 0.12f ? 1.f : 0.f };
    const char* names[3] = { "VOICED", "UNVOICED", "CARRIER" };

    for (int i = 0; i < 3; ++i)
    {
        const auto cell = Rectangle<float> (cx0 + (float) i * (cellW + cellGap), cy, cellW, cellH);
        g.setColour (Colour (0xff0d0f11));
        g.fillRoundedRectangle (cell, 2.f * s);
        g.setColour (Colour (0xff1c1c1a));
        g.drawRoundedRectangle (cell, 2.f * s, 1.f);
        for (int j = 0; j < 3; ++j)
        {
            const auto seg = Rectangle<float> (cell.getX() + (float) j * (cellW / 3.f) + 1.5f * s,
                                               cell.getY() + 3.f * s, cellW / 3.f - 3.f * s, cellH - 6.f * s);
            const bool lit = cellLit[i] * 3.f > (float) j + 0.35f;
            g.setColour (cellCols[i].withAlpha (lit ? 0.92f : 0.10f));
            g.fillRoundedRectangle (seg, 1.5f * s);
            if (lit)
            {
                g.setColour (cellCols[i].withAlpha (0.22f));
                g.fillRoundedRectangle (seg.expanded (1.6f * s), 2.f * s);
            }
        }
        g.setFont (sansBold (7.5f * s).withExtraKerningFactor (0.08f));
        g.setColour (juce::Colours::white.withAlpha (0.72f));
        g.drawText (names[i], Rectangle<float> (cell.getX(), cell.getBottom() + 2.f * s, cellW, 10.f * s),
                    juce::Justification::centred, false);
    }

    // voice level bar im selben Kasten
    const int segs = 12;
    const float bx = cx0, bw = 3.f * cellW + 2.f * cellGap, by = box.getBottom() - 13.f * s;
    for (int i = 0; i < segs; ++i)
    {
        const auto seg = Rectangle<float> (bx + (float) i * (bw / segs), by, bw / segs - 2.f * s, 8.f * s);
        const Colour col = i < 7 ? Colour (0xffeebf56) : (i < 10 ? Colour (0xffe8a33d) : Colour (0xffc9261e));
        g.setColour (lvl * (float) segs > (float) i + 0.5f ? col : col.withAlpha (0.12f));
        g.fillRoundedRectangle (seg, 1.5f * s);
    }

}


