TalkerLPC - Talker-style LPC vocoder (VST3, JUCE 8)

Use:
  1. Put the plugin on the VOCAL track (mic = plugin input = VOICE).
  2. Internal synth is the carrier by default (play MIDI or the on-screen keys).
     Alternative: switch to SOURCE: INPUT and route the synth track into the
     sidechain - then MUTE the synth track itself so only the sidechain is heard.
  3. A cycles the two programs (NU VO, TALK BOX), B is pedal bypass.

Controls: VOICE, SOURCE, OUT + program cycle A + bypass B.
A hidden voice compressor (fixed settings) evens out the vocal signal
before the LPC analysis so the talker output stays dense and consistent.

test/harness.cpp, test/stress.cpp: offline checks of the DSP core (no JUCE needed):
  g++ -O2 -std=c++17 test/harness.cpp -o harness && ./harness 48000
