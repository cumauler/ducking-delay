// Processor-load benchmark for the DuckingDelay DSP core.
//
//   dd_bench [sampleRate]
//
// For each host buffer size it processes 60 s of stereo audio three times
// and reports
//   * average load - processing time as a share of real time
//   * 99.9 % buffer - 999 of 1000 buffers finished within this share of
//                     their deadline
//   * worst buffer  - the single slowest buffer
// The last two include whatever else the operating system was doing at that
// instant (this tool runs at normal priority, an audio host does not), so
// run it on a quiet machine and read "worst buffer" as an upper bound.
//
// SPDX-License-Identifier: MIT

#include "../src/dsp/DuckingDelay.h"
#include "../tests/Common.h"

#include <algorithm>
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

    std::printf ("  buffer   latency   average load   99.9 %% buffer   worst buffer   ns/sample\n");
    std::printf ("  ------   -------   ------------   -------------   ------------   ---------\n");

    for (int bs : { 16, 32, 64, 128, 256, 512, 1024, 2048 })
    {
        dd::DuckingDelay d;
        dd::Params p;
        p.feedback = 0.6f;
        p.mix = 0.5f;
        d.setParams (p);
        d.prepare (sr);

        auto work = source;
        double best = 1.0e30;
        std::vector<double> blockTimes;
        blockTimes.reserve (3 * (source.size() / static_cast<std::size_t> (bs) + 1));

        // three passes; keep the fastest average (least disturbed by the OS)
        // and the timing of every single buffer from all passes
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
                blockTimes.push_back (dt);
            }
            best = std::min (best, total);
        }

        std::sort (blockTimes.begin(), blockTimes.end());
        const double p999 = blockTimes[static_cast<std::size_t> (0.999 * static_cast<double> (blockTimes.size() - 1))];
        const double worst = blockTimes.back();

        const double deadline = bs / sr;
        std::printf ("  %6d   %5.2f ms      %7.3f %%       %7.3f %%      %7.2f %%     %7.1f\n",
                     bs, 1000.0 * deadline, 100.0 * best / seconds, 100.0 * p999 / deadline,
                     100.0 * worst / deadline, 1.0e9 * best / (seconds * sr));
    }

    std::printf ("\nAverage load = processing time / real time. 1 %% means 100 instances fit on one core.\n");
    return 0;
}
