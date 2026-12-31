# How this was built

One working session with a coding agent (Claude). The commit history is the timeline: first commit 06:58, README 07:29.

## Decisions, and why

| Decision | Why |
|---|---|
| Keep the effect in one dependency-free header (`src/dsp/DuckingDelay.h`) | It can be tested offline in seconds, on any compiler, without a plug-in host. The plug-in kit becomes a thin, replaceable layer. |
| Write the tests before the plug-in wrapper | A wrapper bug and a DSP bug look the same from inside a host. With the core proven first, anything that goes wrong later is in the wrapper. |
| Glide for small delay-time changes, cross-fade for large jumps | A cross-fade on every small change makes the echo level flutter while the knob is turned; a glide on a large jump makes a pitch sweep. Each method is used where the other fails. |
| Smooth every control per sample, not per buffer | Per-buffer smoothing makes the sound depend on the host's buffer size. Per-sample smoothing makes the output bit-identical at any size, which is then testable. |
| Give the click test a control run that must fail | A test that has never failed proves nothing. Running the same automation with smoothing off shows the detector catches a real click (+4.8 dBFS against a limit of -36 dBFS). |
| Build and validate on three platforms in CI | "Works on my machine" is the usual failure of one-day builds. Windows, macOS and Linux each run the tests and pluginval at strictness 10 on every push. |

## What the agent did, and what it could not do

Done by the agent: the DSP design and code, the tests, the benchmark, the plug-in wrapper and editor, the CI pipeline, and checking each result before moving on (compiling locally, reading the CI logs, looking at a screenshot of the editor).

Not possible for the agent: hearing the result. The automated tests show there is no discontinuity; whether it sounds good is a human judgement. The listening files in the release exist for that, and `4_knob_sweep.wav` is the one that would expose a click.

## Corrections made along the way

- The first test signal ended each note with a hard cut, which would have put a click in the *dry* signal and been blamed on the effect. The notes now fade out.
- The benchmark first reported only the slowest single buffer. On a shared machine that number measured the operating system, not the plug-in (one reading was 18,000 % of a 0.33 ms deadline). It now reports the average, the 99.9th percentile and the worst case separately.
- The first version cross-faded on every delay-time change. The click test passed, because nothing was discontinuous, but a listener reported something wrong in the knob-sweep file. Measuring a steady tone while Time was dragged showed the echo dipping by up to 8.3 dB about ten times a second. Small changes now glide, and test 8 guards it. The lesson: "no discontinuity" is not the same as "no artefact"; the listening check found what the automated one could not.
- The first knob-sweep file jumped every control every 0.35 s, including the mix to 0 %, which sounds like drop-outs and says nothing about real use. It now moves the controls the way hands do.
- The duck amount was applied without smoothing in the first draft. It was caught in review before the first test run and is now smoothed like every other control.
