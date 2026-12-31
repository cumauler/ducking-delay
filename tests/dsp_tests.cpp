// Offline tests for the DuckingDelay DSP core.
//
//   dd_tests            run everything, exit code 0 only if all tests pass
//
// The click test is the important one: it drives the delay with a steady tone
// (whose curvature is known exactly), slams every parameter around at random
// moments with random host buffer sizes, and checks that the output never
// jumps by more than a smooth signal could. A control run with smoothing
// switched off must FAIL the same check, which proves the detector works.
//
// SPDX-License-Identifier: MIT

#include "../src/dsp/DuckingDelay.h"
#include "Common.h"

#include <chrono>
#include <cinttypes>

using dd::DuckingDelay;
using dd::Params;

namespace
{

int failures = 0;

void check (bool ok, const char* what)
{
    std::printf ("    [%s] %s\n", ok ? " ok " : "FAIL", what);
    if (! ok)
        ++failures;
}

constexpr double kTwoPi = 6.283185307179586;

// The presets the automation test jumps between: every control at both ends.
std::vector<Params> automationPresets()
{
    //            time    fb    tone     mix   thr    amount release
    return {
        Params {   20.0f, 0.00f,   400.0f, 0.00f, -60.0f,  0.0f,   40.0f },
        Params {  137.3f, 0.80f, 18000.0f, 1.00f,   0.0f,  0.0f, 2000.0f },
        Params {  500.0f, 0.50f,  5500.0f, 0.50f, -32.0f, 18.0f,  350.0f },
        Params { 1999.0f, 0.80f,  1200.0f, 1.00f, -60.0f, 36.0f,   40.0f },
        Params {   61.0f, 0.65f,  9000.0f, 0.25f, -20.0f, 36.0f,  900.0f },
        Params {  750.0f, 0.00f, 18000.0f, 1.00f,   0.0f,  0.0f,   40.0f },
        Params {  333.3f, 0.80f,   400.0f, 0.75f, -45.0f,  6.0f, 2000.0f },
    };
}

struct ClickResult
{
    double worstCurvature = 0.0;   // max |y[n] - 2 y[n-1] + y[n-2]|
    std::int64_t paramChanges = 0;
    std::int64_t blocks = 0;
};

// Steady two-tone input, abrupt random preset changes, random block sizes.
// With wobbleTime the delay time is also nudged by up to 1.5 ms on every block,
// the way a hand on the Time knob (or host automation) moves it.
ClickResult runAutomation (double sr, double seconds, bool smoothing, unsigned int seed,
                           double freqL, double freqR, double amp, bool wobbleTime = false)
{
    DuckingDelay d;
    d.setSmoothingEnabledForTests (smoothing);
    const auto presets = automationPresets();
    d.setParams (presets[2]);
    d.prepare (sr);

    std::mt19937 rng (seed);
    std::uniform_int_distribution<int> blockDist (1, 1024);
    std::uniform_int_distribution<int> presetDist (0, static_cast<int> (presets.size()) - 1);
    std::uniform_real_distribution<double> gapDist (0.03, 0.40);
    std::uniform_real_distribution<float> nudge (-1.5f, 1.5f);
    Params current = presets[2];

    const auto total = static_cast<std::int64_t> (sr * seconds);
    std::vector<float> l (1024), r (1024);
    std::int64_t pos = 0, nextChange = static_cast<std::int64_t> (sr * 0.5);
    double yl1 = 0, yl2 = 0, yr1 = 0, yr2 = 0;
    ClickResult res;

    while (pos < total)
    {
        const int n = static_cast<int> (std::min<std::int64_t> (blockDist (rng), total - pos));

        if (pos >= nextChange)
        {
            current = presets[static_cast<std::size_t> (presetDist (rng))];
            d.setParams (current);
            nextChange = pos + static_cast<std::int64_t> (sr * gapDist (rng));
            ++res.paramChanges;
        }
        if (wobbleTime)
        {
            current.delayMs = std::min (1999.0f, std::max (20.0f, current.delayMs + nudge (rng)));
            d.setParams (current);
        }

        for (int i = 0; i < n; ++i)
        {
            const double t = static_cast<double> (pos + i) / sr;
            l[static_cast<std::size_t> (i)] = static_cast<float> (amp * std::sin (kTwoPi * freqL * t));
            r[static_cast<std::size_t> (i)] = static_cast<float> (amp * std::sin (kTwoPi * freqR * t));
        }

        d.process (l.data(), r.data(), n);

        for (int i = 0; i < n; ++i)
        {
            const double a = l[static_cast<std::size_t> (i)], b = r[static_cast<std::size_t> (i)];
            if (pos + i >= 2)
            {
                res.worstCurvature = std::max (res.worstCurvature, std::fabs (a - 2.0 * yl1 + yl2));
                res.worstCurvature = std::max (res.worstCurvature, std::fabs (b - 2.0 * yr1 + yr2));
            }
            yl2 = yl1; yl1 = a;
            yr2 = yr1; yr1 = b;
        }

        pos += n;
        ++res.blocks;
    }
    return res;
}

void testClicks()
{
    std::printf ("\n[1] Click test: abrupt automation of every control, random buffer sizes\n");

    const double freqL = 220.0, freqR = 330.0, amp = 0.5;
    const double fbMax = 0.80;

    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        // Largest second difference a smooth result can have:
        //   tone curvature  x  (dry + wet * feedback build-up)
        // + the bend where a 20 ms gain ramp or a 45 ms tap cross-fade starts.
        const double w = kTwoPi * freqR / sr;
        const double toneCurv = amp * w * w;
        const double buildUp = 1.0 / (1.0 - fbMax);
        const double peakWet = amp * buildUp;
        const double rampBend = peakWet / (0.020 * sr) + 2.0 * peakWet / (0.045 * sr);
        const double glidePitch = 1.15 * 1.15;   // a gliding read position bends pitch by up to 15 %
        const double bound = 1.25 * (toneCurv * (1.0 + glidePitch * buildUp) + rampBend);

        const auto smooth = runAutomation (sr, 60.0, true, 11, freqL, freqR, amp);
        const auto raw    = runAutomation (sr, 60.0, false, 11, freqL, freqR, amp);

        std::printf ("    %6.0f Hz: %" PRId64 " parameter jumps, %" PRId64 " blocks of 1..1024 samples\n",
                     sr, smooth.paramChanges, smooth.blocks);
        std::printf ("              worst jump with smoothing    %.6f  (%.1f dBFS)  limit %.6f\n",
                     smooth.worstCurvature, 20.0 * std::log10 (smooth.worstCurvature), bound);
        std::printf ("              worst jump without smoothing %.6f  (%.1f dBFS)  <- control, must fail\n",
                     raw.worstCurvature, 20.0 * std::log10 (raw.worstCurvature));

        const auto wobble = runAutomation (sr, 60.0, true, 23, freqL, freqR, amp, true);
        std::printf ("              worst jump, Time also wobbling   %.6f  (%.1f dBFS)\n",
                     wobble.worstCurvature, 20.0 * std::log10 (wobble.worstCurvature));

        check (smooth.worstCurvature < bound, "no discontinuity with smoothing on");
        check (wobble.worstCurvature < bound, "no discontinuity while the delay time is also moving continuously");
        check (raw.worstCurvature > 4.0 * bound, "control run (smoothing off) is caught by the detector");
    }
}

