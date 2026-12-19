# AM2442 channel EQ response

Each plot shows how the channel changes the level of a sine wave at each frequency. The horizontal axis runs from 20 Hz to 20 kHz on a logarithmic scale. The vertical axis shows gain in dB. The 0 dB line means the level stays the same.

| Plot | What to listen for |
| --- | --- |
| [120 Hz low shelf](low-shelf.png) | Try ±6, ±12 and ±18 dB. The response at 120 Hz is half the selected gain in dB. |
| [Previous and revised low shelf](old-new.png) | Compare both extremes with the earlier 80 Hz shelf. At 80 Hz, maximum boost rises from 7.5 to 14.0 dB. |
| [12 kHz high shelf](high-shelf.png) | A +6 dB setting lifts 5 kHz by 0.30 dB and 12 kHz by 3 dB. |
| [Asymmetric mid bell at 1 kHz](mid-q.png) | The boost widens toward Q 0.80 at +18 dB. The cut narrows toward Q 2.75 at −18 dB. |
| [Sweeping the mids](mid-sweep.png) | Compare three separate mono settings. Stereo pairs have a fixed 2.5 kHz center. |
| [Three bands together](three-bands.png) | Boost LOW by 6 dB and HIGH by 4 dB while cutting 350 Hz by 6 dB. |
| [Low shelf and high-pass filter](high-pass.png) | Compare the 100 Hz high-pass alone, a 9 dB low boost alone and both together. |
| [High shelf close-up](high-detail.png) | Compare the gentler slope with the previous version from commit `a9461ca`. At full boost, 5 kHz rises by 1.42 dB and 8 kHz by 4.02 dB. The midpoint stays at 12 kHz. |

## Measurement

These are digital responses of the [channel processor](../../src/dsp/channel.cpp) at 48 kHz. Each measurement starts with a fresh mono channel, compression off, unlisted bands flat and high-pass off unless shown. The processor receives a single impulse of amplitude 1/64 followed by silence. Each plot uses the magnitude of the 16,384-sample impulse response transformed at the displayed frequencies, divided by the input amplitude and converted to dB. The comparison uses the channel processor from commit `bebeafa` for the previous curves.

The plots exclude the master graphic EQ and output hardware. Previously saved channels keep their knob positions. A former +5 dB setting now selects +6 dB, and LOW also moves from 80 Hz to 120 Hz.
