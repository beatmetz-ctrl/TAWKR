#include "PluginEditor.h"
#include "BinaryData.h"   // Campana.otf + BarlowSemiCondensed-SemiBold.ttf (TalkerData)
#include <cmath>
#include <map>

using juce::Colour;
using juce::Graphics;
using juce::Rectangle;

namespace
{
    const Colour amber  { 0xffe8a33d };
    const Colour orange { 0xffd9531e };
    const Colour ink    { 0xff3a2a1d };    // warmes dunkles Lettering (deal8)

    // v0.8.3: deal8-CI -- Flaechen-Verlauf, Palette der Farb-Linie oben und
    // Akzentfarben der bunten Knobs, 1:1 aus Deal8 uebernommen.
    const Colour panelTop    { 0xffe9e0c6 };
    const Colour panelBottom { 0xffcfc3a1 };
    const Colour orangeCol   { 0xffd9622b };
    const Colour brownCol    { 0xff6b3a1e };
    const Colour mustardCol  { 0xffd9a52b };
    const Colour redCol      { 0xffb8402a };
    const Colour silverCol   { 0xffcfc8b4 };
    const Colour tealCol     { 0xff4a9a8c };
    const Colour purpleCol   { 0xff8a5fa8 };
    // v0.9: neue Knob-Akzente (nicht in der deal8-Palette): Hellblau fuer VOICE + sechs neue
    const Colour skyCol      { 0xff6fb7e6 };
    const Colour greenCol    { 0xff4f9a4a };
    const Colour limeCol     { 0xffc2d23a };
    const Colour pinkCol     { 0xffe07aa6 };
    const Colour indigoCol   { 0xff4b55b0 };
    const Colour wineCol     { 0xff9c2f5f };
    const Colour mintCol     { 0xff7fd1b0 };

    // v0.9: gemeinsame Geometrie (resized + LookAndFeel + paint muessen dasselbe wissen)
    float knobRadius (float m)   { return 0.72f * juce::jmax (10.f, m * 0.5f - 15.f); }
    float dotRingR  (float r)    { return r + 8.f; }                       // LED-Ring, eng am Knob
    float dotRadius (float r)    { return juce::jmax (1.3f, r * 0.085f); }
    float ringExtent (float r)   { return dotRingR (r) + dotRadius (r) * 2.5f; }
    float dialBelow  (float r)   { return r + 5.f; }                       // unter dem Knob ist der Ring offen -> Readout rueckt hoch

    // v0.9: weicher Glow, Verlauf rot (innen) -> orange -> gelb (aussen) -> transparent
    void glowDot (Graphics& g, juce::Point<float> d, float dotR, float lit)
    {
        const float R = dotR * 3.8f;
        juce::ColourGradient gr (Colour (0xffcc0000).withAlpha (0.60f * lit), d.x, d.y,
                                 Colour (0xffffd040).withAlpha (0.f), d.x + R, d.y, true);
        gr.addColour (0.30, Colour (0xffe03a08).withAlpha (0.40f * lit));
        gr.addColour (0.62, Colour (0xfff58a1e).withAlpha (0.16f * lit));
        gr.addColour (0.85, Colour (0xffffc030).withAlpha (0.05f * lit));
        g.setGradientFill (gr);
        g.fillEllipse (Rectangle<float> (2.f * R, 2.f * R).withCentre (d));
        const float a = 0.30f + 0.70f * lit;   // Kern: roter LED-Punkt, kleiner Highlight
        juce::ColourGradient core (Colour (0xffee4020).withAlpha (a), d.x - dotR * 0.3f, d.y - dotR * 0.3f,
                                   Colour (0xffcc0000).withAlpha (a), d.x + dotR, d.y + dotR, true);
        g.setGradientFill (core);
        g.fillEllipse (Rectangle<float> (2.f * dotR, 2.f * dotR).withCentre (d));
    }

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

