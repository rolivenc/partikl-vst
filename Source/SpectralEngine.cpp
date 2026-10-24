#include "SpectralEngine.h"

namespace
{
    constexpr float twoPi  = 6.28318530717958647692f;
    constexpr float pi     = 3.14159265358979323846f;
    constexpr float halfPi = 1.57079632679489661923f;

    inline float wrapPhase (float x) noexcept { return x - twoPi * std::round (x * (1.0f / twoPi)); }

    inline float smoothstep (float e0, float e1, float x) noexcept
    {
        const float t = juce::jlimit (0.0f, 1.0f, (x - e0) / (e1 - e0));
        return t * t * (3.0f - 2.0f * t);
    }

    // Hann main-lobe kernel (window starting at n = 0), normalised to 1 at delta = 0.
    // Complex value is  e^{-i pi delta} * sinc(delta) / (1 - delta^2)
    inline float hannKernel (float d) noexcept
    {
        const float ad = std::abs (d);
        if (ad < 1.0e-4f)                   return 1.0f;
        if (std::abs (ad - 1.0f) < 1.0e-4f) return 0.5f;
        return std::sin (pi * d) / (pi * d * (1.0f - d * d));
    }
}

constexpr int SpectralEngine::sizes[];

SpectralEngine::SpectralEngine()
{
    for (int i = 0; i < numSizes; ++i)
        ffts[(size_t) i] = std::make_unique<juce::dsp::FFT> (9 + i);   // 2^9 = 512 ... 2^12 = 4096

    for (auto& v : vizOffset) v.store (0.0f);
    for (auto& v : vizLevel)  v.store (-120.0f);

    setWindowSizeIndex (2);
}

