// fonttest: pixel-exakte Regression fuer die Header-Ausrichtung.
// Rendert "TAWKR" (Campana) exakt wie das Plugin (Probe-Render + Pixel-Scan
// der Tinte-Oberkante, dann Baseline-Rueckrechnung) und prueft, dass die erste
// Tinten-Zeile des Logos exakt auf der Oberkante der Meter-Box liegt.
#include <juce_graphics/juce_graphics.h>
#include <juce_events/juce_events.h>
#include <cstdio>
#include <cmath>

static int firstInkRow (const juce::Image& img, int x0, int x1)
{
    for (int y = 0; y < img.getHeight(); ++y)
        for (int x = x0; x < x1; ++x)
            if (img.getPixelAt (x, y).getAlpha() > 32)
                return y;
    return -1;
}

int main()
{
    juce::File f ("Y:/TLKR/Source/fonts/Campana.otf");
    juce::MemoryBlock mb;
    std::unique_ptr<juce::FileInputStream> in (f.createInputStream());
    if (in == nullptr || ! in->openedOk()) { std::printf ("FONT-LOAD FAIL\n"); return 1; }
    in->readIntoMemoryBlock (mb);
    if (mb.getSize() < 1000) { std::printf ("FONT-LOAD FAIL\n"); return 1; }

    auto tf = juce::Typeface::createSystemTypefaceFor (mb.getData(), mb.getSize());
    const float s = 1.f;
    juce::Font titleFont (juce::FontOptions (tf).withHeight (85.3f * s));
    const float top = 28.f;   // barH(18) + 10 wie im Plugin

    // == der gleiche Algorithmus wie in TalkerEditor::paint (v0.9.4) ==
    const float ref = 120.f;
    juce::Image probe (juce::Image::ARGB, 400, 200, true);
    {
        juce::Graphics gp (probe);
        juce::GlyphArrangement gpa;
        gpa.addLineOfText (titleFont, "TAWKR", 10.f, ref);
        gp.setColour (juce::Colours::white);
        gpa.draw (gp);
    }
    const int probeRow = firstInkRow (probe, 0, probe.getWidth());
    const float inkOffset = (float) probeRow - ref;
    std::printf ("probe: ink top rel baseline = %.3f\n", inkOffset);

    juce::GlyphArrangement title;
    title.addLineOfText (titleFont, "TAWKR", 21.f, top - inkOffset);

    juce::Image img (juce::Image::ARGB, 640, 160, true);
    {
        juce::Graphics g (img);
        g.setColour (juce::Colours::black);
        g.fillRoundedRectangle (juce::Rectangle<float> (380.f, top, 226.f, 68.f), 3.f);
        g.setColour (juce::Colours::black);
        title.draw (g);
    }

    const int logoTop = firstInkRow (img, 18, 360);
    const int boxTop  = firstInkRow (img, 380, 606);
    std::printf ("PIXEL: logo first ink row = %d, meter box first row = %d, delta = %d\n",
                 logoTop, boxTop, logoTop - boxTop);
    if (logoTop == boxTop && logoTop >= 0) { std::printf ("RESULT: FLUSH\n"); return 0; }
    std::printf ("RESULT: OFF BY %d px\n", logoTop - boxTop);
    return 1;
}