    // v0.8.3: deal8-CI -- dunkle Walnuss-Planke mit Maserung und Glanz-Sweep,
    // 1:1 aus Deal8 uebernommen (Seeds 11/23 wie im Original).
    void paintWood (juce::Graphics& g, juce::Rectangle<float> r, int seed)
    {
        juce::ColourGradient base (juce::Colour (0xff2b170c), r.getX(), 0.0f,
                                   juce::Colour (0xff4a2a14), r.getRight(), 0.0f, false);
        base.addColour (0.5, juce::Colour (0xff6a3d1e));
        g.setGradientFill (base);
        g.fillRect (r);

        g.saveState();
        g.reduceClipRegion (r.toNearestInt());

        juce::Random rnd (seed);

        for (int i = 0; i < 80; ++i)
        {
            const float x = r.getX() + rnd.nextFloat() * r.getWidth();

            juce::Path p;
            p.startNewSubPath (x, r.getY());
            p.quadraticTo (x + (rnd.nextFloat() - 0.5f) * 12.0f, r.getCentreY(),
                x + (rnd.nextFloat() - 0.5f) * 8.0f, r.getBottom());

            if (rnd.nextBool())
                g.setColour (juce::Colour (0xff180b04).withAlpha (0.12f + 0.22f * rnd.nextFloat()));
            else
                g.setColour (juce::Colour (0xffa86a34).withAlpha (0.10f + 0.10f * rnd.nextFloat()));

            g.strokePath (p, juce::PathStrokeType (0.5f + rnd.nextFloat() * 1.4f));
        }

        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.14f), r.getX(), 0.0f,
            juce::Colours::transparentWhite, r.getRight(), 0.0f, false));
        g.fillRect (r);

        g.restoreState();
    }

    // brushed-metal face for the toggle buttons: silver when off, red (#cc0000) when on
    void drawBrushedFace (Graphics& g, juce::Rectangle<float> r, bool on, bool highlighted)
    {
        // v0.8.4: roter Glow um den angeschalteten Knopf (deal8-PageTab-Muster
        // in Rot); die Knopf-Komponente hat dafuer Glow-Rand in resized()
        if (on)
        {
            const int   L    = 16;
            const float eMax = r.getHeight() * 0.36f;
            for (int k = L; k >= 1; --k)   // v0.9: viele flache Schichten -> weich ausfadender Glow
            {
                const float t = (float) k / (float) L;
                g.setColour (Colour (0xffcc0000).interpolatedWith (Colour (0xffffc030), juce::jmin (1.f, t * 1.2f))   // innen rot -> aussen gelb
                                 .withAlpha (0.075f * std::pow (1.f - t, 1.6f) + 0.004f));
                g.fillRoundedRectangle (r.expanded (t * eMax), 4.f + t * eMax);
            }
        }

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
// v0.9.2: Knob = Holzrand + schwarzer Skirt + gedaempfte Metallkappe + ein Zeigerstrich.
// Der drehende Teil wird pro Knob-Groesse/Farbe EINMAL in ein Bild gerendert und beim Zeichnen
// nur gedreht; Licht (Vignette, Kegel-Glanz der Kappe) liegt statisch darueber und dreht nicht mit.
namespace
{
    juce::Image makeKnobLayer (int px, float S, Colour tint)
    {
        juce::Image img (juce::Image::ARGB, px, px, true);
        juce::Graphics g (img);
        g.addTransform (juce::AffineTransform::scale ((float) px / S));

        const float rho = S * 0.5f - 0.5f;
        const juce::Point<float> c (S * 0.5f, S * 0.5f);
        const float rs = rho * 0.93f;     // schwarzer Skirt
        const float rc = rho * 0.58f;     // Metallkappe

        juce::Path whole;
        whole.addEllipse (c.x - rho, c.y - rho, 2.f * rho, 2.f * rho);
        g.reduceClipRegion (whole);

        // Holzrand (Walnuss wie die Seitenpanele), leicht nachgedunkelt
        paintWood (g, juce::Rectangle<float> (c.x - rho, c.y - rho, 2.f * rho, 2.f * rho), 11);
        g.setColour (juce::Colours::black.withAlpha (0.20f));
        g.fillEllipse (c.x - rho, c.y - rho, 2.f * rho, 2.f * rho);

        // Skirt: verblichenes Schwarz
        g.setGradientFill (juce::ColourGradient (Colour (0xff34302b), c.x - rs * 0.5f, c.y - rs * 0.6f,
                                                 Colour (0xff0e0d0b), c.x + rs * 0.7f, c.y + rs * 0.8f, false));
        g.fillEllipse (c.x - rs, c.y - rs, 2.f * rs, 2.f * rs);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawEllipse (c.x - rs, c.y - rs, 2.f * rs, 2.f * rs, 0.8f);

        // Metallkappe: Farbe gedaempft (weniger Saettigung, etwas dunkler)
        g.setColour (tint.interpolatedWith (Colour (0xff9a968c), 0.28f).withMultipliedBrightness (0.92f));
        g.fillEllipse (c.x - rc, c.y - rc, 2.f * rc, 2.f * rc);
        g.setColour (juce::Colours::black.withAlpha (0.50f));
        g.drawEllipse (c.x - rc + 0.5f, c.y - rc + 0.5f, 2.f * rc - 1.f, 2.f * rc - 1.f, 1.f);

        // Zeiger (zeigt im Layer nach oben, gedreht wird beim Zeichnen): vergilbtes Creme
        juce::Path pointer;
        pointer.startNewSubPath (c.x, c.y - rho * 0.68f);
        pointer.lineTo          (c.x, c.y - rho * 0.88f);
        const float w = juce::jmax (1.6f, rho * 0.115f);
        g.setColour (juce::Colours::black.withAlpha (0.40f));
        g.strokePath (pointer, juce::PathStrokeType (w + 0.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                      juce::AffineTransform::translation (0.5f, 0.7f));
        g.setColour (Colour (0xffd8ceac));
        g.strokePath (pointer, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return img;
    }
}

RetroLookAndFeel::RetroLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, ink);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, ink);
}


