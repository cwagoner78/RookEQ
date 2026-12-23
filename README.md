# Rook EQ

**Free 12-band dynamic equalizer for Windows** · VST3 x64 · v1.3.1 · [Clint Wagoner](https://clintwagoner.com/tools.html)

[Download](#download) · [What's next](#whats-next) · [Quick start](docs/user-guide.md) · [Engineering notes](docs/engineering.md) · [Build and test](#build-and-test) · [Support](SUPPORT.md)

![Rook EQ in the Gauge theme showing two bands over the spectrum and the controls for the selected band](assets/rook-eq-interface.png)

*Gauge interface from an earlier build. The settings and meter levels are illustrative.*

## Features

- **12 EQ bands** with bell, shelf, tilt, notch, band-pass, low-cut, and high-cut filters.
- **Linear phase** for mixing and mastering. Leave **Lin Phase** off for zero added latency. [Latency and switching](docs/user-guide.md#linear-phase)
- **Dynamic EQ** with threshold, attack, release, and external sidechain control on gain-based filters.
- **Stereo, Mid, and Side processing** for full-mix and targeted stereo work.
- **Band listening** to isolate a frequency region and sweep it by ear.
- **Spectrum analyzer** with input, output and sidechain views, adjustable resolution, smoothing, and peak hold.
- **Presets, input/output trims, and five interface themes.**

## What's Next

Follow the [Rook EQ roadmap at Red Rook Audio](https://redrookaudio.com/plugins/rook-eq/).

| Feature | Status |
|---|---|
| **Band Visibility** dims unused band numbers to make active bands easier to identify. | Planned |
| **Output Saturation** adds harmonic color and warmth to the processed signal. | Planned |
| **Multichannel bus support** for 5.1, 7.1 and immersive channel layouts used in Dolby Atmos workflows. | Planned |
| **macOS support** for running Rook EQ on Mac. | Planned |

Have an idea for Rook EQ? [Suggest a feature](https://github.com/cwagoner78/RookEQ/issues/new?template=feature_request.yml).

## Download

Download the signed Rook EQ 1.3.1 installer for 64-bit Windows.

[![Download the signed Windows installer](assets/windows-installer.svg)](https://github.com/cwagoner78/RookEQ/releases/download/v1.3.1/RookEQ-1.3.1-win64.exe)

Close your audio applications and run the installer. Keep the suggested VST3 folder or click **Browse** to choose a folder your DAW scans. When updating, use the existing folder to avoid duplicate copies.

The [same installer is available on Gumroad](https://cwagoner78.gumroad.com/l/rook-eq). Enter $0 to download for free, or leave an optional payment to support the project.

The released plugin is free for personal and commercial audio work. The [source terms](LICENSE.md) cover building, modifying and reusing the code.

## Build and test

The Windows VST3 build uses C++20, CMake 3.22 or newer, Git and Visual Studio with the Desktop development with C++ workload. CMake fetches [JUCE 8.0.15](https://github.com/juce-framework/JUCE/tree/8.0.15). Install [pluginval](https://github.com/Tracktion/pluginval) on your PATH before configuring to include validation at strictness 10.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
```

The VST3 bundle stays in `build/RookEQ_artefacts/Release/VST3/`. It shares the release's plugin ID and settings. Keep it outside your DAW's scan paths when comparing builds.

The source includes the report dialog, ZIP export and retry logic. The hosted services require separate configuration through `ROOKEQ_REPORT_URL` and `ROOKEQ_UPLOAD_URL`. Both default to empty. The tests use a simulated server.

To run just the standalone checks without JUCE, configure a separate build with `-DROOKEQ_BUILD_PLUGIN=OFF`.

### Where to start

- [BandChain.h](dsp/BandChain.h) handles per-band filtering, detector routing and crossfades.
- [LinearPhase.h](dsp/LinearPhase.h) builds symmetric filters for the Mid and Side signals.
- [PluginProcessor.cpp](plugin/PluginProcessor.cpp) connects host automation, audio buffers and saved sessions.
- [PluginEditor.cpp](plugin/PluginEditor.cpp) draws the analyzer and handles editing gestures.
- [Tests](tools/dsptest/) cover the signal path, state recall and editor. The design sweep tracks known response deviations separately and fails if the expected counts change.

## Release notes

**[1.3.1](https://github.com/cwagoner78/RookEQ/releases/tag/v1.3.1) · December 2026**

The Windows installer and VST3 are now digitally signed by Clint Wagoner. Processing, Linear Phase and project recall are unchanged from 1.3.0.

**[1.3.0](https://github.com/cwagoner78/RookEQ/releases/tag/v1.3.0) · December 2026**

Use **Lin Phase** beside the preset selector to switch modes during playback. It starts off in existing projects. At 48 kHz, enabling it adds about 91 ms of delay. Switching off during playback may produce a faint artifact. Switch while stopped for a clean take.

**[1.2.0](https://github.com/cwagoner78/RookEQ/releases/tag/v1.2.0) · December 2026**

This maintenance update simplifies the code behind the filters and editor. It keeps the same VST3 identity and parameters so existing projects can load the update in place. In offline tests, 1.2.0 restored all 159 parameters and matched the output of 1.1.1 across 146 renders at 44.1, 48 and 96 kHz.

**1.1.1 · November 2026**

Rook EQ is available as freeware for 64-bit Windows hosts. The interface now shows the plugin version under the logo. The installer and manual ZIP include installation, license and privacy information.

## Documentation and feedback

- [Clint Wagoner](https://clintwagoner.com/)
- [Quick start and controls](docs/user-guide.md)
- [Interface and controls](docs/screenshots.md)
- [Support and bug reports](SUPPORT.md)
- [Report a bug](https://github.com/cwagoner78/RookEQ/issues/new?template=bug_report.yml)
- [Suggest a feature](https://github.com/cwagoner78/RookEQ/issues/new?template=feature_request.yml)

Copyright 2026 Clint Wagoner. All rights reserved.
