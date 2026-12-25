# FH Snapshot

A vintage and lo-fi colour effect (VST3, Windows and Linux) by Faderhaus.

[![ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/Z6C22C3YPM)

![FH Snapshot](docs/screenshot.png)

Part of [Faderhaus](https://github.com/Faderhaus-vst/faderhaus), the free open-source plugin suite. The easiest way to install it is the Faderhaus app.

## What it does

Six modules, each with its own type, amount, fine-tuning, frequency range and flicker:

- **Dust**: noise and crackle, can follow or duck the signal
- **Sway**: wow, flutter and chorus
- **Warmth**: saturation (tube, tape, transistor, fuzz)
- **Crunch**: sample rate and bit depth, old samplers and phones
- **Glow**: spring, plate and room reverb
- **Fade**: worn tape and codec artefacts, dropouts, blur

Plus:

- **Double Exposure**: tempo-synced echo with colour and ping-pong
- **Vintage**: one slider from today to 1950 that turns all modules up together
- Low cut, high cut, tone, glue, clip, width and loudness match
- 13 presets, "Surprise me", A/B, a light and a dark view

English by default, German can be set in the Faderhaus app.

## Build

Requirements: Windows 10/11, Visual Studio 2022 (Desktop development with C++), CMake 3.22 or newer, Git.

```
git clone --recursive https://github.com/Faderhaus-vst/fh-snapshot.git
cd fh-snapshot
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release
```

On Linux, JUCE needs `linux/patches/juce-9.0.5.patch` from Faderhaus-vst/faderhaus.

## License

FH Snapshot is licensed under the [GNU Affero General Public License v3.0](LICENSE).

Third-party code: [JUCE](https://github.com/juce-framework/JUCE) (AGPLv3 / commercial dual licence) as a git submodule in `libs/JUCE`; JUCE bundles the Steinberg VST3 SDK (MIT).
Fonts: Caveat Brush, Shrikhand, Varela Round and Source Sans 3 (SIL Open Font License, see `Resources/fonts` and `design/fonts`).