// v0.9.3: direct vector knob body (no cached image layer -- the cached ARGB layer
// came out half transparent in the host). Wood rim, black skirt, muted metal cap,
// one cream pointer (the only part that rotates).
namespace
{
    void drawKnobBodyDirect (juce::Graphics& g, juce::Point<float> c, float r, float angle, juce::Colour tint)
    {
        const float rho = r - 0.5f;
        const float rs = rho * 0.93f;
        const float rc = rho * 0.58f;

        juce::Path whole;
        whole.addEllipse (c.x - rho, c.y - rho, 2.f * rho, 2.f * rho);

        g.saveState();
        g.reduceClipRegion (whole);

        // wood rim: opaque walnut gradient + fine grain (static)
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a2010), c.x - rho, c.y,
                                                 juce::Colour (0xff5a3319), c.x + rho, c.y, false));
        g.fillEllipse (c.x - rho, c.y - rho, 2.f * rho, 2.f * rho);

        juce::Random rnd (11);
        for (int i = 0; i < 22; ++i)
        {
            const float x = c.x - rho + rnd.nextFloat() * 2.f * rho;
            juce::Path p;
            p.startNewSubPath (x, c.y - rho);
            p.quadraticTo (x + (rnd.nextFloat() - 0.5f) * 5.f, c.y, x + (rnd.nextFloat() - 0.5f) * 4.f, c.y + rho);
            g.setColour (rnd.nextBool() ? juce::Colour (0xff180b04).withAlpha (0.25f)
                                        : juce::Colour (0xffa86a34).withAlpha (0.16f));
            g.strokePath (p, juce::PathStrokeType (0.6f + rnd.nextFloat() * 0.8f));
        }
        g.restoreState();

        // skirt
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff34302b), c.x - rs * 0.5f, c.y - rs * 0.6f,
                                                 juce::Colour (0xff0e0d0b), c.x + rs * 0.7f, c.y + rs * 0.8f, false));
        g.fillEllipse (c.x - rs, c.y - rs, 2.f * rs, 2.f * rs);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawEllipse (c.x - rs, c.y - rs, 2.f * rs, 2.f * rs, 0.8f);

        // cap
        g.setColour (tint.interpolatedWith (juce::Colour (0xff9a968c), 0.28f).withMultipliedBrightness (0.92f));
        g.fillEllipse (c.x - rc, c.y - rc, 2.f * rc, 2.f * rc);
        g.setColour (juce::Colours::black.withAlpha (0.50f));
        g.drawEllipse (c.x - rc + 0.5f, c.y - rc + 0.5f, 2.f * rc - 1.f, 2.f * rc - 1.f, 1.f);

        // pointer (rotated)
        juce::Path pointer;
        pointer.startNewSubPath (c.x, c.y - rho * 0.68f);
        pointer.lineTo          (c.x, c.y - rho * 0.88f);
        const float w = juce::jmax (1.6f, rho * 0.115f);
        const auto rot = juce::AffineTransform::rotation (angle, c.x, c.y);
        g.setColour (juce::Colours::black.withAlpha (0.40f));
        g.strokePath (pointer, juce::PathStrokeType (w + 0.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                      rot.translated (0.5f, 0.7f));
        g.setColour (juce::Colour (0xffd8ceac));
        g.strokePath (pointer, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), rot);
    }
}

void RetroLookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                                         float startA, float endA, juce::Slider& slider)
{
    // v0.8.3: bunte deal8-Knobs -- dunkler Koerper, Tick-Ring aussen und ein
    // pro Regler eigenes Akzent-Kapell (ueber thumbColourId). 1:1 aus Deal8.
    // v0.8.4: Body 20 % kleiner im Durchmesser; der gewonnene Platztraegt dem
    // LED-Dot-Ring Rechnung (siehe unten).
    // v0.8.5: Body weitere 10 % kleiner (0.72); Dial-Zentrum sitzt tiefer im
    // Feld, damit der Abstand Dial <-> Readout etwa halbiert wird (Readout
    // rueckt an die Knobs ran, Knobs <-> Knuepfe bleibt unveraendert).
    const float textH = (float) juce::jmax (13, slider.getTextBoxHeight());
    const float knobH = (float) h - textH;
    const float r = (float) slider.getProperties().getWithDefault ("rad", knobRadius (juce::jmin ((float) w, knobH)));
    const auto c = juce::Point<float> ((float) x + (float) w * 0.5f, (float) y + ringExtent (r));   // v0.9: Ring-Oberkante direkt am Feldrand

    const auto  accent = slider.findColour (juce::Slider::thumbColourId);
    const float angle  = startA + pos * (endA - startA);
    const float twoPi  = 6.28318530717958647692f;

    // v0.8.4: LED-Dots um den Knob -- kleine runde Punkte in #cc0000 mit Glow,
    // beleuchtet bis zur Knob-Position (wie der LED-Ring der 0.8.x, aber Dots)
    {
        const int   N    = 21;
        const float rD   = dotRingR (r);   // v0.9: enger, ersetzt den Strich-Ring (entfallen)
        const float dotR = dotRadius (r);
        for (int i = 0; i < N; ++i)
        {
            const float a = startA + (endA - startA) * ((float) i + 0.5f) / (float) N;
            const auto  d = c + juce::Point<float> (std::sin (a), -std::cos (a)) * rD;
            const float lit = juce::jlimit (0.f, 1.f, pos * (float) N - (float) i);

            if (lit < 0.999f)   // aus: dunkel gedimmt
            {
                g.setColour (ink.withAlpha (0.22f));
                g.fillEllipse (juce::Rectangle<float> (dotR * 2.f, dotR * 2.f).withCentre (d));
            }
            if (lit > 0.01f)
                glowDot (g, d, dotR, lit);
        }
    }

    // v0.9.2 Knob: Holzrand + schwarzer Skirt + Metallkappe + ein Zeigerstrich.
    // Weicher Schlagschatten
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillEllipse (c.x - r + 2.5f, c.y - r + 4.f, 2.f * r, 2.f * r);

    drawKnobBodyDirect(g, c, r, angle, accent);

    // statisches Licht (dreht nicht mit): Vignette, Kegel-Glanz der gebuerstete Kappe, Glanzfleck
    g.setGradientFill (juce::ColourGradient (juce::Colours::transparentBlack, c.x - r * 0.2f, c.y - r * 0.25f,
                                             juce::Colours::black.withAlpha (0.32f), c.x - r * 0.2f + r * 1.25f, c.y - r * 0.25f, true));
    g.fillEllipse (c.x - r, c.y - r, 2.f * r, 2.f * r);

    {
        const float rc = r * 0.58f;
        juce::Path cap;
        cap.addEllipse (c.x - rc, c.y - rc, 2.f * rc, 2.f * rc);
        g.saveState();
        g.reduceClipRegion (cap);
        const int W = 48;
        for (int i = 0; i < W; ++i)
        {
            const float a0 = twoPi * (float) i / (float) W - 0.02f;
            const float a1 = twoPi * (float) (i + 1) / (float) W + 0.02f;
            const float v  = std::cos (0.5f * (a0 + a1) - 0.7f);
            juce::Path wedge;
            wedge.startNewSubPath (c);
            wedge.lineTo (c + juce::Point<float> (std::sin (a0), -std::cos (a0)) * rc * 1.2f);
            wedge.lineTo (c + juce::Point<float> (std::sin (a1), -std::cos (a1)) * rc * 1.2f);
            wedge.closeSubPath();
            g.setColour ((v > 0.f ? juce::Colours::white : juce::Colours::black).withAlpha (0.16f * std::abs (v)));
            g.fillPath (wedge);
        }
        g.restoreState();

        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.20f), c.x - rc * 0.45f, c.y - rc * 0.55f,
                                                 juce::Colours::transparentWhite, c.x - rc * 0.45f + rc * 0.6f, c.y - rc * 0.55f, true));
        g.fillEllipse (c.x - rc * 0.85f, c.y - rc * 0.85f, rc * 0.9f, rc * 0.5f);
    }
}

