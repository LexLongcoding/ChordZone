# Chord Zone (VST3)

The Chord Zone web app ported to a VST3 instrument and a standalone app (JUCE 9.0.6).

- **Engine (C++, audio thread):** scale correction, chord building (diatonic and fixed qualities, sizes, voicings, inversions, auto voice-leading, chord map), trigger modes, strum, arpeggiator, strum plate and learned strum controller, pattern-roll playback and recording, metronome, and the built-in piano (additive voice, convolution reverb, compressor). Everything is sample-accurate, and it keeps running with the editor closed.
- **UI:** the original HTML page, running in WebView2 and talking to the engine through JUCE's native bridge. The chord pads' labels, chord map, roll editor and progression/melody generator still run in JavaScript.
- **Host integration:** MIDI in from the track, and generated notes go to the plugin's MIDI output and the built-in piano. While the DAW plays, the roll follows the host's tempo and transport, looping over its bars. Settings and the pattern are saved in the project. The pattern library lives in `%APPDATA%\ChordZone\library.json`.

## Build

Clone with the JUCE submodule:

```
git clone --recursive https://github.com/LexLongcoding/ChordZone.git
```

Requirements: CMake 3.22+, Visual Studio 2022 (C++ workload), and the WebView2 NuGet package in
`%USERPROFILE%\AppData\Local\PackageManagement\NuGet\Packages\Microsoft.Web.WebView2.1.0.3485.44`.

```
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The VST3 is copied to `%LOCALAPPDATA%\Programs\Common\VST3\Chord Zone.vst3` (the per-user VST3 folder). If your DAW only scans `C:\Program Files\Common Files\VST3`, copy it there.

Engine tests: `cmake --build build --config Release --target ChordZoneTest`, then run `build\ChordZoneTest_artefacts\Release\ChordZoneTest.exe`.

## Differences from the web version

- Web MIDI device pickers are gone, because the host routes MIDI. The standalone app's **Options** button chooses audio and MIDI devices.
- The BPM box is used only when the host sends no tempo (for example in the standalone app).
- **Export .mid** and **Backup .json** open a native save dialog. **Drag MIDI** starts a native file drag: press on the chip and drag it into the DAW.

Fonts: Press Start 2P and Chakra Petch, under the SIL Open Font License (see `Resources/fonts/OFL-*.txt`).

## License

Chord Zone is free software under the **GNU Affero General Public License v3.0 or later** (see [`LICENSE`](LICENSE)).
It is built with [JUCE](https://juce.com), used under the AGPLv3. See [`THIRD-PARTY-NOTICES.md`](THIRD-PARTY-NOTICES.md)
for JUCE and the other components it uses.
