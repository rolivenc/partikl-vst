// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#include "SpectralEngine.h"
#include "FastMath.h"

namespace
{
    constexpr float twoPi  = 6.28318530717958647692f;
    constexpr float pi     = 3.14159265358979323846f;
    constexpr float halfPi = 1.57079632679489661923f;

    using fastmath::wrapPhase;

    inline float smoothstep (float e0, float e1, float x) noexcept
    {
        const float t = juce::jlimit (0.0f, 1.0f, (x - e0) / (e1 - e0));
        return t * t * (3.0f - 2.0f * t);
    }

    /*  Adds one windowed sinusoid (bin position f, amplitude a0, phase ph) to a spectrum as the exact Hann
        main-lobe kernel over the 4 nearest bins:   a0 * e^{i (ph - pi d)} * sin(pi d) / (pi d (1 - d^2)),  d = bin - f.
        Neighbouring bins differ by d + 1, which flips the sign of both e^{-i pi d} and sin(pi d); the two flips
        cancel, so ONE sin + ONE sincos cover all 4 bins (was 12 trig calls per partial). Only the two removable
        singularities (d = 0 -> 1, |d| = 1 -> 0.5) keep the alternating sign.                                      */
    inline void addPartial (float* re, float* im, int half, float f, float a0, float ph) noexcept
    {
        const int first = (int) std::floor (f) - 1;
        const float d0 = (float) first - f;                    // in (-2, -1]
        const float rot = wrapPhase (ph - pi * d0);
        const float c0 = fastmath::cosWrapped (rot), s0 = fastmath::sinWrapped (rot);
        const float sinPiD0 = fastmath::cosWrapped (pi * (d0 + 1.5f));     // = sin (pi d0)
        const float A = a0 * sinPiD0 * (1.0f / pi);
        float sign = 1.0f;
        for (int i = 0; i < 4; ++i, sign = -sign)
        {
            const int jj = first + i;
            if (jj < 1 || jj >= half) continue;
            const float d = d0 + (float) i, ad = std::abs (d);
            float kre, kim;
            if (ad < 1.0e-4f)                        { kre = sign * c0;        kim = sign * s0; }
            else if (std::abs (ad - 1.0f) < 1.0e-4f) { kre = sign * 0.5f * c0; kim = sign * 0.5f * s0; }
            else
            {
                const float inv = 1.0f / (d * (1.0f - d * d));
                re[jj] += A * c0 * inv;
                im[jj] += A * s0 * inv;
                continue;
            }
            re[jj] += a0 * kre;
            im[jj] += a0 * kim;
        }
    }
}

constexpr int SpectralEngine::sizes[];

SpectralEngine::SpectralEngine()
{
    for (int i = 0; i < numSizes; ++i)
        ffts[(size_t) i] = std::make_unique<RealFFT> (9 + i);   // 2^9 = 512 ... 2^12 = 4096

    for (auto& v : vizOffset) v.store (0.0f);
    for (auto& v : vizLevel)  v.store (-120.0f);

    setWindowSizeIndex (2);
}

void SpectralEngine::prepare (double sr)
{
    sampleRate = sr;
    rebuildWindow();                                   // bin-dependent tables depend on the rate too
    reset();
}

void SpectralEngine::setWindowSizeIndex (int index)
{
    sizeIndex = juce::jlimit (0, numSizes - 1, index);
    size = sizes[sizeIndex];
    hop  = size / overlap;
    rebuildWindow();
    reset();
}

