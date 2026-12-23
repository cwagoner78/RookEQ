# Rook EQ quick start and controls

This guide covers Rook EQ 1.3.1 for Windows VST3.

## Getting started

Rook EQ runs in a 64-bit Windows DAW that supports VST3 plugins. Download the signed installer from [GitHub](https://github.com/cwagoner78/RookEQ/releases/tag/v1.3.1) or [Gumroad](https://cwagoner78.gumroad.com/l/rook-eq).

Close your audio applications, then run the installer. Keep the suggested VST3 folder or click **Browse** to choose a folder your DAW scans. When updating, use your existing folder. Reopen your DAW and rescan VST3 plugins if needed.

1. Insert Rook EQ on an audio track or bus.
2. Play the section you want to work on.
3. Click an empty area of the graph to add a band. Rook EQ starts with no active bands.
4. Drag the band's node horizontally to set frequency. For bell and shelf filters, drag vertically to set gain.
5. Use the selected band's controls below the graph for exact values and filter shape.
6. Compare with bypass and adjust the output trim as needed.

## Linear phase

Use **Lin Phase** to the left of the preset selector. Leave it off while tracking or monitoring live input for zero added latency. Enable it when you want linear-phase filtering, for example when combining parallel tracks. Save the project to recall your choice. Projects saved before 1.3.0 open with it off.

| Sample rate | Delay with Lin Phase on | Time |
|---|---:|---:|
| 44.1 kHz | 4,352 samples | 98.7 ms |
| 48 kHz | 4,352 samples | 90.7 ms |
| 96 kHz | 8,704 samples | 90.7 ms |

Your host handles delay compensation. You can switch during playback, but a faint artifact or timing change may be audible, especially when switching off. For a clean take, switch while playback is stopped.

Steep low cuts and narrow filters can introduce pre-ringing. If you hear a soft sound just before a drum hit, try a gentler slope, reduce Q or turn Lin Phase off.

## Bands and filters

Rook EQ provides up to 12 bands. Select a node to show its controls. The available controls follow the selected filter type.

| Filter | Use |
|---|---|
| Bell | Boost or cut around a selected frequency. |
| Low shelf / High shelf | Adjust the low or high end over a broad range. |
| Tilt shelf | Shift the balance between lows and highs. |
| Notch | Reject a narrow frequency region. |
| Band-pass | Keep a region while attenuating frequencies around it. |
| Low-cut / High-cut | Remove frequencies below or above a corner. |

Use **Q** to adjust width or resonance. Cut filters also provide a slope control. Controls that do not apply to the current shape are hidden.

Hover over a node and use the mouse wheel to adjust Q. On low-cut and high-cut nodes, the wheel adjusts slope. Double-click a gain-based node to return its gain to 0 dB. Right-click a node to delete that band. Use its power button to switch it off while retaining its settings.

## Stereo, Mid, and Side

Choose the curve to edit with the three mode buttons.

- **LR** processes both channels.
- **M** processes the center component of a stereo signal.
- **S** processes the difference between the channels.

With a mono input, the interface shows **MONO** instead. Mid/Side processing requires a stereo signal.

## Dynamic EQ

Dynamics are available on bell, low-shelf, high-shelf, and tilt-shelf bands. Select a band and enable dynamics from its floating controls.

The band's gain sets the direction and maximum amount of the change. Negative gain applies a dynamic cut. Positive gain applies a dynamic boost.

- **Threshold** sets the detector level above which the band reacts.
- **Attack** sets how quickly the gain changes, in milliseconds.
- **Release** sets how quickly the gain recovers, in milliseconds.
- **SC** uses an external signal to trigger the band. Route that signal to the plugin's sidechain input in your DAW first.

Hold the detector-listen control to hear the signal driving the selected band's dynamics. Release it to return to the normal output.

## Band listening

Hold the band's headphones button to hear its frequency region. Drag sideways while holding to sweep the band, then release to return to the full signal. Band listening is unavailable on the tilt shelf.

## Analyzer and display

Open **Settings → Analyzer Preferences**. Use **Post** for the processed signal, **Pre** for the input, **Pre + Post** to compare both traces, or **Sidechain** to inspect the external input.

- Larger FFT sizes give finer frequency resolution with a slower response.
- Smoothing reduces detail in the trace.
- Speed controls how quickly the display responds and falls.
- Peak hold retains a per-frequency peak line.

Use **Settings → Graph Range** to change the vertical display range without changing band gain. Choose **Settings → Theme** for colors or **Settings → Interface Scale** to resize the controls.

## Presets and levels

Click the preset name. Choose **Open...** to load a `.rookeq` file, **Save As...** to create a new file, or **Save** to update the current file. Your DAW also saves the plugin's settings with the session.

The input and output trims sit beside their meters. Adjust output level when comparing processed and bypassed sound. Click a meter to clear its clip indicator.

## Feedback

See [Support](../SUPPORT.md) for bug-report details and the current development status.
