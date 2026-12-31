// Renders listening examples with the real DSP core, so the effect can be
// judged by ear without installing anything.
//
//   dd_render [outputFolder]
//
// Writes 16-bit / 48 kHz stereo WAV files:
//   1_dry.wav               the phrase on its own
//   2_delay_no_ducking.wav  ordinary delay (duck amount 0 dB)
//   3_ducking_delay.wav     same settings with ducking on
//   4_knob_sweep.wav        every control turned while playing, as hands
//                           would turn the knobs, plus one tempo-sync style
//                           jump (this is the file to listen to for clicks)
//
// SPDX-License-Identifier: MIT

#include "../src/dsp/DuckingDelay.h"
#include "../tests/Common.h"

#include <cstdlib>

namespace
{
ddtest::Stereo render (const ddtest::Stereo& in, double sr, const dd::Params& p, bool sweep)
{
    dd::DuckingDelay d;
    d.setParams (p);
    d.prepare (sr);

    auto out = in;
    const int bs = 256;
    for (std::size_t pos = 0; pos < out.size(); pos += static_cast<std::size_t> (bs))
    {
        if (sweep)
        {
            // Every control moves continuously, the way hands turn knobs, and
            // near the end the delay time halves in one step, like switching
            // the tempo-sync division.
            const double t = static_cast<double> (pos) / sr;
            const double twoPi = 6.283185307179586;
            auto ramp = [t] (double from, double to, double a, double b)
            {
                const double f = std::min (1.0, std::max (0.0, (t - from) / (to - from)));
                return a + (b - a) * f;
            };

            dd::Params q = p;
            q.mix      = static_cast<float> (0.45 + 0.15 * std::sin (twoPi * t / 7.0));
            q.feedback = static_cast<float> (0.50 + 0.20 * std::sin (twoPi * t / 9.0 + 1.0));
            q.toneHz   = static_cast<float> (std::exp (std::log (900.0) + (std::log (12000.0) - std::log (900.0))
                                                        * (0.5 + 0.5 * std::sin (twoPi * t / 5.0))));
            q.amountDb = static_cast<float> (18.0 + 14.0 * std::sin (twoPi * t / 11.0));

            // Time stays put for most of the file: while it moves, the echoes
            // bend in pitch like a tape changing speed, which is expected but
            // would mask everything else. One slow turn, then one jump.
            double timeMs = 380.0;
            if (t >= 14.0) timeMs = ramp (14.0, 16.5, 380.0, 320.0);
            if (t >= 18.0) timeMs = 160.0;
            q.delayMs = static_cast<float> (timeMs);
            d.setParams (q);
        }
        const int n = static_cast<int> (std::min<std::size_t> (static_cast<std::size_t> (bs), out.size() - pos));
        d.process (out.l.data() + pos, out.r.data() + pos, n);
    }
    return out;
}
}

int main (int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : ".";
    const double sr = 48000.0;
    ddtest::setDenormalsAreZero (true);

    const auto dry = ddtest::makePluckPhrase (sr, 20.0);

    dd::Params plain;
    plain.delayMs = 380.0f; plain.feedback = 0.62f; plain.mix = 0.5f; plain.toneHz = 5500.0f;
    plain.amountDb = 0.0f;

    dd::Params ducked = plain;
    ducked.thresholdDb = -32.0f; ducked.amountDb = 20.0f; ducked.releaseMs = 180.0f;

    bool ok = true;
    ok = ddtest::writeWav16 (dir + "/1_dry.wav", dry, 48000) && ok;
    ok = ddtest::writeWav16 (dir + "/2_delay_no_ducking.wav", render (dry, sr, plain, false), 48000) && ok;
    ok = ddtest::writeWav16 (dir + "/3_ducking_delay.wav", render (dry, sr, ducked, false), 48000) && ok;
    ok = ddtest::writeWav16 (dir + "/4_knob_sweep.wav", render (dry, sr, ducked, true), 48000) && ok;

    std::printf (ok ? "Wrote 4 WAV files to %s\n" : "Could not write to %s\n", dir.c_str());
    return ok ? 0 : 1;
}
