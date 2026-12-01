# Vega Productions Reverb (VP-2)

LuxeVerb-style stereo algorithmic reverb, C++/JUCE, Vega Productions look.

**Engine** (`Source/LuxeEngine.h`, plain C++): pre-delay, input low/high cut, 4-stage diffusion,
8-line modulated feedback delay network with in-loop brightness damping, Size and Character
control of echo spacing, Freeze / Sustain, HQ (cubic) interpolation, pitch-shift feedback
(shimmer), stereo width, peak EQ, wet limiter, and an envelope follower for gated or ducking
reverb (main input or sidechain).

Every control is smoothed, nothing is allocated while audio runs, and it uses about 1% of one
CPU core with everything switched on. Turning knobs doesn't rebuild anything, so there are no
glitches.

## Controls

| Section | Controls |
|---|---|
| Input | Wet Gain (LIMIT LED lights if it drives the reverb too hard), Low Cut, High Cut |
| Reverb | Decay, Size (0-10 plate, 10-50 rooms, 50+ cavernous), Brightness, Diffusion, Character (0.5 smoothest), Pre-Delay, Mod Amp, Mod Freq, Reverb on/off, Freeze Mode (Normal / Freeze / Sustain), HQ |
| Pitch | On/off, Shift (-12..+12 semitones), Feedback (shimmer amount) |
| Output | Dry, Wet, Width, Peak Freq / Gain / Q, wet Limiter |
| Envelope | Mode (Off / Wet / Decay), Side Chain, Threshold, Scale (+ gate, - duck), Attack, Release |

## Build on Windows (local)
1. Visual Studio (Desktop development with C++), CMake and Git installed.
2. Run `build-windows.bat` (add `-DFETCHCONTENT_SOURCE_DIR_JUCE=C:/dev/JUCE` to the first
   cmake line to use your local JUCE instead of downloading it).
3. Copy `build\StudioReverb_artefacts\Release\VST3\Vega Productions Reverb.vst3` to
   `C:\Program Files\Common Files\VST3\` (admin).
4. FL Studio: Options > Manage plugins > Find installed plugins. Add it from a mixer FX slot.

Sidechain in FL Studio: on the source mixer track, right-click the send arrow to the reverb's
track > "Sidechain to this track", then in the plugin wrapper's processing settings route that
input to the plugin's sidechain, and switch on **Side Chain** in the Envelope section.

## GitHub Actions
Every push builds Windows VST3 and macOS VST3/AU; pushes to `main` also publish a Release.

## Tests
`tests/engine_test.cpp` checks decay accuracy, loudness consistency, freeze/shimmer stability,
click-free knob sweeps, ducking and CPU use:

    g++ -O2 -std=c++17 -ISource tests/engine_test.cpp -o engine_test && ./engine_test

## Licensing
JUCE 8 is AGPLv3 / commercial and bundles the VST3 SDK. Personal use is fine. If you distribute
the plugin, you must either comply with the AGPL (publish the source) or buy a JUCE license.
