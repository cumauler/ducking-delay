// DuckingDelay - framework-independent DSP core.
//
// A stereo delay whose echoes step back while you play and bloom when you
// stop. Everything here is plain C++17 with no dependencies, so it can be
// unit-tested offline and wrapped by any plug-in kit.
//
// Real-time rules followed in process():
//   * no allocation, no locks, no system calls
//   * every parameter is smoothed per sample (no zipper noise)
//   * small delay-time changes glide (a gentle, tape-like pitch bend, no
//     flutter while the Time knob is turned); large jumps cross-fade between
//     two read positions (no click, no pitch sweep)
//   * state advances per sample, so the output does not depend on how the
//     host slices the audio into buffers
//
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <vector>

namespace dd
{

struct Params
{
    float delayMs     = 380.0f;   // 20 .. 2000
    float feedback    = 0.42f;    // 0 .. 0.95
    float toneHz      = 5500.0f;  // 400 .. 18000, low-pass inside the feedback loop
    float mix         = 0.35f;    // 0 .. 1
    float thresholdDb = -32.0f;   // -60 .. 0, playing louder than this starts ducking
    float amountDb    = 18.0f;    // 0 .. 36, how far the echoes are pushed down
    float releaseMs   = 250.0f;   // 40 .. 2000, how fast the echoes come back
};

class DuckingDelay
{
public:
    static constexpr double kMaxDelaySeconds = 2.0;

    void prepare (double sampleRate)
    {
        sr = sampleRate > 1000.0 ? sampleRate : 44100.0;

        const auto needed = static_cast<std::size_t> (std::ceil (sr * kMaxDelaySeconds)) + 8;
        std::size_t size = 1;
        while (size < needed)
            size <<= 1;

        bufL.assign (size, 0.0f);
        bufR.assign (size, 0.0f);
        mask = size - 1;
        maxDelaySamples = static_cast<int> (needed - 8);

        smoothCoef   = onePole (20.0);    // parameter smoothing
        detAttack    = onePole (1.0);     // level detector rise
        detRelease   = onePole (60.0);    // level detector fall
        duckAttack   = onePole (12.0);    // how fast the echoes get out of the way
        hpCoef       = 1.0f - std::exp (-2.0f * kPi * 70.0f / static_cast<float> (sr));
        fadeStep     = 1.0f / static_cast<float> (std::max (1.0, sr * 0.045)); // 45 ms tap cross-fade
        glideCoef    = 1.0 - std::exp (-1.0 / (0.060 * sr));                    // 60 ms glide
        jumpLimit    = 0.040 * sr;                                             // further than 40 ms: cross-fade

        applyTargets();
        reset();
    }

    // Clears all audio state and snaps the smoothed parameters to their targets.
    void reset()
    {
        std::fill (bufL.begin(), bufL.end(), 0.0f);
        std::fill (bufR.begin(), bufR.end(), 0.0f);
        writePos = 0;
        lpL = lpR = hpL = hpR = 0.0f;
        detEnv = 0.0f;
        duckDepth = 0.0f;

        fb = fbTarget;
        dry = dryTarget;
        wet = wetTarget;
        lpCoef = lpCoefTarget;
        amount = amountTarget;

        delayNow = delayOld = static_cast<double> (delayTarget);
        fade = 1.0f;
        fading = false;
        gainReductionDb.store (0.0f, std::memory_order_relaxed);
    }

    // Call once per block (or as often as you like). Cheap; real-time safe.
    void setParams (const Params& p)
    {
        params = p;
        applyTargets();
    }

    // Test hook: with smoothing off, parameter changes land in one sample.
    // Only the test-suite uses this, to prove the click detector can fail.
    void setSmoothingEnabledForTests (bool enabled) { smoothingOn = enabled; }