void testBlockSizeInvariance()
{
    std::printf ("\n[2] Buffer-size invariance: same audio, different host buffer sizes\n");

    const double sr = 48000.0;
    const auto in = ddtest::makePluckPhrase (sr, 12.0);

    auto render = [&] (int blockSize, unsigned int seed)
    {
        DuckingDelay d;
        Params p;
        d.setParams (p);
        d.prepare (sr);
        auto out = in;
        std::mt19937 rng (seed);
        std::uniform_int_distribution<int> dist (1, 3000);
        std::size_t pos = 0;
        while (pos < out.size())
        {
            const int want = blockSize > 0 ? blockSize : dist (rng);
            const int n = static_cast<int> (std::min<std::size_t> (static_cast<std::size_t> (want), out.size() - pos));
            d.process (out.l.data() + pos, out.r.data() + pos, n);
            pos += static_cast<std::size_t> (n);
        }
        return out;
    };

    const auto ref = render (1, 0);
    bool allSame = true;
    for (int bs : { 16, 32, 64, 128, 256, 480, 512, 1024, 2048, 4096, 0 })
    {
        const auto o = render (bs, 99);
        const bool same = std::memcmp (o.l.data(), ref.l.data(), sizeof (float) * ref.size()) == 0
                       && std::memcmp (o.r.data(), ref.r.data(), sizeof (float) * ref.size()) == 0;
        allSame = allSame && same;
        if (bs > 0) std::printf ("    buffer %5d: %s\n", bs, same ? "bit-identical to buffer 1" : "DIFFERENT");
        else        std::printf ("    random 1..3000: %s\n", same ? "bit-identical to buffer 1" : "DIFFERENT");
    }
    check (allSame, "output is bit-identical for every buffer size");
}

