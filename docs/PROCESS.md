# How this was built

One working session with a coding agent (Claude). The commit history is the timeline: first commit 06:58, README 07:29.

## Decisions, and why

| Decision | Why |
|---|---|
| Keep the effect in one dependency-free header (`src/dsp/DuckingDelay.h`) | It can be tested offline in seconds, on any compiler, without a plug-in host. The plug-in kit becomes a thin, replaceable layer. |
| Write the tests before the plug-in wrapper | A wrapper bug and a DSP bug look the same from inside a host. With the core proven first, anything that goes wrong later is in the wrapper. |
| Cross-fade between two read positions when the delay time changes | Sliding one read position is click-free too, but it bends the pitch. A cross-fade does neither. |
| Smooth every control per sample, not per buffer | Per-buffer smoothing makes the sound depend on the host's buffer size. Per-sample smoothing makes the output bit-identical at any size, which is then testable. |
| Give the click test a control run that must fail | A test that has never failed proves nothing. Running the same automation with smoothing off shows the detector catches a real click (+4.8 dBFS against a limit of -36 dBFS). |
| Build and validate on three platforms in CI | "Works on my machine" is the usual failure of one-day builds. Windows, macOS and Linux each run the tests and pluginval at strictness 10 on every push. |

## What the agent did, and what it could not do

Done by the agent: the DSP design and code, the tests, the benchmark, the plug-in wrapper and editor, the CI pipeline, and checking each result before moving on (compiling locally, reading the CI logs, looking at a screenshot of the editor).

Not possible for the agent: hearing the result. The automated tests show there is no discontinuity; whether it sounds good is a human judgement. The listening files in the release exist for that, and `4_knob_sweep.wav` is the one that would expose a click.

## Corrections made along the way

- The first test signal ended each note with a hard cut, which would have put a click in the *dry* signal and been blamed on the effect. The notes now fade out.
- The benchmark first reported only the slowest single buffer. On a shared machine that number measured the operating system, not the plug-in (one reading was 18,000 % of a 0.33 ms deadline). It now reports the average, the 99.9th percentile and the worst case separately.
- The duck amount was applied without smoothing in the first draft. The click test design made the gap obvious before it shipped; it is smoothed like every other control.
