TalkerLPC - Talker-style LPC vocoder (VST3, JUCE 8)

Use:
  1. Put the plugin on the VOCAL track (mic = plugin input).
  2. Play MIDI into it (or click the keys in the plugin) - the internal synth is the carrier.
     Alternative: switch to SIDECHAIN IN and route any synth/guitar audio into the sidechain.

Controls: CONSONANTS, FORMANT, DRIVE, VOLUME, TALKBOX/NUVO, SYNTH/SIDECHAIN.

test/harness.cpp, test/stress.cpp: offline checks of the DSP core (no JUCE needed):
  g++ -O2 -std=c++17 test/harness.cpp -o harness && ./harness 48000