void RetroLookAndFeel::drawToggleButton (Graphics& g, juce::ToggleButton& b, bool highlighted, bool)
{
    // winziger blanker Knopf: kein Text, keine Lampe - die Beschriftung sitzt
    // als Label darunter, der Zustand zeigt sich nur Silber -> #cc0000.
    // v0.8.4: die Knopf-Komponente traegt Glow-Rand (Padding); das gezeichnete
    // Face bleibt gleich gross wie in 0.8.3, der rote Glow leuchtet hinein.
    const float pad = (float) b.getHeight() * 0.21f;
    drawBrushedFace (g, b.getLocalBounds().toFloat().reduced (pad), b.getToggleState(), highlighted);
}

void RetroLookAndFeel::drawLabel (Graphics& g, juce::Label& l)
{
    // v0.8.4: Readouts im deal8-Stil -- schwarzes Feld (#17120e), Haarlinie,
    // gelbe Ziffern (#ffb454). Eigene Labels (Knopf-Beschriftungen etc.)
    // bleiben warm-braun wie bisher.
    if (dynamic_cast<juce::Slider*> (l.getParentComponent()) != nullptr)
    {
        const auto r = l.getLocalBounds().toFloat();
        g.setColour (Colour (0xff17120e));
        g.fillRoundedRectangle (r, 3.f);
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.drawRoundedRectangle (r, 3.f, 1.f);
        g.setFont (sansBold ((float) l.getHeight() * 0.72f));
        g.setColour (Colour (0xffffb454));
        g.drawFittedText (l.getText(), l.getLocalBounds(), juce::Justification::centred, 1);
        return;
    }
    LookAndFeel_V4::drawLabel (g, l);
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
                                { "sat", "SAT" }, { "high", "SIBILANTS" }, { "out", "OUT" },
                                { "release", "CARRIER RELEASE" }, { "glide", "CARRIER GLIDE" },
                                { "tattack", "TRANSIENT ATTACK" }, { "tsustain", "TRANSIENT SUSTAIN" },
                                { "vowel", "VOWEL" }, { "chorusmix", "CHORUS DRY/WET" } };

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto& k = knobs[i];
        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 48, 16);
        k.slider.setRotaryParameters (juce::degreesToRadians (225.f), juce::degreesToRadians (495.f), true);
        k.slider.setColour (juce::Slider::textBoxTextColourId, ink);
        k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        k.slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);

        // v0.8.3: bunte deal8-Knobs -- jeder Regler eine eigene Akzentfarbe
        // (VOICE=Hellblau, SOURCE=Gelb, DRIVE=Rot, SAT=Lila, SIBILANTS=Teal, OUT=Silber)
        // v0.9.2: Metall-Toene der Kappen (werden im Knob-Layer noch gedaempft), je Regler eine eigene Farbe
        // zwoelf bewusst verschiedene Farbfamilien (kein Paar aus aehnlichen Toenen)
        static const Colour knobAccents[12] = {
            Colour (0xff69b9eb),   // VOICE             himmelblau
            Colour (0xffecc43c),   // SOURCE            gelb
            Colour (0xffc8372d),   // DRIVE             rot
            Colour (0xff8c55c8),   // SAT               violett
            Colour (0xff4e525c),   // SIBILANTS         graphit
            Colour (0xffd6d8dc),   // OUT               silber
            Colour (0xff32964b),   // CARRIER RELEASE   gruen
            Colour (0xffe87e23),   // CARRIER GLIDE     orange
            Colour (0xffd73c9b),   // TRANSIENT ATTACK  magenta
            Colour (0xff2d3c96),   // TRANSIENT SUSTAIN marineblau
            Colour (0xff8c5c3a),   // VOWEL             braun
            Colour (0xff1eAAA0) }; // CHORUS DRY/WET    tuerkis
        k.slider.setColour (juce::Slider::thumbColourId, knobAccents[i]);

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

    // INTERN und EXTERN schliessen sich gegenseitig aus UND koennen nie beide
    // aus sein (v0.8.3): schaltet man einen von beiden ab, springt der andere
    // automatisch an. setValueNotifyingHost nur bei echter Aenderung, damit
    // kein Rueckkopplungs-Zirkel entsteht.
    switches[2].button.onStateChange = [this]
    {
        if (auto* other = proc.apvts.getParameter ("extern"))
        {
            const bool on      = switches[2].button.getToggleState();
            const bool otherOn = other->getValue() > 0.5f;

            if (on ? otherOn : ! otherOn)
                other->setValueNotifyingHost (on ? 0.f : 1.f);
        }
    };
    switches[3].button.onStateChange = [this]
    {
        if (auto* other = proc.apvts.getParameter ("synth"))
        {
            const bool on      = switches[3].button.getToggleState();
            const bool otherOn = other->getValue() > 0.5f;

            if (on ? otherOn : ! otherOn)
                other->setValueNotifyingHost (on ? 0.f : 1.f);
        }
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

    // v0.9.1: Logo-Klick -- spielt das eingebettete, gesprochene TAWKR-Sample
    // einmal durch die Voice-Kette (Carrier-Test, siehe PluginProcessor.h)
    addAndMakeVisible (logo);
    logo.onClick = [this] { proc.requestVoiceTest(); };

    setResizable (true, true);
    setResizeLimits (480, 363, 1280, 968);
    getConstrainer()->setFixedAspectRatio (640.0 / 484.0);   // v0.9: zweite Reglerreihe (+54 px; Logo/Meter bleiben frei)
    setSize (640, 484);

    // v0.8.3: Sicherheitsnetz nach dem State-Restore -- INTERN/EXTERN duerfen
    // nie beide aus sein; trifft das doch zu (alter Song-State), erzwingt INTERN.
    if (proc.apvts.getRawParameterValue ("synth")->load() < 0.5f
        && proc.apvts.getRawParameterValue ("extern")->load() < 0.5f)
        if (auto* param = proc.apvts.getParameter ("synth"))
            param->setValueNotifyingHost (1.f);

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
    const float s = (float) getWidth() / 640.f;
    auto smooth = [] (float& cur, float tgt) { cur += (tgt - cur) * 0.35f; };
    smooth (lvl,      proc.meterLevel.load());
    smooth (voiced,   proc.meterVoiced.load());
    smooth (unvoiced, proc.meterUnvoiced.load());
    smooth (carr,     proc.meterCarrier.load());

    repaint (headerArea);
    // v0.9.1: die Meter-Box reicht (nach der Gap-Halbierung) bis ~96 px, der
    // Header hoert bei 74 px auf -- also auch den Streifen darunter zeichnen.
    repaint (juce::Rectangle<int> (0, headerArea.getBottom(), getWidth(),
                                   (int) (30.f * s)));
}

