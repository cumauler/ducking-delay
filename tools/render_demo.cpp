// Renders listening examples with the real DSP core, so the effect can be
// judged by ear without installing anything.
//
//   dd_render [outputFolder]
//
// Writes 16-bit / 48 kHz stereo WAV files:
//   1_dry.wav               the phrase on its own
//   2_delay_no_ducking.wav  ordinary delay (duck amount 0 dB)
//   3_ducking_delay.wav     same settings with ducking on
//   4_knob_sweep.wav        every control moved abruptly while playing
//                           (this is the file to listen to for clicks)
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
    int block = 0;
    for (std::size_t pos = 0; pos < out.size(); pos += static_cast<std::size_t> (bs), ++block)
    {
        if (sweep)
        {
            // every 0.35 s jump to a different, deliberately far-away setting
            const int step = static_cast<int> (static_cast<double> (pos) / (0.35 * sr));
            dd::Params q = p;
            const float times[] = { 380.0f, 160.0f, 750.0f, 250.0f, 1200.0f, 500.0f };
            const float mixes[] = { 0.5f, 0.3f, 0.6f, 0.35f, 0.5f, 0.4f };   // never fully dry or fully wet: that sounds like a drop-out
            const float fbs[]   = { 0.45f, 0.65f, 0.1f, 0.6f, 0.3f, 0.7f };
            const float tones[] = { 5500.0f, 900.0f, 14000.0f, 2500.0f };
            const float ducks[] = { 18.0f, 0.0f, 36.0f, 9.0f };
            q.delayMs  = times[step % 6];
            q.mix      = mixes[(step / 2) % 6];
            q.feedback = fbs[(step / 3) % 6];
            q.toneHz   = tones[step % 4];
            q.amountDb = ducks[(step / 2) % 4];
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
