# AM2442 channel EQ response

Each plot shows how the channel changes the level of a sine wave at each frequency. The horizontal axis runs from 20 Hz to 20 kHz on a logarithmic scale. The vertical axis shows gain in dB. The 0 dB line means the level stays the same.

| Plot | What to listen for |
| --- | --- |
| [120 Hz low shelf](low-shelf.png) | Try ±6, ±12 and ±18 dB. The response at 120 Hz is half the selected gain in dB. |
| [Previous and revised low shelf](old-new.png) | Compare both extremes with the earlier 80 Hz shelf. At 80 Hz, maximum boost rises from 7.5 to 14.0 dB. |
| [12 kHz high shelf](high-shelf.png) | Listen to how the shelf changes the highest harmonics. |
| [Proportional Q at 1 kHz](mid-q.png) | Stronger boosts and cuts narrow the bell. At ±6 dB the Q is 1.35. At ±18 dB it reaches 2.55. |
| [Sweeping the mids](mid-sweep.png) | Compare three separate mono settings. Stereo pairs have a fixed 2.5 kHz center. |
| [Three bands together](three-bands.png) | Boost LOW by 6 dB and HIGH by 4 dB while cutting 350 Hz by 6 dB. |
| [Low shelf and high-pass filter](high-pass.png) | Compare the 100 Hz high-pass alone, a 9 dB low boost alone and both together. |

## Measurement

These are digital responses of the [channel processor](../../src/dsp/channel.cpp) at 48 kHz. Each measurement starts with a fresh mono channel, compression off, unlisted bands flat and high-pass off unless shown. The processor receives a single impulse of amplitude 1/64 followed by silence. Each plot uses the magnitude of the 16,384-sample impulse response transformed at the displayed frequencies, divided by the input amplitude and converted to dB. The comparison uses the channel processor from commit `bebeafa` for the previous curves.

The plots exclude the master graphic EQ and output hardware. Previously saved channels keep their knob positions. A former +5 dB setting now selects +6 dB, and LOW also moves from 80 Hz to 120 Hz.
