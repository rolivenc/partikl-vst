// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <vector>
#include <cmath>
#include <algorithm>

/** Stereo feedback delay used as the echo stage of the shimmer / grain module.
    - cross-feedback "width" (0 = two independent delays, 1 = full ping-pong) with a small L/R time offset
    - one-knob tone in the feedback path: negative = low-pass (darker repeats), positive = high-pass (thinner repeats)
    - soft-saturated feedback so it can never run away
    - smoothed delay time (no zipper noise)                                                                    */
class StereoDelay
{
public:
    struct Params { float timeMs = 375.0f, feedback = 0.4f, tone = -0.3f, width = 0.5f; };

    static constexpr float maxTimeMs = 6000.0f;          // 1/1 down to 40 bpm
    static constexpr float maxWidthOffset = 0.12f;       // the right side runs up to 12% longer

    void prepare (double sr)
    {
        sampleRate = sr;
        size = (int) (sr * (double) (maxTimeMs * 0.001f * (1.0f + maxWidthOffset))) + 8;
        bufL.assign ((size_t) size, 0.0f);
        bufR.assign ((size_t) size, 0.0f);
        timeSlew = 1.0f - std::exp (-1.0f / (0.06f * (float) sr));
        setParams (params);
        reset();
    }

    void reset()
    {
        std::fill (bufL.begin(), bufL.end(), 0.0f);
        std::fill (bufR.begin(), bufR.end(), 0.0f);
        w = 0; zL = zR = 0.0f;
        curTime = targetTime;
    }

    void setParams (const Params& p)
    {
        params = p;
        params.feedback = std::min (0.95f, std::max (0.0f, p.feedback));
        params.width = std::min (1.0f, std::max (0.0f, p.width));
        params.tone = std::min (1.0f, std::max (-1.0f, p.tone));
        float ms = std::isfinite (p.timeMs) ? std::max (p.timeMs, 1.0f) : 1.0f;
        while (ms > maxTimeMs) ms *= 0.5f;                // too long for the buffer: half the note, so it stays on the beat
        targetTime = ms * 0.001f * (float) sampleRate;
        const float fc = params.tone < 0.0f ? 20000.0f * std::pow (10.0f, params.tone * 1.7f)
                                            : 20.0f * std::pow (10.0f, params.tone * 2.2f);
        coeff = 1.0f - std::exp (-6.2831853f * std::min (fc, 0.45f * (float) sampleRate) / (float) sampleRate);
        highpass = params.tone > 0.02f;
        bypassTone = std::abs (params.tone) < 0.02f;
    }

    inline void process (float inL, float inR, float& outL, float& outR) noexcept
    {
        curTime += (targetTime - curTime) * timeSlew;
        const float tL = curTime, tR = curTime * (1.0f + maxWidthOffset * params.width);
        const float dL = read (bufL, tL), dR = read (bufR, tR);

        float fL = (1.0f - params.width) * dL + params.width * dR;
        float fR = (1.0f - params.width) * dR + params.width * dL;
        if (! bypassTone)
        {
            zL += coeff * (fL - zL);  zR += coeff * (fR - zR);
            fL = highpass ? fL - zL : zL;
            fR = highpass ? fR - zR : zR;
        }
        bufL[(size_t) w] = inL + params.feedback * std::tanh (fL);
        bufR[(size_t) w] = inR + params.feedback * std::tanh (fR);
        if (++w >= size) w = 0;
        outL = dL; outR = dR;
    }

private:
    inline float read (const std::vector<float>& b, float delaySamples) const noexcept
    {
        if (size < 4) return 0.0f;
        delaySamples = std::min (std::max (std::isfinite (delaySamples) ? delaySamples : 1.0f, 1.0f), (float) (size - 3));
        float pos = (float) w - delaySamples;
        if (pos < 0.0f) pos += (float) size;
        const int i0 = std::min (std::max ((int) pos, 0), size - 1);
        const float f = std::min (std::max (pos - (float) i0, 0.0f), 1.0f);
        const int i1 = i0 + 1 >= size ? 0 : i0 + 1;
        return b[(size_t) i0] * (1.0f - f) + b[(size_t) i1] * f;
    }

    double sampleRate = 44100.0;
    int size = 1, w = 0;
    float timeSlew = 0.001f, curTime = 1.0f, targetTime = 1.0f, coeff = 0.5f, zL = 0.0f, zR = 0.0f;
    bool highpass = false, bypassTone = false;
    Params params;
    std::vector<float> bufL, bufR;
};