void TalkerEditor::resized()
{
    const float s = (float) getWidth() / 640.f;
    auto b = getLocalBounds();

    const int wood = (int) (18.f * s);
    b.removeFromLeft (wood);
    b.removeFromRight (wood);

    headerArea = b.removeFromTop ((int) (74.f * s));   // v0.8.3: Platz fuer Farb-Linie + groesseres Logo
    auto kbStrip = b.removeFromBottom ((int) (120.f * s));
    auto capRow  = kbStrip.removeFromBottom ((int) (16.f * s));   // v0.9.1: MeatTheBeat-Zeile (paint)
    juce::ignoreUnused (capRow);
    keyboard.setBounds (kbStrip.reduced ((int) (10.f * s), (int) (6.f * s)));
    keyboard.setKeyWidth (22.f * s);

    auto grid = b.reduced ((int) (10.f * s), (int) (2.f * s));
    auto switchRow = grid.removeFromBottom ((int) (36.f * s));   // v0.8.4: 4 px mehr, damit der Knopf-Glow Platz hat

    const int colW = grid.getWidth() / 6;
    // v0.9: zwei Reglerreihen. Zelle = Beschriftung / Dial (eng, nur LED-Ring) / Readout, ohne Luft
    // dazwischen. Beschriftung hat dieselbe Schrift wie der Readout. Untere Reihe sitzt wie bisher
    // direkt ueber den Knuepfen, die obere darueber.
    const int txtH   = juce::jmax (13, (int) (16.f * s));   // Readout- UND Beschriftungs-Hoehe
    const float m    = (float) (colW - (int) (6.f * s));
    const float rad  = knobRadius (m);
    const int   dialH = (int) std::ceil (ringExtent (rad) + dialBelow (rad));
    const int   cellH = txtH + dialH + txtH;
    const int   gap   = (int) (10.f * s);   // Luft zwischen Readout der oberen und Beschriftung der unteren Reihe
    const int   yLow  = grid.getBottom() - (int) (12.f * s) - cellH;   // Knuepfe weiter weg von der unteren Reihe
    const int   yUp   = yLow - gap - cellH;
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        const int col = (int) (i % 6);
        auto c = Rectangle<int> (grid.getX() + col * colW, i < 6 ? yUp : yLow, colW, cellH)
                     .reduced ((int) (3.f * s), 0);
        auto& k = knobs[i];
        k.label.setFont (sansBold ((float) txtH * 0.72f));   // gleiche Schrift wie die Werteanzeige
        k.label.setColour (juce::Label::textColourId, ink);
        k.label.setBounds (c.removeFromTop (txtH));
        k.slider.getProperties().set ("rad", rad);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, (int) (48.f * s), txtH);
        k.slider.setBounds (c);
    }
    const float ext = ringExtent (rad);
    alignL = (float) grid.getX() + (float) colW * 0.5f - ext;                 // aeusserer LED-Ring VOICE
    alignR = (float) grid.getX() + (float) colW * 5.5f + ext;                 // aeusserer LED-Ring OUT

    // v0.9.1: Klick-Flaeche ueber dem Logo (Carrier-Test) -- dieselbe Oberkante
    // wie die Meter-Box (18 px Farb-Linie + 10 px Luft), unten knapp ueber der
    // 1. Knob-Reihe (yUp ~ 152 px), damit die Regler klickbar bleiben.
    logo.setBounds (juce::Rectangle<int> ((int) (alignL + 3.f * s), (int) (28.f * s),
                                          (int) (320.f * s), (int) (110.f * s)));

    // Knuepfe: blank, 25 % schmaler als die 4er-Variante, einer je Knopf-Spalte;
    // Beschriftung als Label direkt darunter.
    // v0.8.4: die Knopf-Komponente ist etwas groesser als ihr Face (Glow-Rand
    // fuer den roten Glow im AN-Zustand)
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
        switches[i].button.setBounds (juce::Rectangle<int> (bw + (int) (12.f * s), bh + (int) (12.f * s))
            .withCentre (juce::Point<int> (cx, switchRow.getBottom() - labH - bh / 2)));
    }
}