void SpectralEngine::prepare (double sr)
{
    sampleRate = sr;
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
    ifftScale = 1.0f / ((float) overlap * 0.375f);

    const int half = size / 2;
    for (int k = 0; k <= half; ++k)
    {
        loIdx[k] = juce::jmax (1, (int) std::floor ((float) k * 0.8409f));
        hiIdx[k] = juce::jmin (half, juce::jmax (loIdx[k], (int) std::ceil ((float) k * 1.1892f)));
    }
    loIdx[0] = hiIdx[0] = 0;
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

void SpectralEngine::processFrame() noexcept
{
    const int N = size, half = N / 2;
    if (! (sampleRate > 1000.0)) return;                           // not prepared (or a bogus rate): stay silent instead of dividing by 0
    const float binHz = (float) sampleRate / (float) N;
    const float expct = twoPi * (float) hop / (float) N;
    const float devToBins = (float) N / (twoPi * (float) hop);     // = overlap / 2pi

    // ---- analysis ----------------------------------------------------------
    for (int n = 0; n < N; ++n)
        fftData[n] = inRing[(wp + n) & (N - 1)] * window[n];
    for (int n = N; n < 2 * N; ++n)
        fftData[n] = 0.0f;

    ffts[(size_t) sizeIndex]->performRealOnlyForwardTransform (fftData, true);

    cumAll[0] = 0.0f;
    for (int k = 0; k <= half; ++k)
    {
        Xre[k] = fftData[2 * k];
        Xim[k] = fftData[2 * k + 1];
        cumAll[k + 1] = cumAll[k] + Xre[k] * Xre[k] + Xim[k] * Xim[k];
    }

    // ---- settings snapshot -------------------------------------------------
    ht::TuningSettings ts;
    ts.root = params.root;
    ts.chord = params.chord;
    ts.custom = params.customOn;
    ts.customMask = (uint16_t) params.customMask;
    ts.rebuild();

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

    const float lowHz  = juce::jlimit (20.0f, 20000.0f, params.lowCutHz);
    const float highHz = juce::jlimit (lowHz, 20000.0f, params.highCutHz);
    const float edge   = 1.0f / 6.0f;                               // half transition width in octaves

    for (int k = 0; k <= half; ++k)
    {
        const float f = juce::jmax (1.0f, (float) k * binHz);
        mask[k] = smoothstep (-edge, edge, std::log2 (f / lowHz))
                * (1.0f - smoothstep (-edge, edge, std::log2 (f / highHz)));
        Yre[k] = Yim[k] = 0.0f;
        Gre[k] = Gim[k] = 0.0f;
        acc[k] = 0.0f;
        wt[k] = 0.0f;
        anchorBest[k] = 0.0f;
        anchorNote[k] = -1;
    }

    // ---- true-frequency estimation, capture weights, bin -> chord-tone assignment ----
    bool grainFrameActive = false;
    cumW[0] = 0.0f;
    cumW[1] = 0.0f;
    for (int k = 1; k < half; ++k)
    {
        const float re = Xre[k], im = Xim[k];
        const float e = re * re + im * im;
        const float mag = std::sqrt (e);
        const float ph = std::atan2 (im, re);

        float d = ph - lastPhase[k] - (float) k * expct;
        lastPhase[k] = ph;
        d = wrapPhase (d);

        const float tb = juce::jmax (0.5f, (float) k + d * devToBins);
        trueBin[k] = tb;
        magnitude[k] = mag;

        float eW = 0.0f;
        const float m = mask[k];
        if (needLines && m > 1.0e-4f && e > 1.0e-16f)
        {
            const float midi = ht::hzToMidi (tb * binHz);
            const float nearest = ht::nearestChordMidi (midi, ts);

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

            wt[k] = w;
            eW = e * m * m * w;
            if (eW > 0.0f)
            {
                const float newBin = ht::midiToHz (nearest) / binHz;
                const int jn = juce::jlimit (1, half - 1, (int) std::lround (newBin));
                acc[jn] += eW;
                if (eW > anchorBest[jn]) { anchorBest[jn] = eW; anchorNote[jn] = (int) std::lround (nearest); }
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
            const float fHz = ht::midiToHz ((float) n);
            if (fHz < 20.0f) continue;
            if (fHz > 0.5f * (float) sampleRate) break;

            const float bin = fHz / binHz;
            const int anchor = juce::jlimit (1, half - 1, (int) std::lround (bin));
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
        const float ringTau = params.ring < 0.01f ? 0.0f : 0.05f + 2.5f * params.ring * params.ring;
        const float decay = ringTau > 0.0f ? std::exp (-(float) hop / ((float) sampleRate * ringTau)) : 0.0f;

        auto addPartial = [&] (float* re, float* im, float f, float a0, float ph)
        {
            const int first = (int) std::floor (f) - 1;
            for (int jj = first; jj <= first + 3; ++jj)
            {
                if (jj < 1 || jj >= half) continue;
                const float delta = (float) jj - f;
                const float a = a0 * hannKernel (delta);
                const float phase = ph - pi * delta;
                re[jj] += a * std::cos (phase);
                im[jj] += a * std::sin (phase);
            }
        };

        float lineAmp[maxLines] = {};

        for (int i = 0; i < numLines; ++i)
        {
            const Line& L = lines[i];
            const float E = (1.0f - envAmt) * L.acc + envAmt * envScale * L.env;
            const float M = std::sqrt (E / 1.5f);              // 1.5 = energy of a Hann main lobe

            float amp = juce::jmax (M, ampState[L.note] * decay);
            ampState[L.note] = amp;
            lineAmp[i] = amp;
            if (amp < 1.0e-9f || depth <= 0.0f) continue;
            if (zl) amp *= mask[L.anchor];                       // zero-latency: the band limit is applied to the tuned layer itself

            const float fHz = L.bin * binHz;
            amp *= tunedGain * voiceNorm * std::pow (fHz * 0.001f, tone * (1.0f / 6.0206f));

            for (int v = 0; v < V; ++v)
            {
                const int idx = L.note * voicesPerLine + v;
                float off = 0.0f;
                if (V > 1)
                {
                    lfoPhase[idx] = wrapPhase (lfoPhase[idx] + lfoInc[idx]);
                    off = spread * (voiceRand[idx] * 0.7f + 0.3f * std::sin (lfoPhase[idx]));
                }
                const float f = L.bin * std::exp2 (off * (1.0f / 1200.0f));
                voicePhase[idx] = wrapPhase (voicePhase[idx] + expct * f);

                addPartial (Yre, Yim, f, amp, voicePhase[idx]);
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
                if (total < 1.0e-9f) break;
                int slot = -1;
                for (int g = 0; g < maxGrains; ++g) if (! grains[g].active) { slot = g; break; }
                if (slot < 0) break;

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
                const float tg = std::pow (g.bin * binHz * 0.001f, params.toneDbPerOct * (1.0f / 6.0206f));
                g.phase = wrapPhase (g.phase + expct * g.bin);
                addPartial (Gre, Gim, g.bin, g.amp * env * norm * tg, g.phase);
                grainFrameActive = true;
                if (++g.age >= g.len) g.active = false;
            }
        }
    }

    // ---- combine with the untouched bins (equal power), global mix ---------------
    if (zl)
    {
        for (int k = 0; k <= half; ++k) { fftData[2 * k] = Yre[k]; fftData[2 * k + 1] = Yim[k]; }
    }
    else
    {
        for (int k = 0; k <= half; ++k)
        {
            const float m = mask[k];
            const float dryIn = depth > 0.0f ? std::cos (depth * wt[k] * halfPi) : 1.0f;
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
    if (publishViz)
    {
        const float refMag = (float) N * 0.25f;
        for (int s = 0; s < numSlots; ++s)
        {
            const int k = juce::jlimit (1, half - 1, (int) std::lround (slotFrequency (s) / binHz));
            const float offset = 12.0f * std::log2 (trueBin[k] / (float) k);
            vizOffset[s].store (juce::jlimit (-3.0f, 3.0f, offset), std::memory_order_relaxed);
            vizLevel[s].store (20.0f * std::log10 (magnitude[k] / refMag + 1.0e-7f), std::memory_order_relaxed);
        }
    }

    // ---- inverse + overlap-add -------------------------------------------------
    ffts[(size_t) sizeIndex]->performRealOnlyInverseTransform (fftData);

    for (int n = 0; n < N; ++n)
        olaBuf[(rp + n) & (N - 1)] += fftData[n] * window[n] * ifftScale;

    // ---- grains: their own inverse transform / overlap-add, so they can be routed to the delay ----
    if (grainFrameActive)
    {
        for (int k = 0; k <= half; ++k) { fftData[2 * k] = Gre[k]; fftData[2 * k + 1] = Gim[k]; }
        fftData[1] = 0.0f;
        fftData[2 * half + 1] = 0.0f;
        for (int n = 2 * (half + 1); n < 2 * N; ++n) fftData[n] = 0.0f;
        ffts[(size_t) sizeIndex]->performRealOnlyInverseTransform (fftData);
        for (int n = 0; n < N; ++n)
            olaGrain[(rp + n) & (N - 1)] += fftData[n] * window[n] * ifftScale;
    }
}