    // In-place stereo processing. left and right may point to the same buffer.
    void process (float* left, float* right, int numSamples)
    {
        const bool mono = (left == right);
        float gr = 0.0f;

        for (int i = 0; i < numSamples; ++i)
        {
            const float xl = left[i];
            const float xr = mono ? xl : right[i];

            // ---- smoothed parameters -------------------------------------
            if (smoothingOn)
            {
                fb     += smoothCoef * (fbTarget - fb);
                dry    += smoothCoef * (dryTarget - dry);
                wet    += smoothCoef * (wetTarget - wet);
                lpCoef += smoothCoef * (lpCoefTarget - lpCoef);
                amount += smoothCoef * (amountTarget - amount);
            }
            else
            {
                fb = fbTarget; dry = dryTarget; wet = wetTarget; lpCoef = lpCoefTarget;
                amount = amountTarget;
            }

            // ---- delay-time changes ---------------------------------------------
            if (fading)
            {
                fade += fadeStep;
                if (fade >= 1.0f)
                {
                    fade = 1.0f;
                    fading = false;
                }
            }
            if (! fading)
            {
                const double dist = static_cast<double> (delayTarget) - delayNow;
                if (dist != 0.0)
                {
                    if (! smoothingOn)
                    {
                        delayNow = static_cast<double> (delayTarget);
                    }
                    else if (std::fabs (dist) <= jumpLimit)
                    {
                        // Glide: the read position slides, limited to a 15 % pitch bend.
                        double step = glideCoef * dist;
                        step = step > kMaxGlide ? kMaxGlide : (step < -kMaxGlide ? -kMaxGlide : step);
                        delayNow += step;
                        if (std::fabs (static_cast<double> (delayTarget) - delayNow) < 1.0e-3)
                            delayNow = static_cast<double> (delayTarget);   // settle on a whole sample
                    }
                    else
                    {
                        // Jump: cross-fade from the old read position to the new one.
                        delayOld = delayNow;
                        delayNow = static_cast<double> (delayTarget);
                        fade = 0.0f;
                        fading = true;
                    }
                }
            }

            // ---- read the delay line -------------------------------------------
            float dl, dr;
            readAt (delayNow, dl, dr);
            if (fading)
            {
                float ol, orr;
                readAt (delayOld, ol, orr);
                dl = ol + fade * (dl - ol);
                dr = orr + fade * (dr - orr);
            }

            // ---- feedback path: low-pass (tone) + gentle high-pass ----------------
            lpL += lpCoef * (dl - lpL);
            lpR += lpCoef * (dr - lpR);
            hpL += hpCoef * (lpL - hpL);
            hpR += hpCoef * (lpR - hpR);
            const float fl = lpL - hpL;
            const float fr = lpR - hpR;

            bufL[writePos] = xl + fb * fl + kAntiDenormal;
            bufR[writePos] = xr + fb * fr + kAntiDenormal;
            writePos = (writePos + 1) & mask;

            // ---- ducking: follow how loud the player is ---------------------------
            const float level = std::max (std::fabs (xl), std::fabs (xr));
            detEnv += (level > detEnv ? detAttack : detRelease) * (level - detEnv);
            detEnv += kAntiDenormal;

            // 0 below the threshold, 1 once we are kneeDb above it (smoothstep knee)
            const float levelDb = 8.685889638f * std::log (detEnv + 1.0e-9f);
            float t = (levelDb - params.thresholdDb) * (1.0f / kKneeDb);
            t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
            const float want = t * t * (3.0f - 2.0f * t);

            duckDepth += (want > duckDepth ? duckAttack : duckRelease) * (want - duckDepth);
            duckDepth += kAntiDenormal;
            gr = -amount * duckDepth;                         // dB, <= 0
            const float duckGain = std::exp (0.1151292546f * gr);

            // ---- output ------------------------------------------------------------
            const float w = wet * duckGain;
            left[i] = dry * xl + w * dl;
            if (! mono)
                right[i] = dry * xr + w * dr;
        }

        gainReductionDb.store (gr, std::memory_order_relaxed);
    }