void SpectralEngine::rebuildWindow()
{
    for (int n = 0; n < size; ++n)
        window[n] = 0.5f - 0.5f * std::cos (twoPi * (float) n / (float) size);   // periodic Hann (exact COLA)

    // sum of w^2 over `overlap` hops = overlap * 0.375 for a Hann window.
    // (JUCE's inverse FFT already divides by N - verified by the bit-exact round-trip test.)
    const float ifftScale = 1.0f / ((float) overlap * 0.375f);
    for (int n = 0; n < size; ++n) synthWindow[n] = window[n] * ifftScale;

    const int half = size / 2;
    for (int k = 0; k <= half; ++k)
    {
        loIdx[k] = juce::jmax (1, (int) std::floor ((float) k * 0.8409f));
        hiIdx[k] = juce::jmin (half, juce::jmax (loIdx[k], (int) std::ceil ((float) k * 1.1892f)));
    }
    loIdx[0] = hiIdx[0] = 0;

    // note / slot tables for this window size and rate
    const double sr = sampleRate > 1000.0 ? sampleRate : 44100.0;
    binHzCached = (float) (sr / (double) size);
    midiAtBin1 = ht::hzToMidi (binHzCached);
    for (int i = 0; i < noteCount; ++i)
    {
        const float hz = ht::midiToHz ((float) (i + noteLo));
        noteHz[i]    = hz;
        noteBin[i]   = hz / binHzCached;
        noteLog2k[i] = std::log2 (hz * 0.001f);
    }
    for (int s = 0; s < numSlots; ++s)
        slotBin[s] = juce::jlimit (1, half - 1, (int) std::lround (slotFrequency (s) / binHzCached));

    maskLowHz = maskHighHz = -1.0f;                    // force the band mask to be rebuilt
}

void SpectralEngine::rebuildBandMask (float lowHz, float highHz) noexcept
{
    maskLowHz = lowHz; maskHighHz = highHz;
    const float edge = 1.0f / 6.0f;                    // half transition width in octaves
    const float invLow = 1.0f / lowHz, invHigh = 1.0f / highHz;
    for (int k = 0; k <= size / 2; ++k)
    {
        const float f = juce::jmax (1.0f, (float) k * binHzCached);
        mask[k] = smoothstep (-edge, edge, std::log2 (f * invLow))
                * (1.0f - smoothstep (-edge, edge, std::log2 (f * invHigh)));
    }
}

void SpectralEngine::reset()
{
    std::fill (inRing, inRing + maxSize, 0.0f);
    std::fill (olaBuf, olaBuf + maxSize, 0.0f);
    std::fill (olaGrain, olaGrain + maxSize, 0.0f);
    grainOut = 0.0f;
    std::fill (lastPhase, lastPhase + maxBins, 0.0f);
    std::fill (acc, acc + maxBins, 0.0f);
    std::fill (ampState, ampState + maxLines, 0.0f);
    for (auto& g : grains) g.active = false;
    spawnAcc = 0.0f;

    for (int i = 0; i < maxLines * voicesPerLine; ++i)
    {
        voicePhase[i] = rng.nextFloat() * twoPi;
        lfoPhase[i]   = rng.nextFloat() * twoPi;
        voiceRand[i]  = rng.nextFloat() * 2.0f - 1.0f;
        const float rateHz = 0.08f + 0.45f * rng.nextFloat();
        lfoInc[i] = twoPi * rateHz * (float) hop / (float) sampleRate;
    }
    wp = rp = hopCount = 0;
}

/*  A sound that starts or stops dead (no fade) puts a step inside the frame. Its click spreads over EVERY bin, and tuning those
    bins turns the click into a burst of the whole chord. To tell click from sound, the frame is measured again with the
    cut faded out: bins that collapse only held the click (keep -> 0, they are left untuned), bins that hold their level
    are real sound (keep = 1). The comparison is relative to the whole frame, so noisy hits, which lose the same amount
    everywhere, are still tuned. Returns false (and costs next to nothing) when there is no silence in the frame.   */
