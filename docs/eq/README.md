# AM2442 channel EQ response

Each plot shows how the channel changes the level of a sine wave at each frequency. The horizontal axis runs from 20 Hz to 20 kHz on a logarithmic scale. The vertical axis shows gain in dB. The 0 dB line means the level stays the same.

| Plot | What to listen for |
| --- | --- |
| [LOW](low-shelf.png) | Compare a broad peak at 40 Hz with a cut that continues into the lowest bass. |
| [LOW before and after](old-new.png) | At 200 Hz, full boost rises from 3.0 dB to 5.8 dB. |
| [HIGH](high-shelf.png) | Boost peaks at 15 kHz. Listen for the lift in the upper mids even at modest settings. |
| [Asymmetric mid bell at 1 kHz](mid-q.png) | The boost widens toward Q 0.80 at +18 dB. The cut narrows toward Q 2.75 at −18 dB. |
| [Sweeping the mids](mid-sweep.png) | Compare three separate mono settings. Stereo pairs have a fixed 2.5 kHz center. |
| [Three bands together](three-bands.png) | Boost LOW by 6 dB and HIGH by 4 dB while cutting 350 Hz by 6 dB. |
| [Low shelf and high-pass filter](high-pass.png) | Compare the 100 Hz high-pass alone, a 9 dB low boost alone and both together. |
| [HIGH before and after](high-detail.png) | At 5 kHz, full boost rises from 1.4 dB to 8.4 dB. |

## Measurement

These are digital responses of the [channel processor](../../src/dsp/channel.cpp) at 48 kHz. Each measurement starts with a fresh mono channel, compression off, unlisted bands flat and high-pass off unless shown. The processor receives a single impulse of amplitude 1/64 followed by silence. Each plot uses the magnitude of the 16,384-sample impulse response transformed at the displayed frequencies, divided by the input amplitude and converted to dB. Both comparisons use the previous processor and calibration from commit `d131ad3`.

The plots exclude the master graphic EQ and output hardware. Previously saved channels keep their knob positions. The markings show where the boost peaks. At full cut the shelves reach −9 dB at 120 Hz and 5.6 kHz, approaching −18 dB at their respective extremes. The response is a fit to broad analog curves, with a continuous extension from ±15 to ±18 dB. No saturation or transformer response is included.
