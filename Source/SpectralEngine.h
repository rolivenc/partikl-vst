// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <array>
#include <memory>
#include "HarmonicTuning.h"
#include "RealFFT.h"

struct EngineParams
{
    float depth        = 0.6f;     // 0..1   level of the tuned layer (equal-power blend with the untouched signal)
    float rangeCents   = 600.0f;   // capture range: only partials within this many cents of a chord tone are tuned (>=600 = all)
    float focus        = 0.0f;     // 0..1   ENGINE scale: 0 = tune every bin, 1 = only strong tonal peaks (the Focus KNOB is inverted: 100% = every bin)
    float spreadCents  = 20.0f;    // 0..100 detuned unison voices per chord tone
    float envelope     = 0.5f;     // 0..1   0 = line level follows the partials, 1 = follows the smooth spectral contour
    float toneDbPerOct = -1.5f;    // tilt of the tuned layer around 1 kHz
    float ring         = 0.0f;     // 0..1   resonant sustain of the chord lines
    float mix          = 1.0f;
    float grainAmount  = 0.0f;     // 0..1   level of the partial-grain shimmer layer (additive)
    float grainSizeMs  = 120.0f;   // grain length
    float grainDensity = 24.0f;    // grains per second
    int   grainMode    = 4;        // 0 same, 1 octave up, 2 octave up/down, 3 chord climb, 4 shimmer
    int   root         = 0;
    int   chord        = 0;
    bool  customOn     = false;    // custom chord overrides `chord`
    int   customMask   = 0x91;     // absolute pitch classes, bit 0 = C (default C E G)
    float lowCutHz     = 80.0f;    // edges of the processed band
    float highCutHz    = 12000.0f;
    bool  cutOutside   = false;    // false: outside the band bypasses (dry), true: outside is removed
    bool  zeroLatency  = false;    // true: the frame holds ONLY the tuned layer (dry path is handled in the time domain, 0 latency)
};

/**  Phase-vocoder "harmonic resonator" for one channel.

     1. Every FFT bin's true frequency is measured from its phase advance and assigned to the nearest
        chord tone (only if it is inside Range and, with Focus, a tonal peak).
     2. Energy that lands on a chord tone is merged into one "line". Envelope blends the line level between
        the captured partial energy and the input's smoothed spectral contour sampled at the line.
     3. Each line is re-synthesised as up to 3 slowly drifting, detuned sinusoids (Spread) using the exact
        Hann main-lobe kernel, with optional resonant sustain (Ring) and tilt (Tone).
     4. Shimmer: short grains of chord-tone sinusoids (octave up, chord climb ...) scattered from the live lines.
     5. High-quality mode: the tuned layer is blended with the untouched bins in the SAME STFT frame (equal power), so the
        dry/bypass path is perfectly time-aligned and linear-phase (latency = one window).
     6. Zero-latency mode: the frame only contains the tuned layer (band-limited); the processor keeps the live
        dry signal un-delayed, so the tuned layer arrives one window late like a resonator pre-delay.     */
class SpectralEngine
{
public:
    static constexpr int numSizes = 4;
    static constexpr int sizes[numSizes] = { 512, 1024, 2048, 4096 };
    static constexpr int maxSize  = 4096;
    static constexpr int overlap  = 4;
    static constexpr int numSlots = 480;      // display resolution for the spectrum view
    static constexpr int maxLines = 160;      // indexed by MIDI note
    static constexpr int voicesPerLine = 3;
    static constexpr int maxGrains = 128;

    SpectralEngine();

    void prepare (double sampleRate);
    void setWindowSizeIndex (int index);      // resets internal state
    int  getWindowSizeIndex() const noexcept  { return sizeIndex; }
    int  getWindowSize() const noexcept       { return size; }
    int  getLatencySamples() const noexcept   { return size; }
    void reset();
    void setGrainSeed (int seed) { grainRng.setSeed (seed); }

    void setParams (const EngineParams& p) noexcept { params = p; }
    void setPublishVisualData (bool shouldPublish) noexcept { publishViz.store (shouldPublish, std::memory_order_relaxed); }

    /** Returns the main (dry + tuned) signal. The shimmer grains come out separately via getGrainOutput()
        (valid right after processSample) so the processor can feed them to the delay. */
    float processSample (float x) noexcept
    {
        inRing[wp] = x;
        wp = (wp + 1) & (size - 1);

        const float y = olaBuf[rp];
        olaBuf[rp] = 0.0f;
        grainOut = olaGrain[rp];
        olaGrain[rp] = 0.0f;
        rp = (rp + 1) & (size - 1);

        if (++hopCount >= hop)
        {
            hopCount = 0;
            processFrame();
        }
        return y;
    }