bool SpectralEngine::findCutSplatter() noexcept
{
    constexpr float silence = 1.0e-5f;                 // -100 dBFS
    constexpr int minRun = 32;                         // shorter runs are just zero crossings
    const int N = size, half = N / 2, fade = N / 4;

    // edgeGain = distance to the nearest silent stretch, in samples (0 inside it)
    bool any = false, all = true;
    int run = 0;
    float dist = (float) N;
    for (int n = 0; n < N; ++n)
    {
        dist += 1.0f;
        if (std::abs (inRing[(wp + n) & (N - 1)]) < silence)
        {
            if (++run == minRun) { any = true; for (int j = n - minRun + 1; j < n; ++j) edgeGain[j] = 0.0f; }
            if (run >= minRun) dist = 0.0f;
        }
        else { run = 0; all = false; }
        edgeGain[n] = dist;
    }
    if (! any || all) return false;

    dist = (float) N;
    for (int n = N - 1; n >= 0; --n)
    {
        dist = juce::jmin (dist + 1.0f, edgeGain[n]);
        const float g = dist >= (float) fade ? 1.0f : smoothstep (0.0f, (float) fade, dist);
        fftData[n] = inRing[(wp + n) & (N - 1)] * window[n] * g;
    }
    ffts[(size_t) sizeIndex]->forward (fftData);

    float total = 0.0f, faded = 0.0f;
    for (int k = 0; k <= half; ++k)
    {
        const float e = fftData[2 * k] * fftData[2 * k] + fftData[2 * k + 1] * fftData[2 * k + 1];
        edgeGain[k] = e;                               // reused: energy with the cut faded out
        total += energy[k];  faded += e;
    }
    if (total < 1.0e-12f || faded < 1.0e-12f) return false;

    const float norm = 4.0f * total / faded;            // up to 6 dB below the average drop still counts as sound
    for (int k = 0; k <= half; ++k)
    {
        float a = 0.0f, b = 1.0e-20f;
        for (int j = juce::jmax (0, k - 3); j <= juce::jmin (half, k + 3); ++j) { a += edgeGain[j]; b += energy[j]; }
        keep[k] = juce::jmin (1.0f, norm * a / b);
    }
    return true;
}

// centre of the spectral peak that bin k belongs to
float SpectralEngine::peakBin (int k) const noexcept
{
    const int half = size / 2;
    int p = k;
    for (int step = 0; step < 3; ++step)
    {
        if (p < half - 1 && energy[p + 1] > energy[p]) ++p;
        else if (p > 1 && energy[p - 1] > energy[p]) --p;
        else break;
    }
    const float l = std::sqrt (energy[p - 1]), c = std::sqrt (energy[p]), h = std::sqrt (energy[p + 1]);
    return juce::jmax (0.5f, (float) p + (h - l) / (l + c + h + 1.0e-20f));
}

