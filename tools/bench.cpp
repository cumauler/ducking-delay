// Processor-load benchmark for the DuckingDelay DSP core.
//
//   dd_bench [sampleRate]
//
// For each host buffer size it processes 60 s of stereo audio and reports
//   * average load   - processing time as a share of real time
//   * worst buffer   - the slowest single buffer as a share of its deadline
//                      (this is what decides whether audio drops out)
// The worst-buffer figure includes whatever else the operating system was
// doing at that moment, so run it on a quiet machine.
//
// SPDX-License-Identifier: MIT

#include "../src/dsp/DuckingDelay.h"
#include "../tests/Common.h"

#include <chrono>
#include <cstdlib>

int main (int argc, char** argv)
{
    const double sr = argc > 1 ? std::atof (argv[1]) : 48000.0;
    const double seconds = 60.0;

    ddtest::setDenormalsAreZero (true);

    std::printf ("DuckingDelay processor load\n");
    std::printf ("CPU:         %s\n", ddtest::cpuName().c_str());
    std::printf ("Build:       %s, %d-bit, single thread\n",
                #if defined(_MSC_VER)
                 "MSVC",
                #elif defined(__clang__)
                 "Clang",
                #else
                 "GCC",
                #endif
                 static_cast<int> (sizeof (void*) * 8));
    std::printf ("Audio:       %.0f s stereo plucked-string phrase at %.0f Hz\n", seconds, sr);
    std::printf ("Settings:    time 380 ms, feedback 60 %%, mix 50 %%, duck 18 dB (ducking active)\n\n");

    const auto source = ddtest::makePluckPhrase (sr, seconds);

    std::printf ("  buffer   latency    average load    worst buffer    ns/sample\n");
    std::printf ("  ------   -------    ------------    ------------    ---------\n");

    for (int bs : { 16, 32, 64, 128, 256, 512, 1024, 2048 })
    {
        dd::DuckingDelay d;
        dd::Params p;
        p.feedback = 0.6f;
        p.mix = 0.5f;
        d.setParams (p);
        d.prepare (sr);

        auto work = source;
        double best = 1.0e30, worstBlock = 0.0;

        // three passes; keep the fastest average (least disturbed by the OS)
        // but the slowest single buffer seen in any pass
        for (int pass = 0; pass < 3; ++pass)
        {
            work = source;
            d.reset();
            double total = 0.0;
            for (std::size_t pos = 0; pos + static_cast<std::size_t> (bs) <= work.size(); pos += static_cast<std::size_t> (bs))
            {
                const auto t0 = std::chrono::steady_clock::now();
                d.setParams (p);
                d.process (work.l.data() + pos, work.r.data() + pos, bs);
                const auto t1 = std::chrono::steady_clock::now();
                const double dt = std::chrono::duration<double> (t1 - t0).count();
                total += dt;
                worstBlock = std::max (worstBlock, dt);
            }
            best = std::min (best, total);
        }

        const double deadline = bs / sr;
        std::printf ("  %6d   %5.2f ms      %7.3f %%       %7.3f %%      %7.1f\n",
                     bs, 1000.0 * deadline, 100.0 * best / seconds, 100.0 * worstBlock / deadline,
                     1.0e9 * best / (seconds * sr));
    }

    std::printf ("\nAverage load = processing time / real time. 1 %% means 100 instances fit on one core.\n");
    return 0;
}
