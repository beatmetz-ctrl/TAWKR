TalkerLPC - Talker-style LPC vocoder (VST3, JUCE 8)

Use:
  1. Put the plugin on the VOCAL track (mic = plugin input = VOICE).
  2. Internal synth is the carrier by default (play MIDI or the on-screen keys).
     Alternative: switch to SOURCE: INPUT and route the synth track into the
     sidechain - then MUTE the synth track itself so only the sidechain is heard.
  3. B is pedal bypass. There is one sound (Nu Vo) - the old A/program button
     and the Talk Box program are gone.

Controls: VOICE, SOURCE, OUT, DRIVE, SAT, HIGH, MONO = lowest-note mono synth,
bypass B. The de-esser (knob ring + AUTO) is gone in 0.7.5 - the HIGH knob still
blends the dry top end (7 kHz and up) back in. UI font: Audiowide, embedded in
the plugin so it looks identical on every machine (no Impact dependency).
Hidden voice chain: EQ (300 Hz - 10 kHz) -> radio-style hard compressor
(10:1) -> noise gate, all before the LPC analysis so the talker output stays
dense, even and consistent.

test/harness.cpp, test/stress.cpp: offline checks of the DSP core (no JUCE needed):
  g++ -O2 -std=c++17 test/harness.cpp -o harness && ./harness 48000
