# Inside Rook EQ

I built Rook EQ in C++20 with JUCE. Two problems shaped the way I test the signal path. How long does a gain change take when the host changes buffer size? What happens to automation on one band while another band fades out?

## Listening example

[Play the comparison](https://raw.githubusercontent.com/cwagoner78/RookEQ/main/assets/rook-eq-ab.mp3) · 32 seconds · stereo · 48 kHz

The demo uses an original synthesized drum, bass and keyboard loop with a narrow 932 Hz ring in the snare. A permanent cut would also affect the keys. The dynamic bell turns down that frequency when the snare hits and eases off between hits.

| Time | Signal |
| --- | --- |
| 0:00 and 0:16 | Original eight-second phrase |
| 0:08 and 0:24 | Same phrase through one dynamic bell |

The C++ band processor rendered the loop offline in blocks of 256 samples per channel. The stereo bell used Q 7, a maximum cut of 13 dB, a threshold of −30 dB, a 2 ms attack and a 90 ms release. The detector followed the input.

The dry and processed signals were matched for integrated loudness before encoding. In the decoded MP3, each eight-second section measured **−19.1 LUFS** and the highest true peak was **−2.2 dBTP**. The 932 Hz component fell by **6.4 to 7.6 dB** across the eight main snare hits. The measurement used a 100 ms Hann window starting 25 ms after each snare beat.

## Keeping gain changes consistent across buffer sizes

A host delivers samples in blocks. My original trim ramp took one processing block to finish, so the host’s buffer setting changed the sound of the same fader move.

I switched to a 15 ms linear gain ramp that advances once per sample. Both channels share the same progression. An empty callback consumes no steps, and a new move starts from the current gain.

At 48 kHz, I stepped input trim from 0 to −12 dB and measured how long the output took to reach 99% of the requested change.

| Host block size | Original | Sample-based ramp |
| --- | ---: | ---: |
| 32 samples | 0.688 ms | 14.854 ms |
| 64 samples | 1.354 ms | 14.854 ms |
| 512 samples | 10.583 ms | 14.854 ms |
| 2,048 samples | 42.271 ms | 14.854 ms |

Across 240 cases at 44.1, 48 and 96 kHz, the new time to 99% ranged from **14.853 to 14.854 ms**. The tests included irregular block sizes, input and output trim, boosts, cuts, mute and recovery.

## Keeping other bands responsive during a crossfade

Switching a band on or off crossfades two filter paths over 50 ms. During that fade, automation on another band could keep advancing internally while the audible filters held their old coefficients.

I changed both paths to keep updating the unaffected bands. To isolate the effect, I rendered the same automation with and without the toggle and compared the samples. I also ran each case with the automation held steady to check that the test could distinguish a real change.

Across 432 controlled cases, the toggle had added **44 to 46 ms** before the other band responded. After the change, the paired outputs matched sample for sample. The tests covered both toggle directions, different band orders, gain, frequency and Q changes, and three sample rates.

These timing results come from development tests on rendered audio. They measure the processor’s response and exclude the interface, host scheduling and audio device latency.

[Back to Rook EQ](../README.md) · [Quick start and controls](user-guide.md)
