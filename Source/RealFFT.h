// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <juce_dsp/juce_dsp.h>
#include <algorithm>

// macOS: JUCE's FFT already uses Apple's vDSP. Everywhere else JUCE falls back to a simple, slow FFT, so PFFFT (SIMD) is
// used instead. Define PARTIKL_FORCE_JUCE_FFT=1 to compare the two.
#ifndef PARTIKL_FORCE_JUCE_FFT
 #define PARTIKL_FORCE_JUCE_FFT 0
#endif
#if JUCE_MAC || JUCE_IOS || PARTIKL_FORCE_JUCE_FFT
 #define PARTIKL_USE_PFFFT 0
#else
 #define PARTIKL_USE_PFFFT 1
 #include "ThirdParty/pffft/include/pffft/pffft.h"
#endif

/** Real FFT of 2^order samples with the same data layout and scaling as juce::dsp::FFT's real-only transforms:
    `data` holds 2 * size floats; the spectrum is bins 0 .. size / 2 as interleaved re / im. No allocation after construction. */
class RealFFT
{
public:
   #if PARTIKL_USE_PFFFT
    explicit RealFFT (int order)
        : size (1 << order), setup (pffft_new_setup (size, PFFFT_REAL)),
          time ((float*) pffft_aligned_malloc ((size_t) size * sizeof (float))),
          freq ((float*) pffft_aligned_malloc ((size_t) size * sizeof (float))),
          work ((float*) pffft_aligned_malloc ((size_t) size * sizeof (float))) {}

    ~RealFFT()
    {
        pffft_aligned_free (work); pffft_aligned_free (freq); pffft_aligned_free (time);
        pffft_destroy_setup (setup);
    }

    void forward (float* data) noexcept
    {
        std::copy_n (data, size, time);
        pffft_transform_ordered (setup, time, freq, work, PFFFT_FORWARD);
        std::copy_n (freq, size, data);
        data[1] = 0.0f;                                    // PFFFT packs the (real) Nyquist bin in here
        data[size] = freq[1];
        data[size + 1] = 0.0f;
    }

    void inverse (float* data) noexcept
    {
        std::copy_n (data, size, freq);
        freq[1] = data[size];
        pffft_transform_ordered (setup, freq, time, work, PFFFT_BACKWARD);
        const float scale = 1.0f / (float) size;
        for (int n = 0; n < size; ++n) data[n] = time[n] * scale;
    }

private:
    const int size;
    PFFFT_Setup* setup;
    float *time, *freq, *work;
   #else
    explicit RealFFT (int order) : fft (order) {}
    void forward (float* data) noexcept { std::fill_n (data + fft.getSize(), fft.getSize(), 0.0f); fft.performRealOnlyForwardTransform (data, true); }
    void inverse (float* data) noexcept { fft.performRealOnlyInverseTransform (data); }

private:
    juce::dsp::FFT fft;
   #endif
    JUCE_DECLARE_NON_COPYABLE (RealFFT)
};
