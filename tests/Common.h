// Shared helpers for the offline tests, the benchmark and the demo renderer.
// No dependencies beyond the C++17 standard library.
// SPDX-License-Identifier: MIT

#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
 #include <xmmintrin.h>
 #include <pmmintrin.h>
 #if defined(_MSC_VER)
  #include <intrin.h>
 #else
  #include <cpuid.h>
 #endif
 #define DD_X86 1
#else
 #define DD_X86 0
#endif

namespace ddtest
{

// Hosts run plug-ins with "flush to zero / denormals are zero" switched on
// (the plug-in does it itself with juce::ScopedNoDenormals). Tests can mirror it.
inline void setDenormalsAreZero (bool on)
{
   #if DD_X86
    _MM_SET_FLUSH_ZERO_MODE (on ? _MM_FLUSH_ZERO_ON : _MM_FLUSH_ZERO_OFF);
    _MM_SET_DENORMALS_ZERO_MODE (on ? _MM_DENORMALS_ZERO_ON : _MM_DENORMALS_ZERO_OFF);
   #else
    (void) on;
   #endif
}

inline std::string cpuName()
{
   #if DD_X86
    unsigned int regs[4] = { 0, 0, 0, 0 };
    char brand[49] = { 0 };
    auto cpuid = [&regs] (unsigned int leaf)
    {
       #if defined(_MSC_VER)
        int r[4];
        __cpuid (r, static_cast<int> (leaf));
        for (int i = 0; i < 4; ++i) regs[i] = static_cast<unsigned int> (r[i]);
       #else
        __get_cpuid (leaf, &regs[0], &regs[1], &regs[2], &regs[3]);
       #endif
    };
    cpuid (0x80000000u);
    if (regs[0] < 0x80000004u)
        return "unknown x86 CPU";
    for (unsigned int i = 0; i < 3; ++i)
    {
        cpuid (0x80000002u + i);
        std::memcpy (brand + 16 * i, regs, 16);
    }
    std::string s (brand);
    const auto first = s.find_first_not_of (' ');
    const auto last = s.find_last_not_of (' ');
    return first == std::string::npos ? "unknown x86 CPU" : s.substr (first, last - first + 1);
   #else
    return "non-x86 CPU";
   #endif
}

struct Stereo
{
    std::vector<float> l, r;
    std::size_t size() const { return l.size(); }
};

// A plucked-string phrase (Karplus-Strong): short notes, then a gap, so both
// "ducked while playing" and "echoes bloom in the gap" are audible.
inline Stereo makePluckPhrase (double sampleRate, double seconds, unsigned int seed = 7)
{
    const auto total = static_cast<std::size_t> (sampleRate * seconds);
    Stereo out;
    out.l.assign (total, 0.0f);
    out.r.assign (total, 0.0f);

    std::mt19937 rng (seed);
    std::uniform_real_distribution<float> noise (-1.0f, 1.0f);

    // A minor pentatonic-ish riff: (start beat, MIDI note). 100 BPM.
    struct Note { double beat; int midi; };
    const Note riff[] = { { 0.0, 57 }, { 0.5, 60 }, { 1.0, 64 }, { 1.5, 67 }, { 2.0, 69 }, { 2.75, 67 }, { 3.25, 64 } };
    const double beat = 60.0 / 100.0;
    const double phraseLen = 8.0 * beat;   // 4 beats of playing + 4 beats of silence

    for (double phraseStart = 0.0; phraseStart < seconds; phraseStart += phraseLen)
    {
        for (const auto& n : riff)
        {
            const double freq = 440.0 * std::pow (2.0, (n.midi - 69) / 12.0);
            const auto period = static_cast<std::size_t> (sampleRate / freq);
            const auto start = static_cast<std::size_t> ((phraseStart + n.beat * beat) * sampleRate);
            const auto len = static_cast<std::size_t> (0.42 * sampleRate);     // short, muted notes
            const auto fadeOut = static_cast<std::size_t> (0.05 * sampleRate);
            if (period < 2 || start >= total)
                continue;

            std::vector<float> ks (period);
            float prevNoise = 0.0f;
            for (auto& v : ks)
            {
                const float w = noise (rng);
                v = 0.5f * (w + prevNoise);   // slightly darker pick
                prevNoise = w;
            }

            std::size_t idx = 0;
            float last = 0.0f;
            const float pan = 0.5f + 0.25f * std::sin (0.9f * static_cast<float> (n.midi));
            for (std::size_t i = 0; i < len && start + i < total; ++i)
            {
                const float cur = ks[idx];
                const float sm = 0.996f * 0.5f * (cur + last);
                ks[idx] = sm;
                last = cur;
                idx = (idx + 1) % period;

                // 3 ms fade-in so the note itself starts without a discontinuity
                const float fadeIn = std::min (1.0f, static_cast<float> (i) / static_cast<float> (0.003 * sampleRate));
                // raised-cosine fade-out so the note also ends without a discontinuity
                float release = 1.0f;
                if (i + fadeOut > len)
                    release = 0.5f - 0.5f * std::cos (3.14159265f * static_cast<float> (len - i) / static_cast<float> (fadeOut));
                const float s = 0.6f * cur * fadeIn * release;
                out.l[start + i] += s * (1.0f - pan);
                out.r[start + i] += s * pan;
            }
        }
    }
    return out;
}

inline bool writeWav16 (const std::string& path, const Stereo& audio, int sampleRate)
{
    FILE* f = std::fopen (path.c_str(), "wb");
    if (f == nullptr)
        return false;

    const std::uint32_t frames = static_cast<std::uint32_t> (audio.size());
    const std::uint32_t dataBytes = frames * 4u;
    auto u32 = [f] (std::uint32_t v) { std::fwrite (&v, 4, 1, f); };
    auto u16 = [f] (std::uint16_t v) { std::fwrite (&v, 2, 1, f); };

    std::fwrite ("RIFF", 1, 4, f); u32 (36u + dataBytes);
    std::fwrite ("WAVEfmt ", 1, 8, f); u32 (16u); u16 (1); u16 (2);
    u32 (static_cast<std::uint32_t> (sampleRate)); u32 (static_cast<std::uint32_t> (sampleRate) * 4u);
    u16 (4); u16 (16);
    std::fwrite ("data", 1, 4, f); u32 (dataBytes);

    // TPDF dither so the 16-bit files do not add their own artefacts
    std::mt19937 rng (1234);
    std::uniform_real_distribution<float> d (-0.5f, 0.5f);
    auto conv = [&] (float v)
    {
        float x = v * 32767.0f + d (rng) + d (rng);
        x = x < -32768.0f ? -32768.0f : (x > 32767.0f ? 32767.0f : x);
        return static_cast<std::int16_t> (std::lrintf (x));
    };
    for (std::uint32_t i = 0; i < frames; ++i)
    {
        const std::int16_t s[2] = { conv (audio.l[i]), conv (audio.r[i]) };
        std::fwrite (s, 2, 2, f);
    }
    std::fclose (f);
    return true;
}

} // namespace ddtest
