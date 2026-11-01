// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <cmath>
#include <algorithm>

/** Zero-latency dry path used by PARTIKL's "Zero Latency" mode.

    The live signal is never delayed. Depth ducks the processed band of the dry signal in the time domain:
        out = in + mix * ( tunedLayer(t - window) - duck * mid(in) )
    where  mid = in - low - high  and  low / high are 4th-order Linkwitz-Riley filters at the Low / High cut.
    Everything outside the band therefore stays untouched, and with duck = 0 the output is bit-identical. */
class ZeroLatencyDuck
{
public:
    void prepare (double sr) { sampleRate = sr; lastLow = lastHigh = -1.0f; reset(); }
    void reset() { for (auto& b : lp) b = Biquad {}; for (auto& b : hp) b = Biquad {}; lastLow = lastHigh = -1.0f; }   // state AND coefficients (redesigned by the next setBand)

    void setBand (float lowHz, float highHz)
    {
        if (std::abs (lowHz - lastLow) < 1.0e-6f && std::abs (highHz - lastHigh) < 1.0e-6f) return;
        lastLow = lowHz; lastHigh = highHz;
        useLow  = lowHz > 24.0f;
        useHigh = highHz < 19000.0f;
        if (useLow)  { design (lp[0], lowHz, false);  lp[1].c = lp[0].c; }
        if (useHigh) { design (hp[0], highHz, true);  hp[1].c = hp[0].c; }
    }

    /** The in-band part of x: the portion of the dry signal that the tuned layer replaces. */
    float midBand (float x) noexcept
    {
        double low = 0.0, high = 0.0;
        if (useLow)  { low  = lp[1].tick (lp[0].tick (x)); }
        if (useHigh) { high = hp[1].tick (hp[0].tick (x)); }
        return (float) ((double) x - low - high);
    }

private:
    struct Biquad
    {
        struct Coeffs { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; } c;
        double z1 = 0, z2 = 0;
        double tick (double x) noexcept
        {
            const double y = c.b0 * x + z1;
            z1 = c.b1 * x - c.a1 * y + z2;
            z2 = c.b2 * x - c.a2 * y;
            return y;
        }
    };

    void design (Biquad& b, float f, bool highpass) const
    {
        const double sr = sampleRate > 1000.0 ? sampleRate : 44100.0;
        const double w0 = 6.283185307179586 * std::min ((double) f, sr * 0.49) / sr;
        const double cs = std::cos (w0), alpha = std::sin (w0) / (2.0 * 0.70710678);
        const double a0 = 1.0 + alpha;
        b.c.a1 = -2.0 * cs / a0;
        b.c.a2 = (1.0 - alpha) / a0;
        if (highpass) { b.c.b0 = (1.0 + cs) * 0.5 / a0; b.c.b1 = -(1.0 + cs) / a0; b.c.b2 = b.c.b0; }
        else          { b.c.b0 = (1.0 - cs) * 0.5 / a0; b.c.b1 =  (1.0 - cs) / a0; b.c.b2 = b.c.b0; }
    }

    double sampleRate = 44100.0;
    float lastLow = -1.0f, lastHigh = -1.0f;
    bool useLow = false, useHigh = false;
    Biquad lp[2], hp[2];
};
