# Ducking Delay

A delay that gets out of your way. While you play, the echoes step back; when you stop, they bloom into the gap. Guitarists and keyboard players use it to keep a long, wet delay from smearing fast passages.

VST3 and Standalone for Windows, macOS and Linux. Built in one day with a coding agent (Claude); the commit history is the timeline.

![Ducking Delay editor](docs/screenshot.png)

**Download:** [latest build](https://github.com/cumauler/ducking-delay/releases/tag/latest). Each zip also contains four WAV files, so you can hear the effect before installing anything.

## Controls

| Control | Range | What it does |
|---|---|---|
| Time | 20 to 2000 ms | Delay time. Greyed out when Sync is on. |
| Sync | Off, 1/2 to 1/16, dotted and triplet | Locks the delay time to the host tempo. |
| Feedback | 0 to 95 % | How many repeats. |
| Tone | 400 Hz to 18 kHz | Low-pass inside the feedback loop; each repeat gets darker. |
| Mix | 0 to 100 % | Dry stays at full level up to 50 %, then fades out. |
| Threshold | -60 to 0 dB | Play louder than this and the echoes start to duck. |
| Duck | 0 to 36 dB | How far the echoes are pushed down. 0 dB is an ordinary delay. |
| Release | 40 to 2000 ms | How quickly the echoes come back after you stop. |

The meter under the knobs shows how far the echoes are being pushed down at this moment.

## Does it click?

No, and the repository proves it rather than claims it.

**How clicks are avoided**

- Every control is smoothed per sample (20 ms), so no gain ever steps.
- Turning the Time knob glides the read position (a gentle tape-like pitch bend, limited to 15 %), so the echo level never flutters. A large jump, such as changing the sync division, cross-fades between two read positions over 45 ms instead, so there is no pitch sweep.
- The state advances per sample, never per buffer, so the result does not depend on the host's buffer size.
- Nothing in the audio callback allocates, locks or calls the system.
- Tiny values are kept out of the feedback loop, so a silent tail never falls into slow denormal arithmetic.

**How it is tested** (`tests/dsp_tests.cpp`, runs on every push on all three platforms)

1. **Click test.** A steady two-tone input, whose curvature is known exactly, runs for 60 s while every control jumps between extreme settings about 270 times, with random buffer sizes from 1 to 1024 samples. The largest sample-to-sample jump in the output must stay below what a smooth signal can produce. A second run also nudges the delay time on every buffer. The same run with smoothing switched off must fail, which shows the detector can catch a click.
2. **Buffer-size invariance.** The same audio rendered with buffers of 1, 16, 32, 64, 128, 256, 480, 512, 1024, 2048, 4096 and random sizes is bit-identical.
3. **Echo timing.** Echoes land on the exact sample; each repeat is quieter by the feedback amount.
4. **Ducking.** Asking for 24 dB of ducking gives 24.00 dB; it engages within 80 ms and fully recovers.
5. **Stability.** Full-scale noise at 95 % feedback, at 44.1, 48, 88.2, 96 and 192 kHz: no NaN, no runaway.
6. **Silence.** 60 s of silence with flush-to-zero deliberately off: no subnormal numbers, no slowdown.
7. **Mono.** The mono path matches the stereo path.
8. **Turning the Time knob.** A steady tone's echo keeps its level within 0.5 dB while Time is dragged from 380 to 250 ms.

Click test result, identical on GCC (Linux) and MSVC (Windows):

| Sample rate | Worst jump, smoothing on | Limit | Worst jump, smoothing off (control) |
|---|---|---|---|
| 44.1 kHz | 0.0053 (-45.5 dBFS) | 0.0172 | 1.73 (+4.8 dBFS) |
| 48 kHz | 0.0029 (-50.7 dBFS) | 0.0150 | 1.61 (+4.2 dBFS) |
| 96 kHz | 0.0022 (-53.3 dBFS) | 0.0053 | 1.87 (+5.4 dBFS) |

The plug-in itself also passes [pluginval](https://github.com/Tracktion/pluginval) at strictness 10, the strictest level, on Windows, macOS and Linux in CI.

**By ear.** In `4_knob_sweep.wav` in the download every control is turned while a phrase plays, the way hands turn knobs, and near the end the delay time halves in one step. That is the file to listen to.

## Processor load

Measured by `tools/bench.cpp`: 60 s of stereo audio at 48 kHz with ducking active, one thread, three passes.

**Windows, MSVC build** (GitHub Actions runner, AMD EPYC 9V45, shared virtual machine)

| Buffer | Latency | Average load | 99.9 % buffer | Worst buffer |
|---|---|---|---|---|
| 16 | 0.33 ms | 0.080 % | 0.18 % | 47.2 % |
| 32 | 0.67 ms | 0.076 % | 0.17 % | 16.0 % |
| 64 | 1.33 ms | 0.071 % | 0.22 % | 15.9 % |
| 128 | 2.67 ms | 0.068 % | 0.45 % | 1.2 % |
| 256 | 5.33 ms | 0.070 % | 0.37 % | 0.6 % |
| 512 | 10.67 ms | 0.070 % | 0.26 % | 0.5 % |
| 1024 | 21.33 ms | 0.066 % | 0.18 % | 0.9 % |
| 2048 | 42.67 ms | 0.067 % | 0.18 % | 0.4 % |

About 14 ns per stereo sample, so roughly 0.07 % of one core at 48 kHz at any buffer size.

*Average load* is processing time as a share of real time. *99.9 % buffer* means 999 of 1000 buffers finished within that share of their deadline. *Worst buffer* is the single slowest one; the benchmark runs at normal priority, so on a shared machine this figure mostly measures the operating system.

To measure your own computer: on Windows double-click `Measure this computer.bat` in the download; elsewhere run `tools/dd_bench`.

## Build

Needs CMake 3.22 or newer and a C++17 compiler. JUCE 9.0.7 is downloaded by the build.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

The plug-in lands in `build/DuckingDelay_artefacts/Release/`. On Linux, install the JUCE dependencies first (see `.github/workflows/build.yml`).

Only the tests and tools, with no download: add `-DDD_BUILD_PLUGIN=OFF`.

```
build/dd_tests     # all tests, exit code 0 on success
build/dd_bench     # processor load at every buffer size
build/dd_render .  # write the four demo WAV files
```

How it was built, and what was corrected along the way: [docs/PROCESS.md](docs/PROCESS.md).

## Layout

```
src/dsp/DuckingDelay.h   the whole effect: header-only C++17, no dependencies
src/plugin/              thin JUCE wrapper: parameters, tempo sync, editor
tests/                   offline tests
tools/                   benchmark and demo renderer
```

The DSP core does not know about JUCE. Moving the effect to another plug-in kit (iPlug2, DPF, CLAP) means rewriting only `src/plugin/`.

## Licence

DSP core, tests and tools: MIT. The plug-in wrapper links JUCE under its open-source option, so the wrapper and the binaries are AGPLv3. See [LICENSE.md](LICENSE.md).