void TalkerEditor::paint (Graphics& g)
{
    const float s = (float) getWidth() / 640.f;
    const auto all = getLocalBounds().toFloat();
    const float cheek = 18.f * s;
    const float W = all.getWidth(), H = all.getHeight();

    // v0.8.3: deal8-CI -- dunkle Walnuss-Planken an den Seiten, dazwischen der
    // helle Verlauf; der duenne Innenrahmen der 0.8.x ist entfallen.
    paintWood (g, { 0.f, 0.f, cheek, H }, 11);
    paintWood (g, { W - cheek, 0.f, cheek, H }, 23);

    const auto face = all.reduced (cheek, 0.f);

    g.setGradientFill (juce::ColourGradient (panelTop, 0.f, 0.f, panelBottom, 0.f, H, false));
    g.fillRect (face);

    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.fillRect (face.getX(), 0.f, 2.5f * s, H);
    g.fillRect (face.getRight() - 2.5f * s, 0.f, 2.5f * s, H);
    g.setColour (juce::Colours::white.withAlpha (0.5f));
    g.fillRect (face.getX() + 2.5f * s, 0.f, 1.f * s, H);

    // Farb-Linie oben (deal8): Orange/Braun/Gelb, bündig, so dick wie die Planken
    g.setColour (orangeCol);
    g.fillRect (face.getX() + 2.5f * s, 0.f, face.getWidth() - 5.f * s, 8.f * s);
    g.setColour (brownCol);
    g.fillRect (face.getX() + 2.5f * s, 8.f * s, face.getWidth() - 5.f * s, 4.5f * s);
    g.setColour (mustardCol);
    g.fillRect (face.getX() + 2.5f * s, 12.5f * s, face.getWidth() - 5.f * s, 4.f * s);
    g.setColour (juce::Colours::black.withAlpha (0.25f));
    g.fillRect (face.getX() + 2.5f * s, 16.5f * s, face.getWidth() - 5.f * s, 1.5f * s);

    // header: v0.8.5 -- Logo linksbuendig mit der linksten Knob-Spalte, Meter-
    // Box rechtsbuendig mit der rechten Knob-Spalte.
    // v0.9.1: Gap zur Farb-Linie halbiert (10 px), Logo + Meter-Box teilen sich
    // die Oberkante.
    // v0.9.4-FIX: GlyphArrangement::getBoundingBox liefert die LAYOUT-Box (mit
    // Font-Metrik-Vorlauf ueber den Versalien), nicht die echte Tinte -- der
    // Titel sass dadurch ~7 px zu tief. Die echte Tinte-Oberkante wird deshalb
    // einmal pro Skalierung in ein Probe-Image gerendert und pixelgenau
    // gescannt (erste Zeile mit alpha > 32); die Baseline wird daraus
    // rueckgerechnet. fonttest.cpp prueft das offline als Regression.
    const auto h = headerArea.toFloat();
    const float barH = 18.f * s;
    const float top = h.getY() + barH + 10.f * s;   // gemeinsame Oberkante Logo + Meter-Box
    const float gridX = alignL > 0.f ? alignL : face.getX() + 10.f * s;   // v0.9: Logo buendig mit VOICE
    const float gridR = alignR > 0.f ? alignR : face.getRight() - 10.f * s; // Meter buendig mit OUT

    static float probeS = -1.f, inkOffset = 0.f;
    if (std::abs (s - probeS) > 0.001f)
    {
        const float ref = 120.f;   // Probe-Baseline
        juce::Image probe (juce::Image::ARGB, 400, 200, true);
        {
            juce::Graphics gp (probe);
            juce::GlyphArrangement gpa;
            gpa.addLineOfText (titleFont (85.3f * s), "TAWKR", 10.f, ref);
            gp.setColour (juce::Colours::white);
            gpa.draw (gp);
        }
        int row = 0;
        for (; row < probe.getHeight(); ++row)
        {
            bool hit = false;
            for (int x = 0; x < probe.getWidth(); ++x)
                if (probe.getPixelAt (x, row).getAlpha() > 32) { hit = true; break; }
            if (hit) break;
        }
        inkOffset = (float) row - ref;   // negativ: Tinte beginnt ueber der Baseline
        probeS = s;
    }

    juce::GlyphArrangement title;
    title.addLineOfText (titleFont (85.3f * s), "TAWKR", gridX + 3.f * s, top - inkOffset);
    g.setColour (ink);
    title.draw (g);

    // Pegel-Kasten: schwarze Segment-Anzeige; die 3 LEDs als Kaestchen derselben
    // Anzeige-Familie (VOICED gruen / UNVOICED rot / CARRIER amber)
    const auto box = Rectangle<float> (gridR - 226.f * s, top, 226.f * s, 68.f * s);
    g.setColour (Colour (0xff0d0a08));
    g.fillRoundedRectangle (box, 3.f * s);
    g.setColour (juce::Colours::white.withAlpha (0.13f));
    g.drawRoundedRectangle (box, 3.f * s, 1.f);

    const float cellW = 62.f * s, cellH = 16.f * s, cellGap = 10.f * s;
    const float cx0 = box.getX() + 12.f * s;
    const float cy = box.getY() + 10.f * s;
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
        g.setFont (sansBold (8.5f * s).withExtraKerningFactor (0.08f));
        g.setColour (juce::Colours::white.withAlpha (0.72f));
        g.drawText (names[i], Rectangle<float> (cell.getX(), cell.getBottom() + 2.f * s, cellW, 11.f * s),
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

    // v0.9.1: kleine, mittige MeatTheBeat-Zeile unter dem Keyboard
    g.setFont (sansBold (9.5f * s));
    g.setColour (ink.withAlpha (0.8f));
    g.drawText ("MeatTheBeat", Rectangle<float> (face.getX(), H - 16.f * s, face.getWidth(), 16.f * s),
                juce::Justification::centred, false);
}


