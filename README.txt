TalkerLPC - TAWKR: Talker-style LPC vocoder (VST3, JUCE 8)

Use:
  1. Put the plugin on the VOCAL track (mic = plugin input = VOICE).
  2. Carrier source: INTERN (on-screen keys / MIDI, default) or EXTERN
     (sidechain input - the buttons are exclusive and can never be off both;
     switching one off turns the other on). When using EXTERN, mute the
     synth track itself so only the sidechain is heard.
  3. Switches, one under each knob, left to right:
     V BYPASS = carrier (with DRIVE + SAT) straight to the output, synth plays
     like a plain synth. S BYPASS = dry voice. INTERN/EXTERN = carrier source
     (exclusive). MONOPHON = lowest-note mono synth. CHORUS = fixed Juno-style
     chorus (on/off). S BYPASS wins over V BYPASS if both are on.

Knobs: VOICE, SOURCE, DRIVE, SAT, SIBILANTS, OUT (left to right).
Defaults: VOICE/SOURCE/DRIVE/SAT = 1.0 (range to 1.3), SIBILANTS 0.5 = unity
(+6 dB at max), OUT 0 dB. Hidden sibilance dynamics lift /s/ transients while
steady vowel top end rides slightly lower.
UI fonts embedded: Campana (TAWKR title), Barlow SemiCondensed (the rest) -
looks identical on every machine.
v0.9.4: logo alignment finally pixel-exact - the v0.9.1 method measured only
the layout box of the Campana glyphs (font metric leading above the caps), not
the real ink, so the title sat ~7 px lower than the meter box. The real ink
top is now measured once per scale by rendering a probe image and pixel-
scanning it; test/fonttest.cpp verifies this offline (RESULT: FLUSH = 0 px).
v0.9.3: knob fix - the cached knob layer of v0.9.2 came out half transparent
in the host; the knob body is now drawn directly as vectors (wood rim, skirt,
metal cap) and only the pointer rotates. Same look as v0.9.2, no transparency.
v0.9.2: new knobs - wood rim, black skirt and a brushed/damped metal cap with
a single pointer line. The rotating part is rendered once per size/colour into
a cached image and only rotated when drawn; the light (vignette, cone sheen of
the cap, highlight) sits on top and does not rotate. Twelve distinct metal
accent colours (one family per knob). Logo-click test tone now A0 (deeper
robot voice) and the test stops reliably after one pass (per-sample check).
v0.9.1: header gap to the colour bar halved (10 px) and logo + meter box now
share the exact same top edge (the title's ink top is measured via glyph
metrics and aligned to the box). Small centered "MeatTheBeat" caption under the
keyboard. Gimmick: click the TAWKR logo to play a spoken "TAWKR" sample once
through the voice chain (embedded in the binary, no file needed at runtime;
the internal synth plays a fixed A2 underneath while it runs; INTERN/EXTERN,
MONO and the bypass switches are left untouched).
v0.9.0: second knob row with six new controls - RELEASE (carrier release 1.2 ms .. 1 s),
GLIDE (portamento, upper half = glissando in semitone steps), ATTACK/SUSTAIN (transient
shaper on the sibilant top end, -/+ %), VOWEL (dry top end during vowels), CHORUS DRY/WET.
New knob accents, softer glow, window now 640x484. Also v0.8.5: knobs 10% smaller again (body dia ~11.6 mm), readouts now button-sized
(48x16) and pulled closer to the dials, logo 1/3 bigger with 10 mm top clearance,
meter box same top clearance, both header elements sit closer to the knob row.
v0.8.4: LED dot rings around the knobs light up to the knob position, active
buttons get a red glow, readouts are deal8-style (yellow on black). VOICE acts
as a near-linear level control (the hidden compressor only shapes analysis and
gate); the DRIVE/SAT shaping runs 8x oversampled so overtones stay harmonic.
Hidden voice chain: EQ (300 Hz - 10 kHz) -> radio-style hard compressor
(10:1) -> noise gate, all before the LPC analysis so the talker output stays
dense, even and consistent.

test/harness.cpp, test/stress.cpp: offline checks of the DSP core (no JUCE needed):
  g++ -O2 -std=c++17 test/harness.cpp -o harness && ./harness 48000
