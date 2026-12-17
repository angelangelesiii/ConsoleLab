# Foundation status

The AM2442 is the working foundation. It includes the configurable desk, Source Cloud, manual patching, source meters, stereo WAV envelope previews, detachable Tracks window and console-wide level controls. See the [handoff](../HANDOFF.md) for the tested baseline and performance results. See [Studio](STUDIO.md) for the current feature set.

The largest 32-strip layout falls below 60 FPS during metering and dragging. Profile that case alongside the default desk, then measure both during screen sharing. Validate macOS, Linux and integrated GPUs. Plan real-time audio separately. Keep the current teaching model explicit until an audio engine is implemented and verified. These are open goals, without a release schedule.

The [original phase plan](history/ROADMAP.md) is retained for historical context. Use [AGENTS.md](../AGENTS.md) for current requirements.