void SpectralEngine::processFrame() noexcept
{
    const int N = size, half = N / 2;
    if (! (sampleRate > 1000.0)) return;                           // not prepared (or a bogus rate): stay silent instead of dividing by 0
    const float binHz = binHzCached;
    const float expct = twoPi * (float) hop / (float) N;
    const float devToBins = (float) N / (twoPi * (float) hop);     // = overlap / 2pi

    // ---- analysis ----------------------------------------------------------
    const int untilWrap = N - wp;
    for (int n = 0; n < untilWrap; ++n) fftData[n] = inRing[wp + n] * window[n];
    for (int n = untilWrap; n < N; ++n) fftData[n] = inRing[n - untilWrap] * window[n];

    ffts[(size_t) sizeIndex]->forward (fftData);

    cumAll[0] = 0.0f;
    for (int k = 0; k <= half; ++k)
    {
        Xre[k] = fftData[2 * k];
        Xim[k] = fftData[2 * k + 1];
        energy[k] = Xre[k] * Xre[k] + Xim[k] * Xim[k];
    }
    for (int k = 0; k <= half; ++k) phase[k] = fastmath::atan2 (Xim[k], Xre[k]);

    const bool cut = findCutSplatter();

    // ---- settings snapshot -------------------------------------------------
    ht::TuningSettings ts;
    ts.root = params.root;
    ts.chord = params.chord;
    ts.custom = params.customOn;
    ts.customMask = (uint16_t) params.customMask;
    ts.rebuild();
    ht::NearestChord nearestOf;
    nearestOf.build (ts);

    const float depth  = juce::jlimit (0.0f, 1.0f, params.depth);
    const float focus  = juce::jlimit (0.0f, 1.0f, params.focus);
    const float envAmt = juce::jlimit (0.0f, 1.0f, params.envelope);
    const float rangeC = params.rangeCents;
    const bool  fullRange = rangeC >= 599.0f;
    const float mix    = juce::jlimit (0.0f, 1.0f, params.mix);
    const float grainAmt = juce::jlimit (0.0f, 1.0f, params.grainAmount);
    const bool  needLines = depth > 0.0f || grainAmt > 0.0f;
    const float outsideKeep = params.cutOutside ? 0.0f : 1.0f;
    const bool  zl = params.zeroLatency;
    const float ringTau = params.ring < 0.01f ? 0.0f : 0.05f + 2.5f * params.ring * params.ring;
    const float ringDecay = ringTau > 0.0f ? std::exp (-(float) hop / ((float) sampleRate * ringTau)) : 0.0f;
    bool lineUpdated[maxLines] = {};                               // notes whose ring level was refreshed in this frame

    const float lowHz  = juce::jlimit (20.0f, 20000.0f, params.lowCutHz);
    const float highHz = juce::jlimit (lowHz, 20000.0f, params.highCutHz);
    if (lowHz != maskLowHz || highHz != maskHighHz)
        rebuildBandMask (lowHz, highHz);

    const size_t nb = (size_t) half + 1;
    std::fill_n (Yre, nb, 0.0f);  std::fill_n (Yim, nb, 0.0f);
    if (grainAmt > 0.0f) { std::fill_n (Gre, nb, 0.0f);  std::fill_n (Gim, nb, 0.0f); }
    if (focus > 0.0f)
        for (int k = 0; k <= half; ++k) cumAll[k + 1] = cumAll[k] + energy[k];
    std::fill_n (acc, nb, 0.0f);  std::fill_n (wt, nb, 0.0f);
    std::fill_n (anchorBest, nb, 0.0f);
    std::fill_n (anchorNote, nb, -1);

    // ---- true-frequency estimation, capture weights, bin -> chord-tone assignment ----
    bool grainFrameActive = false;
    cumW[0] = 0.0f;
    cumW[1] = 0.0f;
    for (int k = 1; k < half; ++k)
    {
        const float e = energy[k];
        const float ph = phase[k];

        float d = ph - lastPhase[k] - (float) k * expct;
        lastPhase[k] = ph;
        d = wrapPhase (d);

        // the phase advance means nothing across a cut: read the pitch from the spectral peak instead
        const float tb = cut ? peakBin (k) : juce::jmax (0.5f, (float) k + d * devToBins);
        trueBin[k] = tb;

        float eW = 0.0f;
        const float m = mask[k];
        if (needLines && m > 1.0e-4f && e > 1.0e-16f)
        {
            const float midi = midiAtBin1 + 12.0f * std::log2 (tb);          // = hzToMidi (tb * binHz)
            const int   nearestNote = nearestOf.nearest (midi);
            const float nearest = (float) nearestNote;

            float w = 1.0f;
            if (! fullRange)
                w = 1.0f - smoothstep (rangeC * 0.6f, rangeC, std::abs (midi - nearest) * 100.0f);

            if (focus > 0.0f)
            {
                const int lo = juce::jmax (1, juce::jmin (loIdx[k], k - 6)), hi = juce::jmin (half - 1, juce::jmax (hiIdx[k], k + 6));
                const float local = (cumAll[hi + 1] - cumAll[lo]) / (float) (hi - lo + 1);
                const float peak = smoothstep (1.0f, 4.0f, e / (local + 1.0e-20f));
                w *= 1.0f + focus * (peak - 1.0f);
            }

            if (cut) w *= keep[k];                                          // the click of a hard start / stop is not tuned

            wt[k] = w;
            eW = e * m * m * w;
            if (eW > 0.0f)
            {
                const int jn = juce::jlimit (1, half - 1, (int) (noteBinOf (nearestNote) + 0.5f));
                acc[jn] += eW;
                if (eW > anchorBest[jn]) { anchorBest[jn] = eW; anchorNote[jn] = nearestNote; }
            }
        }
        cumW[k + 1] = cumW[k] + eW;
    }
    cumW[half + 1] = cumW[half];

    // ---- build the chord lines and synthesise them ---------------------------------
    if (needLines)
    {
        struct Line { int note; float bin; int anchor; float acc; float env; };
        Line lines[maxLines];
        int numLines = 0;
        int lastAnchor = -1;

        for (int n = 12; n < maxLines - 8; ++n)
        {
            if (! ts.isChordNote (n)) continue;
            const float fHz = noteHzOf (n);
            if (fHz < 20.0f) continue;
            if (fHz > 0.5f * (float) sampleRate) break;

            const float bin = noteBinOf (n);
            const int anchor = juce::jlimit (1, half - 1, (int) (bin + 0.5f));
            const bool collides = (anchor == lastAnchor);           // two lines in one FFT bin (small windows)
            if (collides && anchorNote[anchor] != n) continue;      // keep the line that captured the most energy
            lastAnchor = anchor;

            int prev = n - 12, next = n + 12;
            for (int c = n - 1; c >= n - 12; --c) if (ts.isChordNote (c)) { prev = c; break; }
            for (int c = n + 1; c <= n + 12; ++c) if (ts.isChordNote (c)) { next = c; break; }
            const float capBins = fHz * (std::exp2 (0.5f * (float) (next - n) / 12.0f)
                                         - std::exp2 (-0.5f * (float) (n - prev) / 12.0f)) / binHz;

            const int lo = loIdx[anchor], hi = hiIdx[anchor];
            const float smoothE = (cumW[hi + 1] - cumW[lo]) / (float) (hi - lo + 1);

            Line& L = lines[collides ? numLines - 1 : numLines++];
            L.note = n; L.bin = bin; L.anchor = anchor;
            L.acc = acc[anchor];
            L.env = smoothE * capBins;
        }

        float sumAcc = 0.0f, sumEnv = 0.0f;
        for (int i = 0; i < numLines; ++i) { sumAcc += lines[i].acc; sumEnv += lines[i].env; }

        // total energy is preserved when blending towards the smooth contour
        const float envScale = sumEnv > 1.0e-20f ? juce::jmin (4.0f, sumAcc / sumEnv) : 0.0f;

        const float tunedGain = std::sin (depth * halfPi);
        const float spread = juce::jlimit (0.0f, 100.0f, params.spreadCents);
        const int   V = spread >= 0.5f ? voicesPerLine : 1;
        const float voiceNorm = 1.0f / std::sqrt ((float) V);
        const float tone = params.toneDbPerOct;
        const float toneExp = tone * (1.0f / 6.0206f);

        float lineAmp[maxLines] = {};

        for (int i = 0; i < numLines; ++i)
        {
            const Line& L = lines[i];
            const float E = (1.0f - envAmt) * L.acc + envAmt * envScale * L.env;
            const float M = std::sqrt (E / 1.5f);              // 1.5 = energy of a Hann main lobe

            float amp = juce::jmax (M, ampState[L.note] * ringDecay);
            ampState[L.note] = amp;
            lineUpdated[L.note] = true;
            lineAmp[i] = amp;
            if (amp < 1.0e-9f || depth <= 0.0f) continue;
            if (zl) amp *= mask[L.anchor];                       // zero-latency: the band limit is applied to the tuned layer itself

            amp *= tunedGain * voiceNorm;
            if (toneExp != 0.0f) amp *= std::exp2 (toneExp * noteLog2k[L.note - noteLo]);   // = (fHz / 1 kHz)^(tone / 6.02)

            for (int v = 0; v < V; ++v)
            {
                const int idx = L.note * voicesPerLine + v;
                float off = 0.0f;
                if (V > 1)
                {
                    lfoPhase[idx] = wrapPhase (lfoPhase[idx] + lfoInc[idx]);
                    off = spread * (voiceRand[idx] * 0.7f + 0.3f * fastmath::sinWrapped (lfoPhase[idx]));
                }
                const float f = L.bin * fastmath::centsToRatio (off);
                voicePhase[idx] = wrapPhase (voicePhase[idx] + expct * f);

                addPartial (Yre, Yim, half, f, amp, voicePhase[idx]);
            }
        }

        // ---- partial-grain shimmer: short bursts of chord-tone sinusoids scattered from the live lines ----
        if (grainAmt > 0.0f && numLines > 0)
        {
            const float sizeSec = juce::jlimit (0.01f, 1.0f, params.grainSizeMs * 0.001f);
            const float dens = juce::jlimit (0.5f, 150.0f, params.grainDensity);
            const float gSpread = juce::jlimit (0.0f, 100.0f, params.spreadCents);
            float total = 0.0f;
            for (int i = 0; i < numLines; ++i) total += lineAmp[i];

            spawnAcc += dens * (float) hop / (float) sampleRate * (0.5f + grainRng.nextFloat());
            while (spawnAcc >= 1.0f)
            {
                spawnAcc -= 1.0f;
                if (total < 1.0e-9f) { spawnAcc = 0.0f; break; }        // silent: drop the backlog, or it all fires when sound returns
                int slot = -1;
                for (int g = 0; g < maxGrains; ++g) if (! grains[g].active) { slot = g; break; }
                if (slot < 0) { spawnAcc = 0.0f; break; }

                float r = grainRng.nextFloat() * total;
                int li = 0;
                for (; li < numLines - 1; ++li) { r -= lineAmp[li]; if (r <= 0.0f) break; }

                int target = li;
                float octave = 0.0f;
                const float u = grainRng.nextFloat();
                switch (params.grainMode)
                {
                    case 1:  octave = 12.0f; break;
                    case 2:  octave = u < 0.5f ? 12.0f : -12.0f; break;
                    case 3:  target = juce::jmin (numLines - 1, li + 1 + (int) (grainRng.nextFloat() * 3.0f)); break;
                    case 4:  if (u < 0.45f) octave = 12.0f;
                             else if (u < 0.70f) octave = 24.0f;
                             else if (u < 0.85f) target = juce::jmin (numLines - 1, li + 1 + (int) (grainRng.nextFloat() * 2.0f));
                             break;
                    default: break;
                }

                float f = lines[target].bin * std::exp2 (octave / 12.0f)
                          * std::exp2 ((grainRng.nextFloat() * 2.0f - 1.0f) * gSpread * 0.5f / 1200.0f);
                for (int fold = 0; fold < 16 && f > (float) half - 3.0f; ++fold) f *= 0.5f;     // bounded: never spin on inf / NaN
                for (int fold = 0; fold < 16 && f < 1.5f; ++fold) f *= 2.0f;
                f = juce::jlimit (1.5f, (float) half - 3.0f, std::isfinite (f) ? f : 1.5f);

                Grain& g = grains[slot];
                g.active = true;
                g.bin = f;
                g.amp = lineAmp[li] * (0.5f + 0.5f * grainRng.nextFloat());
                g.age = 0;
                g.len = juce::jmax (2, (int) std::lround (sizeSec * (float) sampleRate / (float) hop * (0.7f + 0.6f * grainRng.nextFloat())));
                g.phase = grainRng.nextFloat() * twoPi;
            }

            const float norm = grainAmt / std::sqrt (juce::jmax (1.0f, dens * sizeSec));
            for (auto& g : grains)
            {
                if (! g.active) continue;
                const float uu = ((float) g.age + 0.5f) / (float) g.len;                  // percussive shimmer envelope
                const float env = uu < 0.15f ? 0.5f - 0.5f * std::cos (pi * uu / 0.15f)
                                             : 0.5f + 0.5f * std::cos (pi * (uu - 0.15f) / 0.85f);
                const float tg = toneExp != 0.0f ? std::exp2 (toneExp * std::log2 (g.bin * binHz * 0.001f)) : 1.0f;
                g.phase = wrapPhase (g.phase + expct * g.bin);
                addPartial (Gre, Gim, half, g.bin, g.amp * env * norm * tg, g.phase);
                grainFrameActive = true;
                if (++g.age >= g.len) g.active = false;
            }
        }
    }

    // notes outside the current chord keep fading, so an old chord's ring can't come back when it is selected again
    for (int n = 0; n < maxLines; ++n)
        if (! lineUpdated[n]) ampState[n] *= ringDecay;

    // ---- combine with the untouched bins (equal power), global mix ---------------
    if (zl)
    {
        for (int k = 0; k <= half; ++k) { fftData[2 * k] = Yre[k]; fftData[2 * k + 1] = Yim[k]; }
    }
    else
    {
        const float dryFull = std::cos (depth * halfPi);                // wt is 0 or 1 for most bins: skip the cos there
        for (int k = 0; k <= half; ++k)
        {
            const float m = mask[k];
            const float w = wt[k];
            const float dryIn = (depth <= 0.0f || w == 0.0f) ? 1.0f : w == 1.0f ? dryFull : std::cos (depth * w * halfPi);
            const float dryW = m * dryIn + (1.0f - m) * outsideKeep;
            const float wetRe = Yre[k] + Xre[k] * dryW;
            const float wetIm = Yim[k] + Xim[k] * dryW;
            fftData[2 * k]     = wetRe * mix + Xre[k] * (1.0f - mix);
            fftData[2 * k + 1] = wetIm * mix + Xim[k] * (1.0f - mix);
        }
    }
    fftData[1] = 0.0f;                              // DC and Nyquist are purely real
    fftData[2 * half + 1] = 0.0f;

    // ---- visual data ---------------------------------------------------------
    if (publishViz.load (std::memory_order_relaxed))
    {
        const float refMag = (float) N * 0.25f;
        const float invRef = 1.0f / refMag;
        for (int s = 0; s < numSlots; ++s)
        {
            const int k = slotBin[s];
            const float offset = 12.0f * std::log2 (trueBin[k] / (float) k);
            vizOffset[s].store (juce::jlimit (-3.0f, 3.0f, offset), std::memory_order_relaxed);
            vizLevel[s].store (20.0f * std::log10 (std::sqrt (energy[k]) * invRef + 1.0e-7f), std::memory_order_relaxed);
        }
    }

    // ---- inverse + overlap-add -------------------------------------------------
    ffts[(size_t) sizeIndex]->inverse (fftData);
    overlapAdd (olaBuf);

    // ---- grains: their own inverse transform / overlap-add, so they can be routed to the delay ----
    if (grainFrameActive)
    {
        for (int k = 0; k <= half; ++k) { fftData[2 * k] = Gre[k]; fftData[2 * k + 1] = Gim[k]; }
        fftData[1] = 0.0f;
        fftData[2 * half + 1] = 0.0f;
        ffts[(size_t) sizeIndex]->inverse (fftData);
        overlapAdd (olaGrain);
    }
}

void SpectralEngine::overlapAdd (float* ring) noexcept
{
    const int untilWrap = size - rp;
    for (int n = 0; n < untilWrap; ++n)    ring[rp + n] += fftData[n] * synthWindow[n];
    for (int n = untilWrap; n < size; ++n) ring[n - untilWrap] += fftData[n] * synthWindow[n];
}