    float getGrainOutput() const noexcept { return grainOut; }

    // ---- visual data (written by the audio thread, read by the GUI) ----
    static float slotFrequency (int slot) noexcept
    {
        return 20.0f * std::pow (1000.0f, (float) slot / (float) (numSlots - 1));
    }
    float getVizOffsetSemitones (int slot) const noexcept { return vizOffset[slot].load (std::memory_order_relaxed); }
    float getVizLevelDb (int slot) const noexcept         { return vizLevel[slot].load (std::memory_order_relaxed); }

private:
    void processFrame() noexcept;
    void overlapAdd (float* ring) noexcept;   // fftData -> windowed into a ring buffer at rp
    void rebuildWindow();
    float peakBin (int k) const noexcept;
    bool findCutSplatter() noexcept;          // audio cut in / out of silence inside this frame -> fills `keep`
    void rebuildBandMask (float lowHz, float highHz) noexcept;

    // MIDI note -> frequency / FFT bin tables (rebuilt with the window or sample rate), covering every note a bin can map to
    static constexpr int noteLo = -48, noteCount = 256;
    float noteHzOf (int n) const noexcept  { const int i = n - noteLo; return (unsigned) i < (unsigned) noteCount ? noteHz[i]  : ht::midiToHz ((float) n); }
    float noteBinOf (int n) const noexcept { const int i = n - noteLo; return (unsigned) i < (unsigned) noteCount ? noteBin[i] : ht::midiToHz ((float) n) / binHzCached; }

    static constexpr int maxBins = maxSize / 2 + 1;

    double sampleRate = 44100.0;
    int sizeIndex = 2, size = 2048, hop = 512;
    int wp = 0, rp = 0, hopCount = 0;
    std::atomic<bool> publishViz { false };
    EngineParams params;

    std::array<std::unique_ptr<RealFFT>, numSizes> ffts;
    float inRing[maxSize] {}, olaBuf[maxSize] {}, olaGrain[maxSize] {}, window[maxSize] {}, synthWindow[maxSize] {};
    float grainOut = 0.0f;
    float Gre[maxBins] {}, Gim[maxBins] {};
    float fftData[2 * maxSize] {};

    float Xre[maxBins] {}, Xim[maxBins] {}, Yre[maxBins] {}, Yim[maxBins] {};
    float mask[maxBins] {}, trueBin[maxBins] {}, phase[maxBins] {}, energy[maxBins] {}, lastPhase[maxBins] {};
    float acc[maxBins] {}, wt[maxBins] {}, anchorBest[maxBins] {};
    int   anchorNote[maxBins] {};
    float keep[maxBins] {}, edgeGain[maxSize] {};        // hard start / stop handling (see findCutSplatter)
    float cumAll[maxBins + 2] {}, cumW[maxBins + 2] {};
    int   loIdx[maxBins] {}, hiIdx[maxBins] {};          // +-1/4 octave smoothing window per bin

    // cached per window size / sample rate / band setting (the band mask only changes when Low / High cut move)
    float binHzCached = 1.0f, midiAtBin1 = 0.0f;         // midiAtBin1 = MIDI pitch of a partial at exactly bin 1
    float maskLowHz = -1.0f, maskHighHz = -1.0f;
    float noteHz[noteCount] {}, noteBin[noteCount] {}, noteLog2k[noteCount] {};   // noteLog2k = log2 (Hz / 1 kHz), for the Tone tilt
    int   slotBin[numSlots] {};

    // per-line state (indexed by MIDI note)
    float ampState[maxLines] {};
    float voicePhase[maxLines * voicesPerLine] {}, lfoPhase[maxLines * voicesPerLine] {};
    float lfoInc[maxLines * voicesPerLine] {}, voiceRand[maxLines * voicesPerLine] {};

    struct Grain { bool active = false; float bin = 0.0f, amp = 0.0f, phase = 0.0f; int age = 0, len = 1; };
    Grain grains[maxGrains];
    float spawnAcc = 0.0f;
    juce::Random grainRng { 0x6a1d };

    std::atomic<float> vizOffset[numSlots], vizLevel[numSlots];
    juce::Random rng { 0x5eed };
};