    // Current gain reduction applied to the echoes, in dB (0 = none). For meters.
    float getGainReductionDb() const { return gainReductionDb.load (std::memory_order_relaxed); }

    double getSampleRate() const { return sr; }

private:
    static constexpr float kPi = 3.14159265358979f;
    static constexpr float kKneeDb = 12.0f;
    static constexpr float kAntiDenormal = 1.0e-20f;
    static constexpr double kMaxGlide = 0.15;   // samples per sample

    float onePole (double ms) const
    {
        return 1.0f - static_cast<float> (std::exp (-1.0 / (0.001 * ms * sr)));
    }

    // Reads both channels 'delaySamples' behind the write position. Whole-sample
    // delays (the resting state) are read directly; in-between positions, which
    // only occur while gliding, are linearly interpolated.
    void readAt (double delaySamples, float& l, float& r) const
    {
        const auto whole = static_cast<std::size_t> (delaySamples);
        const auto frac = static_cast<float> (delaySamples - static_cast<double> (whole));
        const std::size_t i0 = (writePos - whole) & mask;
        if (frac == 0.0f)
        {
            l = bufL[i0];
            r = bufR[i0];
        }
        else
        {
            const std::size_t i1 = (i0 - 1) & mask;
            l = bufL[i0] + frac * (bufL[i1] - bufL[i0]);
            r = bufR[i0] + frac * (bufR[i1] - bufR[i0]);
        }
    }

    static float clampf (float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

    void applyTargets()
    {
        const float delayMs = clampf (params.delayMs, 1.0f, static_cast<float> (kMaxDelaySeconds * 1000.0));
        delayTarget = std::max (1, std::min (maxDelaySamples,
                                             static_cast<int> (std::lround (delayMs * 0.001 * sr))));

        fbTarget = clampf (params.feedback, 0.0f, 0.95f);

        // Dry stays at full level up to 50 % mix, then fades; wet mirrors it.
        const float mix = clampf (params.mix, 0.0f, 1.0f);
        dryTarget = std::min (1.0f, 2.0f * (1.0f - mix));
        wetTarget = std::min (1.0f, 2.0f * mix);

        const float tone = clampf (params.toneHz, 100.0f, static_cast<float> (0.45 * sr));
        lpCoefTarget = 1.0f - std::exp (-2.0f * kPi * tone / static_cast<float> (sr));

        amountTarget = clampf (params.amountDb, 0.0f, 60.0f);
        duckRelease = onePole (clampf (params.releaseMs, 5.0f, 5000.0f));
    }

    // configuration
    double sr = 44100.0;
    Params params;
    bool smoothingOn = true;

    // delay line
    std::vector<float> bufL, bufR;
    std::size_t mask = 0, writePos = 0;
    int maxDelaySamples = 1;

    // read positions, in samples behind the write position
    int delayTarget = 1;
    double delayNow = 1.0, delayOld = 1.0;
    double glideCoef = 0.001, jumpLimit = 1000.0;
    float fade = 1.0f, fadeStep = 0.001f;
    bool fading = false;

    // smoothed parameters
    float smoothCoef = 0.001f;
    float fb = 0.0f, fbTarget = 0.0f;
    float dry = 1.0f, dryTarget = 1.0f;
    float wet = 0.0f, wetTarget = 0.0f;
    float lpCoef = 1.0f, lpCoefTarget = 1.0f;

    // feedback filters
    float lpL = 0.0f, lpR = 0.0f, hpL = 0.0f, hpR = 0.0f, hpCoef = 0.01f;

    // ducking
    float detAttack = 0.1f, detRelease = 0.001f, detEnv = 0.0f;
    float duckAttack = 0.01f, duckRelease = 0.0001f, duckDepth = 0.0f;
    float amount = 18.0f, amountTarget = 18.0f;

    std::atomic<float> gainReductionDb { 0.0f };
};

} // namespace dd
