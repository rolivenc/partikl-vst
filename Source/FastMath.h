// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

// Branch-free replacements the compiler can vectorise. Errors are far below anything audible (see EngineTests).
namespace fastmath
{
    constexpr float twoPi = 6.28318530717958647692f;

    inline float copySign (float magnitude, float sign) noexcept          // magnitude must be >= 0
    {
        std::uint32_t m, s;
        std::memcpy (&m, &magnitude, 4); std::memcpy (&s, &sign, 4);
        m |= s & 0x80000000u;
        std::memcpy (&magnitude, &m, 4);
        return magnitude;
    }

    // x wrapped to -pi .. pi, for |x| up to about 1e6
    inline float wrapPhase (float x) noexcept
    {
        const float turns = x * (1.0f / twoPi);
        return x - twoPi * (float) (int) (turns + copySign (0.5f, turns));
    }

    // atan2 within about 4e-7 rad (Abramowitz & Stegun 4.4.49 polynomial); atan2 (0, 0) = 0.
    // The signs of real audio spectra are random, so any branch here is mispredicted half the time: there are none.
    inline float atan2 (float y, float x) noexcept
    {
        const float ax = std::fabs (x), ay = std::fabs (y);
        const float t = std::min (ax, ay) / (std::max (ax, ay) + 1.0e-37f), s = t * t;
        float a = ((((((((0.0028662257f * s - 0.0161657367f) * s + 0.0429096138f) * s - 0.0752896400f) * s + 0.1065626393f) * s
                      - 0.1420889944f) * s + 0.1999355085f) * s - 0.3333314528f) * s + 1.0f) * t;
        const float steep = 0.5f - copySign (0.5f, ax - ay);              // 1 when |y| > |x|, else 0
        a += steep * (1.57079632679f - 2.0f * a);
        const float left = 0.5f - copySign (0.5f, x);                     // 1 when x < 0, else 0
        a += left * (3.14159265359f - 2.0f * a);
        return copySign (a, y);
    }

    // sin (x) for |x| <= pi / 2, within about 1e-7 (Abramowitz & Stegun 4.3.97)
    inline float sinQuarter (float x) noexcept
    {
        const float s = x * x;
        return x * (1.0f + s * (-0.1666666664f + s * (0.0083333315f + s * (-0.0001984090f + s * (0.0000027526f - s * 0.0000000239f)))));
    }
    // for |x| <= pi (use wrapPhase first)
    inline float cosWrapped (float x) noexcept { return sinQuarter (1.57079632679f - std::fabs (x)); }
    inline float sinWrapped (float x) noexcept { const float a = std::fabs (x); return copySign (1.0f, x) * sinQuarter (std::min (a, 3.14159265359f - a)); }

    // 2^(cents / 1200) for up to +-100 cents, within about 5e-7
    inline float centsToRatio (float cents) noexcept
    {
        const float x = cents * (0.69314718056f / 1200.0f);
        return 1.0f + x * (1.0f + x * (0.5f + x * (1.0f / 6.0f)));
    }
}
