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