void testEchoTiming()
{
    std::printf ("\n[3] Echo timing and feedback\n");

    const double sr = 48000.0;
    DuckingDelay d;
    Params p;
    p.delayMs = 250.0f; p.feedback = 0.5f; p.toneHz = 18000.0f; p.mix = 1.0f; p.amountDb = 0.0f;
    d.setParams (p);
    d.prepare (sr);

    const int D = 12000;
    std::vector<float> l (static_cast<std::size_t> (4 * D), 0.0f), r (l);
    l[0] = r[0] = 1.0f;
    d.process (l.data(), r.data(), static_cast<int> (l.size()));

    auto peakNear = [&] (int centre, int& where)
    {
        float best = 0.0f;
        for (int i = centre - 50; i <= centre + 50; ++i)
            if (std::fabs (l[static_cast<std::size_t> (i)]) > best) { best = std::fabs (l[static_cast<std::size_t> (i)]); where = i; }
        return best;
    };
    int w1 = 0, w2 = 0, w3 = 0;
    const float e1 = peakNear (D, w1), e2 = peakNear (2 * D, w2), e3 = peakNear (3 * D, w3);
    std::printf ("    echoes at samples %d, %d, %d (expected %d, %d, %d); levels %.3f, %.3f, %.3f\n",
                 w1, w2, w3, D, 2 * D, 3 * D, e1, e2, e3);

    check (w1 == D && w2 == 2 * D && w3 == 3 * D, "echoes land exactly on the delay time");
    check (std::fabs (e1 - 1.0f) < 1.0e-4f, "first echo at full level with 100 % mix");
    check (e2 > 0.30f && e2 <= 0.5f && e3 < e2, "each repeat is quieter by the feedback amount");
    check (std::fabs (l[0]) < 1.0e-6f, "dry signal is silent at 100 % mix");
}

void testDucking()
{
    std::printf ("\n[4] Ducking depth, attack and recovery\n");

    const double sr = 48000.0;
    auto run = [&] (float amountDb, float& grWhilePlaying, float& grAfterAttack, float& grAfterRecovery)
    {
        DuckingDelay d;
        Params p;
        p.delayMs = 100.0f; p.feedback = 0.0f; p.toneHz = 18000.0f; p.mix = 1.0f;
        p.thresholdDb = -40.0f; p.amountDb = amountDb; p.releaseMs = 100.0f;
        d.setParams (p);
        d.prepare (sr);

        const auto playing = static_cast<std::size_t> (1.5 * sr);
        const auto total = static_cast<std::size_t> (3.0 * sr);
        std::vector<float> l (total, 0.0f), r (total, 0.0f);
        for (std::size_t i = 0; i < playing; ++i)
            l[i] = r[i] = static_cast<float> (0.5 * std::sin (kTwoPi * 440.0 * static_cast<double> (i) / sr));

        // process in 64-sample blocks so the meter can be sampled along the way
        double sumSq = 0.0; std::size_t count = 0;
        for (std::size_t pos = 0; pos < total; pos += 64)
        {
            d.process (l.data() + pos, r.data() + pos, 64);
            const double t = static_cast<double> (pos + 64) / sr;
            if (std::fabs (t - 0.08) < 0.001) grAfterAttack = d.getGainReductionDb();
            if (std::fabs (t - 1.40) < 0.001) grWhilePlaying = d.getGainReductionDb();
            if (std::fabs (t - 2.30) < 0.001) grAfterRecovery = d.getGainReductionDb();
        }
        for (auto i = static_cast<std::size_t> (1.0 * sr); i < static_cast<std::size_t> (1.4 * sr); ++i)
        {
            sumSq += static_cast<double> (l[i]) * l[i];
            ++count;
        }
        return std::sqrt (sumSq / static_cast<double> (count));
    };

    float a = 0, b = 0, c = 0, a0 = 0, b0 = 0, c0 = 0;
    const double ducked = run (24.0f, a, b, c);
    const double open = run (0.0f, a0, b0, c0);
    const double measuredDb = 20.0 * std::log10 (ducked / open);

    std::printf ("    echo level while playing: %.2f dB relative to no ducking (asked for -24 dB)\n", measuredDb);
    std::printf ("    meter: %.1f dB after 80 ms, %.1f dB while playing, %.2f dB 0.8 s after the last note\n", b, a, c);

    check (std::fabs (measuredDb + 24.0) < 1.0, "echoes are pushed down by the requested amount");
    check (b < -20.0f, "ducking engages within 80 ms");
    check (c > -0.5f, "echoes are back to full level after the release time");
}

void testStability()
{
    std::printf ("\n[5] Stability: full-scale noise, maximum feedback, every sample rate\n");

    bool allFinite = true;
    double worstPeak = 0.0;
    for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
    {
        DuckingDelay d;
        Params p;
        p.delayMs = 23.0f; p.feedback = 0.95f; p.toneHz = 18000.0f; p.mix = 1.0f; p.amountDb = 0.0f;
        d.setParams (p);
        d.prepare (sr);

        std::mt19937 rng (5);
        std::uniform_real_distribution<float> noise (-1.0f, 1.0f);
        std::vector<float> l (512), r (512);
        const auto blocks = static_cast<int> (20.0 * sr / 512.0);
        for (int b = 0; b < blocks; ++b)
        {
            if (b == blocks / 2) { p.delayMs = 2000.0f; d.setParams (p); }
            for (auto& v : l) v = noise (rng);
            for (auto& v : r) v = noise (rng);
            d.process (l.data(), r.data(), 512);
            for (int i = 0; i < 512; ++i)
            {
                const float v = std::max (std::fabs (l[static_cast<std::size_t> (i)]), std::fabs (r[static_cast<std::size_t> (i)]));
                if (! std::isfinite (v)) allFinite = false;
                worstPeak = std::max (worstPeak, static_cast<double> (v));
            }
        }
    }
    std::printf ("    worst output peak %.2f (limit 20.0 = 1 / (1 - 0.95))\n", worstPeak);
    check (allFinite, "no NaN or infinity");
    check (worstPeak <= 20.0, "feedback loop stays bounded");
}

void testSilenceAndDenormals()
{
    std::printf ("\n[6] Silence tail and denormals (flush-to-zero deliberately OFF)\n");

    ddtest::setDenormalsAreZero (false);
    const double sr = 48000.0;
    DuckingDelay d;
    Params p;
    p.feedback = 0.6f;
    d.setParams (p);
    d.prepare (sr);

    auto burst = ddtest::makePluckPhrase (sr, 2.0);
    const auto t0 = std::chrono::steady_clock::now();
    d.process (burst.l.data(), burst.r.data(), static_cast<int> (burst.size()));
    const auto t1 = std::chrono::steady_clock::now();

    std::vector<float> l (512), r (512);
    std::int64_t subnormals = 0;
    double tailPeak = 0.0;
    const int blocks = static_cast<int> (60.0 * sr / 512.0);
    std::chrono::steady_clock::duration lastTwoSeconds {};
    for (int b = 0; b < blocks; ++b)
    {
        std::fill (l.begin(), l.end(), 0.0f);
        std::fill (r.begin(), r.end(), 0.0f);
        const auto s = std::chrono::steady_clock::now();
        d.process (l.data(), r.data(), 512);
        const auto e = std::chrono::steady_clock::now();
        if (b >= blocks - static_cast<int> (2.0 * sr / 512.0))
        {
            lastTwoSeconds += (e - s);
            for (int i = 0; i < 512; ++i)
                tailPeak = std::max (tailPeak, static_cast<double> (std::fabs (l[static_cast<std::size_t> (i)])));
        }
        for (int i = 0; i < 512; ++i)
        {
            if (std::fpclassify (l[static_cast<std::size_t> (i)]) == FP_SUBNORMAL) ++subnormals;
            if (std::fpclassify (r[static_cast<std::size_t> (i)]) == FP_SUBNORMAL) ++subnormals;
        }
    }
    const double active = std::chrono::duration<double> (t1 - t0).count();
    const double silent = std::chrono::duration<double> (lastTwoSeconds).count();
    std::printf ("    60 s of silence after a phrase: %" PRId64 " subnormal samples, tail level %.1f dBFS\n",
                 subnormals, 20.0 * std::log10 (tailPeak + 1.0e-30));
    std::printf ("    cost of 2 s of audio: %.2f ms while playing, %.2f ms deep in the silent tail\n",
                 1000.0 * active, 1000.0 * silent);

    check (subnormals == 0, "no subnormal numbers reach the output");
    check (tailPeak < 1.0e-9, "the tail decays to silence");
    check (silent < 4.0 * active + 0.002, "processing silence is not slower than processing audio");
    ddtest::setDenormalsAreZero (true);
}

void testMonoPath()
{
    std::printf ("\n[7] Mono (same buffer passed as left and right)\n");

    const double sr = 48000.0;
    auto in = ddtest::makePluckPhrase (sr, 4.0);
    in.r = in.l;

    DuckingDelay a, b;
    a.prepare (sr);
    b.prepare (sr);
    auto stereo = in;
    auto mono = in.l;
    a.process (stereo.l.data(), stereo.r.data(), static_cast<int> (stereo.size()));
    b.process (mono.data(), mono.data(), static_cast<int> (mono.size()));
    check (std::memcmp (mono.data(), stereo.l.data(), sizeof (float) * mono.size()) == 0,
           "mono result matches the stereo result");
}

void testTimeKnobDrag()
{
    std::printf ("\n[8] Turning the Time knob by hand: no flutter\n");

    // A steady tone through the delay (echo only), Time dragged 380 -> 250 ms
    // over two seconds in host-sized steps. The echo's level must stay put.
    // (Cross-fading on every small change would make it dip about ten times a
    // second; an earlier version did exactly that, down to -8.3 dB.)
    const double sr = 48000.0;
    DuckingDelay d;
    Params p;
    p.delayMs = 380.0f; p.feedback = 0.0f; p.toneHz = 18000.0f; p.mix = 1.0f; p.amountDb = 0.0f;
    d.setParams (p);
    d.prepare (sr);

    const int total = static_cast<int> (4.0 * sr);
    std::vector<float> l (static_cast<std::size_t> (total)), r (l);
    for (int i = 0; i < total; ++i)
        l[static_cast<std::size_t> (i)] = r[static_cast<std::size_t> (i)]
            = static_cast<float> (0.3 * std::sin (kTwoPi * 440.0 * static_cast<double> (i) / sr));

    for (int pos = 0; pos < total; pos += 256)
    {
        const double t = static_cast<double> (pos) / sr;
        const double f = std::min (1.0, std::max (0.0, (t - 1.5) / 2.0));
        p.delayMs = static_cast<float> (380.0 - 130.0 * f);
        d.setParams (p);
        d.process (l.data() + pos, r.data() + pos, std::min (256, total - pos));
    }

    // peak level in 5 ms windows (more than two periods of the tone)
    auto peakRange = [&] (double from, double to, double& lo, double& hi)
    {
        lo = 1.0e9; hi = 0.0;
        const int win = static_cast<int> (0.005 * sr);
        for (int w0 = static_cast<int> (from * sr); w0 + win <= static_cast<int> (to * sr); w0 += win)
        {
            double pk = 0.0;
            for (int i = w0; i < w0 + win; ++i)
                pk = std::max (pk, static_cast<double> (std::fabs (l[static_cast<std::size_t> (i)])));
            lo = std::min (lo, pk);
            hi = std::max (hi, pk);
        }
    };
    double lo = 0, hi = 0, restLo = 0, restHi = 0;
    peakRange (0.8, 1.4, restLo, restHi);
    peakRange (1.6, 3.9, lo, hi);
    const double dipDb = 20.0 * std::log10 (lo / restHi);
    const double riseDb = 20.0 * std::log10 (hi / restHi);
    std::printf ("    echo level while dragging: lowest %.2f dB, highest %+.2f dB relative to the knob at rest\n", dipDb, riseDb);

    check (dipDb > -0.5 && riseDb < 0.5, "echo level stays within 0.5 dB while Time is dragged");
}

} // namespace

int main()
{
    ddtest::setDenormalsAreZero (true);
    std::printf ("DuckingDelay DSP tests\nCPU: %s\n", ddtest::cpuName().c_str());

    testClicks();
    testBlockSizeInvariance();
    testEchoTiming();
    testDucking();
    testStability();
    testSilenceAndDenormals();
    testMonoPath();
    testTimeKnobDrag();

    std::printf ("\n%s (%d failed check%s)\n", failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED",
                 failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
