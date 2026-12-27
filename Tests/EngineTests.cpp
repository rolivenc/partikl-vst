// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#include <juce_dsp/juce_dsp.h>
#include "../Source/SpectralEngine.h"
#include "../Source/RealFFT.h"
#include "../Source/FastMath.h"
#include "../Source/StereoDelay.h"
#include "../Source/ZeroLatencyPath.h"
#include "../Source/License/LicenseCore.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <cmath>

static int failures = 0;
#define CHECK(cond, ...) do { if (cond) std::printf("  PASS  "); else { std::printf("  FAIL  "); ++failures; } std::printf(__VA_ARGS__); std::printf("\n"); } while (0)

static const double sr = 48000.0;

static EngineParams base()
{
    EngineParams p;
    p.depth = 1.0f; p.rangeCents = 600; p.focus = 0; p.spreadCents = 0; p.envelope = 0; p.toneDbPerOct = 0;
    p.ring = 0; p.mix = 1; p.root = 0; p.chord = ht::chordMajor; p.lowCutHz = 100; p.highCutHz = 8000; p.cutOutside = false;
    return p;
}

static std::vector<float> run (SpectralEngine& e, const std::vector<float>& in)
{
    std::vector<float> out (in.size());
    for (size_t i = 0; i < in.size(); ++i) { const float m = e.processSample (in[i]); out[i] = m + e.getGrainOutput(); }
    return out;
}

static std::vector<float> spectrum (const std::vector<float>& x, int fftOrder = 15)
{
    const int n = 1 << fftOrder;
    juce::dsp::FFT fft (fftOrder);
    std::vector<float> d (2 * (size_t) n, 0.0f);
    const size_t start = x.size() - (size_t) n;
    for (int i = 0; i < n; ++i)
        d[(size_t) i] = x[start + (size_t) i] * (0.5f - 0.5f * std::cos (6.2831853f * (float) i / (float) n));
    fft.performFrequencyOnlyForwardTransform (d.data(), true);
    d.resize ((size_t) n / 2 + 1);
    return d;
}

static double chordFraction (const std::vector<float>& mag, int root, int chord, double lo, double hi, double tolCents)
{
    ht::TuningSettings ts; ts.root = root; ts.chord = chord; ts.rebuild();
    const double binHz = sr / (2.0 * (double) (mag.size() - 1));
    double in = 0, tot = 0;
    for (size_t k = 1; k < mag.size(); ++k)
    {
        const double f = (double) k * binHz;
        if (f < lo || f > hi) continue;
        const double e = (double) mag[k] * mag[k];
        const double midi = ht::hzToMidi ((float) f);
        const double dist = std::abs (midi - ht::nearestChordMidi ((float) midi, ts)) * 100.0;
        tot += e; if (dist <= tolCents) in += e;
    }
    return tot > 0 ? in / tot : 0;
}

static double bandEnergy (const std::vector<float>& mag, double lo, double hi)
{
    const double binHz = sr / (2.0 * (double) (mag.size() - 1));
    double s = 0;
    for (size_t k = 1; k < mag.size(); ++k) { const double f = (double) k * binHz; if (f >= lo && f < hi) s += (double) mag[k] * mag[k]; }
    return s;
}

static double rms (const std::vector<float>& x, size_t from, size_t to)
{
    double s = 0; for (size_t i = from; i < to; ++i) s += (double) x[i] * x[i];
    return std::sqrt (s / (double) (to - from));
}

static double peakHz (const std::vector<float>& sig)
{
    auto mag = spectrum (sig);
    size_t pk = 1; for (size_t k = 1; k < mag.size(); ++k) if (mag[k] > mag[pk]) pk = k;
    const double a = std::log (mag[pk-1]), b = std::log (mag[pk]), c = std::log (mag[pk+1]);
    return ((double) pk + 0.5 * (a - c) / (a - 2*b + c)) * sr / 32768.0;
}

int main()
{
    juce::Random rnd (1234);
    const size_t len = 48000 * 3;
    std::vector<float> noise (len);
    for (auto& v : noise) v = (rnd.nextFloat() * 2.0f - 1.0f) * 0.3f;
    auto sine = [&] (double hz) { std::vector<float> s (len); for (size_t i = 0; i < len; ++i) s[i] = 0.5f * (float) std::sin (6.283185307 * hz * (double) i / sr); return s; };

    std::printf ("\n=== fast maths ===\n");
    for (int order = 9; order <= 12; ++order)
    {   // the FFT used by the engine must match JUCE's own, bin for bin
        const int N = 1 << order;
        std::vector<float> a ((size_t) N * 2, 0.0f), b; for (int i = 0; i < N; ++i) a[(size_t) i] = noise[(size_t) i] + 0.1f; b = a;
        juce::dsp::FFT ref (order); RealFFT fast (order);
        ref.performRealOnlyForwardTransform (a.data(), true); fast.forward (b.data());
        double err = 0, peak = 0; for (int i = 0; i < N + 2; ++i) { err = std::max (err, (double) std::abs (a[(size_t) i] - b[(size_t) i])); peak = std::max (peak, (double) std::abs (a[(size_t) i])); }
        fast.inverse (b.data()); double trip = 0; for (int i = 0; i < N; ++i) trip = std::max (trip, (double) std::abs (b[(size_t) i] - noise[(size_t) i] - 0.1f));
        CHECK (err < peak * 2.0e-6 && trip < 1.0e-6, "FFT %d matches JUCE's (max diff %.1e of peak), round trip %.1e", N, err / peak, trip);
    }
    {
        double eAtan = 0, eWrap = 0;
        for (int i = 0; i < 400000; ++i)
        {
            const float x = rnd.nextFloat() * 2 - 1, y = rnd.nextFloat() * 2 - 1, p = (rnd.nextFloat() * 2 - 1) * 4000.0f;
            eAtan = std::max (eAtan, (double) std::abs (fastmath::atan2 (y, x) - std::atan2 (y, x)));
            eWrap = std::max (eWrap, (double) std::abs (std::remainder (fastmath::wrapPhase (p) - p, 6.283185307179586)));
        }
        CHECK (eAtan < 1.0e-6 && fastmath::atan2 (0, 0) == 0.0f && eWrap < 2.0e-3, "atan2 within %.1e rad, phase wrap within %.1e rad", eAtan, eWrap);
        double eSin = 0, eCos = 0, eRatio = 0;
        for (int i = -10000; i <= 10000; ++i)
        {
            const float x = 3.1415925f * (float) i / 10000.0f, c = 0.01f * (float) i;
            eSin = std::max (eSin, std::abs ((double) fastmath::sinWrapped (x) - std::sin ((double) x)));
            eCos = std::max (eCos, std::abs ((double) fastmath::cosWrapped (x) - std::cos ((double) x)));
            eRatio = std::max (eRatio, std::abs ((double) fastmath::centsToRatio (c) - std::exp2 ((double) c / 1200.0)));
        }
        CHECK (eSin < 5.0e-7 && eCos < 5.0e-7 && eRatio < 1.0e-6, "sin within %.1e, cos within %.1e, cents ratio within %.1e", eSin, eCos, eRatio);
    }

    for (int si = 0; si < 4; ++si)
    {
        const int N = SpectralEngine::sizes[si];
        std::printf ("\n=== window %d ===\n", N);
        SpectralEngine e; e.prepare (sr); e.setWindowSizeIndex (si);

        { // bypass reconstruction
            auto p = base(); p.depth = 0.0f; e.setParams (p); e.reset();
            auto out = run (e, noise);
            double err = 0; for (size_t i = (size_t) N * 2; i < len; ++i) err = std::max (err, (double) std::abs (out[i] - noise[i - (size_t) N]));
            CHECK (err < 1.0e-4, "depth=0 is a bit-exact delayed copy (latency=%d, max err %.2e)", N, err);
        }
        { // empty band bypass
            auto p = base(); p.lowCutHz = 20; p.highCutHz = 20; e.setParams (p); e.reset();
            auto out = run (e, noise);
            double err = 0; for (size_t i = (size_t) N * 2; i < len; ++i) err = std::max (err, (double) std::abs (out[i] - noise[i - (size_t) N]));
            CHECK (err < 1.0e-4, "band-bypass path is linear-phase transparent (max err %.2e)", err);
        }
        { // noise -> chord, all chord types
            double worst = 1, chroma = 0; int worstIdx = 0;
            for (int c = 0; c < ht::numChords; ++c)
            {
                auto p = base(); p.root = c % 12; p.chord = c; e.setParams (p); e.reset();
                const double f = chordFraction (spectrum (run (e, noise)), p.root, c, 200, 6000, 15);
                if (c == ht::chordChromatic) { chroma = f; continue; }   // checked on its own below
                if (f < worst) { worst = f; worstIdx = c; }
            }
            // 512 can't fully resolve 7-note scales in low keys (~94 Hz bins): allow a little less there
            const double chordMin = N <= 512 ? 0.75 : 0.80;
            CHECK (worst > chordMin, "noise -> every one of %d chords/scales lands on its tones (worst: %s %.1f%%, need > %.0f%%)", ht::numChords - 1, ht::chordTable[worstIdx].name, worst * 100, chordMin * 100);
            // Chromatic has a target every 100 ct, so a 15 ct window is a much harder bar - and the 512 window
            // only resolves ~94 Hz per bin. Expect a clear majority, scaling with resolution.
            const double chromaMin = N <= 512 ? 0.65 : 0.80;
            CHECK (chroma > chromaMin, "noise -> Chromatic lands on semitones (%.1f%%, need > %.0f%%)", chroma * 100, chromaMin * 100);
        }
        { // octave-band tilt: is the tuned layer brighter than the input?
            auto p = base(); e.setParams (p); e.reset();
            auto out = spectrum (run (e, noise)); auto in = spectrum (noise);
            double worst = 0; char buf[200] = ""; 
            for (double lo = 200; lo < 6000; lo *= 2)
            {
                const double d = 10 * std::log10 (bandEnergy (out, lo, lo * 2) / bandEnergy (in, lo, lo * 2));
                std::snprintf (buf + std::strlen (buf), 30, "%+.1f ", d);
                worst = std::max (worst, std::abs (d));
            }
            CHECK (worst < 3.0, "octave-band level vs input (dB, 200-6400 Hz): %s", buf);
        }
        { // depth sweep: tuned energy increases monotonically; depth is an amplitude-blend
            double prev = -1; bool mono = true; double v[5]; int i = 0;
            for (float d : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
            {
                auto p = base(); p.depth = d; e.setParams (p); e.reset();
                v[i] = chordFraction (spectrum (run (e, noise)), 0, ht::chordMajor, 200, 6000, 15);
                if (v[i] < prev - 0.02) mono = false; prev = v[i]; ++i;
            }
            CHECK (mono && v[4] > 0.85, "depth 0/25/50/75/100%% -> %.0f/%.0f/%.0f/%.0f/%.0f%% tuned energy", v[0]*100, v[1]*100, v[2]*100, v[3]*100, v[4]*100);
        }
        { // level stays sane across depth (no loudness cliff)
            double lo = 1e9, hi = 0; const double r0 = rms (noise, len - 24000, len);
            for (float d : { 0.0f, 0.3f, 0.6f, 1.0f }) { auto p = base(); p.depth = d; e.setParams (p); e.reset(); const double r = rms (run (e, noise), len - 24000, len); lo = std::min (lo, r / r0); hi = std::max (hi, r / r0); }
            CHECK (lo > 0.6 && hi < 1.5, "output level across depth stays within %.2f..%.2f x input", lo, hi);
        }
        { // spread widens the lines but keeps them close to the chord
            auto p = base(); p.spreadCents = 0; e.setParams (p); e.reset();
            const double f0 = chordFraction (spectrum (run (e, noise)), 0, ht::chordMajor, 200, 6000, 15);
            p.spreadCents = 30; e.setParams (p); e.reset();
            auto out = spectrum (run (e, noise));
            const double f15 = chordFraction (out, 0, ht::chordMajor, 200, 6000, 15), f60 = chordFraction (out, 0, ht::chordMajor, 200, 6000, 60);
            CHECK (f15 < f0 - 0.1 && f60 > 0.55, "spread 30ct: within 15ct %.0f%% (was %.0f%% at 0), within 60ct %.0f%%", f15 * 100, f0 * 100, f60 * 100);
        }
        { // sine pitch accuracy
            auto p = base(); p.lowCutHz = 50; p.highCutHz = 12000; e.setParams (p); e.reset();
            const double hz = peakHz (run (e, sine (440)));
            CHECK (std::abs (hz - 392.0) < 2.0, "sine 440 Hz (C major) -> %.2f Hz (expect 392.00)", hz);
        }
        { // range: far partials untouched, near partials snapped
            auto p = base(); p.lowCutHz = 50; p.highCutHz = 12000; p.rangeCents = 100; e.setParams (p); e.reset();
            const double far = peakHz (run (e, sine (440))), near = (e.setParams (p), e.reset(), peakHz (run (e, sine (400))));
            CHECK (std::abs (far - 440.0) < 2.0 && std::abs (near - 392.0) < 2.0, "range 100ct: 440 Hz stays %.1f, 400 Hz -> %.1f", far, near);
        }
        { // focus: noise stays mostly dry, a tone still gets tuned
            auto p = base(); p.depth = 1.0f; p.focus = 0.0f; e.setParams (p); e.reset();
            const double a = chordFraction (spectrum (run (e, noise)), 0, ht::chordMajor, 200, 6000, 15);
            p.focus = 1.0f; e.setParams (p); e.reset();
            const double b = chordFraction (spectrum (run (e, noise)), 0, ht::chordMajor, 200, 6000, 15);
            e.setParams (p); e.reset(); const double tone = peakHz (run (e, sine (440)));
            CHECK (b < a - 0.3 && std::abs (tone - 392.0) < 2.0, "focus 100%%: noise tuned %.0f%% (vs %.0f%%), tone still -> %.1f Hz", b * 100, a * 100, tone);
        }
        { // envelope follower: dark input stays dark; sparse input gets lit across neighbouring chord tones
            std::vector<float> dark (len); float z[4] = { 0, 0, 0, 0 };
            for (size_t i = 0; i < len; ++i) { float x = noise[i]; for (auto& zz : z) { zz += 0.04f * (x - zz); x = zz; } dark[i] = x * 8.0f; }
            auto p = base(); p.envelope = 1.0f; e.setParams (p); e.reset();
            auto out = spectrum (run (e, dark)); auto in = spectrum (dark);
            const double dOut = 10 * std::log10 (bandEnergy (out, 3000, 8000) / bandEnergy (out, 100, 500));
            const double dIn  = 10 * std::log10 (bandEnergy (in, 3000, 8000) / bandEnergy (in, 100, 500));
            CHECK (dOut < dIn + 6.0, "envelope 100%%: dark input stays dark (hi/lo band %.1f dB in, %.1f dB out)", dIn, dOut);
            p.envelope = 0.0f; e.setParams (p); e.reset(); auto a = spectrum (run (e, sine (100)));
            p.envelope = 1.0f; e.setParams (p); e.reset(); auto b = spectrum (run (e, sine (100)));
            auto lines = [&] (const std::vector<float>& m) { double peak = 0; for (auto v : m) peak = std::max (peak, (double) v); int c = 0; const double binHz = sr / 32768.0;
                for (size_t k = 2; k + 2 < m.size(); ++k) if (m[k] > m[k-1] && m[k] > m[k+1] && m[k] > peak * 0.03 && (double) k * binHz > 60 && (double) k * binHz < 400) ++c; return c; };
            CHECK (lines (b) > lines (a), "envelope: sparse 100 Hz sine lights %d chord lines at 100%% vs %d at 0%%", lines (b), lines (a));
        }
        { // ring: resonance continues after the input stops
            std::vector<float> burst (len, 0.0f); for (size_t i = 0; i < 24000; ++i) burst[i] = noise[i];
            auto p = base(); p.ring = 0.0f; e.setParams (p); e.reset(); auto o0 = run (e, burst);
            p.ring = 0.8f; e.setParams (p); e.reset(); auto o1 = run (e, burst);
            const size_t t0 = 24000 + (size_t) N + 12000, t1 = t0 + 12000;
            CHECK (rms (o1, t0, t1) > 0.003 && rms (o1, t0, t1) > 20 * rms (o0, t0, t1), "ring: tail rms %.4f (ring 80%%) vs %.5f (off)", rms (o1, t0, t1), rms (o0, t0, t1));
        }
        { // shimmer grains: octave-up energy appears only when the grain layer is on
            auto p = base(); p.depth = 0.0f; p.lowCutHz = 40; p.highCutHz = 12000; p.grainMode = 1; p.grainSizeMs = 200; p.grainDensity = 40; p.spreadCents = 0;
            auto s100 = sine (100);
            p.grainAmount = 0.0f; e.setParams (p); e.reset(); auto off = spectrum (run (e, s100));
            p.grainAmount = 1.0f; e.setParams (p); e.reset(); auto on = spectrum (run (e, s100));
            const double ref = bandEnergy (on, 90, 110), up = bandEnergy (on, 185, 205), upOff = bandEnergy (off, 185, 205);
            CHECK (10 * std::log10 (up / ref) > -30.0 && 10 * std::log10 (upOff / ref) < -60.0,
                   "grains (oct up): energy near 196 Hz is %.1f dB re the 100 Hz source (%.1f dB with grains off)", 10 * std::log10 (up / ref), 10 * std::log10 (upOff / ref));
            auto pn = base(); pn.depth = 0.5f; pn.grainMode = 4; pn.grainAmount = 0.0f; e.setParams (pn); e.reset(); const double r0 = rms (run (e, noise), len - 24000, len);
            pn.grainAmount = 1.0f; e.setParams (pn); e.reset(); const double r1 = rms (run (e, noise), len - 24000, len);
            CHECK (r1 < r0 * 2.0 && r1 > r0 * 0.7, "grain layer at 100%% keeps level sane (rms x%.2f)", r1 / r0);
        }
        { // 1.0.1: ring left over from a chord must fade while another chord is selected, not wait and come back
            auto p = base(); p.depth = 1.0f; p.ring = 0.8f; p.customOn = true; p.lowCutHz = 50;
            const int cMajor = (1 << 0) | (1 << 4) | (1 << 7), fSharpMajor = (1 << 6) | (1 << 10) | (1 << 1);
            p.customMask = cMajor; e.setParams (p); e.reset();
            const auto playing = run (e, sine (261.63));
            const std::vector<float> silence ((size_t) (sr * 20), 0.0f), half ((size_t) (sr * 0.5), 0.0f);
            p.customMask = fSharpMajor; e.setParams (p); run (e, silence);
            p.customMask = cMajor; e.setParams (p);
            const auto back = run (e, half);
            CHECK (rms (back, 0, back.size()) < 1.0e-3 * rms (playing, len - 24000, len), "ring: chord A -> B -> A after 20 s of silence stays silent (rms %.6f, was playing at %.3f)",
                   rms (back, 0, back.size()), rms (playing, len - 24000, len));
        }
        { // 1.0.1: grains must not pile up while the input is silent and then fire together
            auto p = base(); p.depth = 0.0f; p.lowCutHz = 40; p.grainMode = 4; p.grainAmount = 1.0f; p.grainDensity = 120; p.grainSizeMs = 120;
            const auto grainStart = [&] (double silentSeconds)
            {
                double sum = 0;                                        // average of several runs: grains are random
                for (int t = 0; t < 12; ++t)
                {
                    e.setGrainSeed (100 + t); e.setParams (p); e.reset();
                    for (int i = 0; i < (int) (silentSeconds * sr); ++i) e.processSample (0.0f);
                    for (int i = 0; i < 24000; ++i) { e.processSample (0.5f * (float) std::sin (6.283185307 * 220.0 * i / sr)); const double g = e.getGrainOutput(); sum += g * g; }
                }
                return std::sqrt (sum);
            };
            const double fresh = grainStart (0.0), after = grainStart (20.0);
            CHECK (after < fresh * 1.35, "grains: 20 s of silence doesn't cause a burst when sound returns (level x%.2f)", after / fresh);
        }
        { // 1.0.1: a tone that starts / stops dead must not turn its click into a burst of the whole chord
            const size_t from = 24007, to = 96061;
            std::vector<float> cutSine (len, 0.0f);
            for (size_t i = from; i < to; ++i) cutSine[i] = 0.5f * (float) std::cos (6.283185307 * 1000.0 * (double) (i - from) / sr);
            auto p = base(); p.lowCutHz = 50; p.highCutHz = 12000; p.zeroLatency = true; e.setParams (p); e.reset();
            const auto out = run (e, cutSine);
            const auto burst = [&] (size_t start, size_t end)          // loudest moment of everything over 8 semitones away from the tone, dB re the tone
            {
                double worst = 0;
                for (size_t t = start; t < end; t += 512)
                {
                    const auto m = spectrum (std::vector<float> (out.begin() + (long) t, out.begin() + (long) t + 4096), 12);
                    worst = std::max (worst, bandEnergy (m, 40, 630) + bandEnergy (m, 1590, 16000));
                }
                const auto steady = spectrum (std::vector<float> (out.begin() + 60000, out.begin() + 60000 + 4096), 12);
                return 10 * std::log10 (worst / bandEnergy (steady, 900, 1200) + 1.0e-12);
            };
            const double on = burst (from - 4096, from + (size_t) N + 1024), off = burst (to - 3072, to + (size_t) N);
            CHECK (on < -30.0 && off < -30.0, "hard start / stop of a sine: other chord notes stay %.1f / %.1f dB below it (need < -30)", on, off);

            std::vector<float> hits (len, 0.0f);                       // ...while noisy hits out of silence are still tuned
            for (size_t h = 9000; h + 12000 < len; h += 12053) for (size_t i = 0; i < 9000; ++i) hits[h + i] = 2.0f * noise[h + i] * std::exp (-(float) i / 600.0f);
            e.setParams (p); e.reset(); const auto tuned = run (e, hits);
            const double d = 20 * std::log10 (rms (tuned, 0, len) / rms (hits, 0, len));
            CHECK (d > -6.0, "short noise hits out of silence keep their tuned level (%+.1f dB)", d);
        }
        { // cut outside
            std::vector<float> hum = sine (50);
            auto p = base(); p.lowCutHz = 300; p.cutOutside = true; e.setParams (p); e.reset(); auto o1 = run (e, hum);
            p.cutOutside = false; e.setParams (p); e.reset(); auto o2 = run (e, hum);
            CHECK (rms (o1, len - 24000, len) < 0.02 && rms (o2, len - 24000, len) > 0.3, "low cut: hum removed in Cut mode (%.4f), passes in Bypass mode (%.3f)", rms (o1, len-24000, len), rms (o2, len-24000, len));
        }
        { // robustness
            bool ok = true;
            for (int t = 0; t < 60 && ok; ++t)
            {
                EngineParams p; p.depth = rnd.nextFloat(); p.rangeCents = 25 + rnd.nextFloat() * 575; p.focus = rnd.nextFloat(); p.spreadCents = rnd.nextFloat() * 100;
                p.envelope = rnd.nextFloat(); p.toneDbPerOct = rnd.nextFloat() * 12 - 6; p.ring = rnd.nextFloat(); p.root = rnd.nextInt (12); p.chord = rnd.nextInt (ht::numChords);
                p.lowCutHz = 20 + rnd.nextFloat() * 19000; p.highCutHz = p.lowCutHz + rnd.nextFloat() * 5000; p.mix = rnd.nextFloat(); p.cutOutside = rnd.nextBool();
                p.grainAmount = rnd.nextFloat(); p.grainSizeMs = 10 + rnd.nextFloat() * 590; p.grainDensity = 1 + rnd.nextFloat() * 120; p.grainMode = rnd.nextInt (5);
                e.setParams (p);
                for (int i = 0; i < 4096; ++i) { const float y = e.processSample (rnd.nextFloat() * 2 - 1); if (! std::isfinite (y) || std::abs (y) > 50) ok = false; }
            }
            CHECK (ok, "60 random parameter sets x 4096 samples: finite and bounded");
        }
    }

    std::printf ("\n=== stereo delay ===\n");

    // ===================== zero-latency mode =====================
    std::printf ("\n=== zero-latency mode ===\n");
    for (int si = 0; si < 4; ++si)
    {
        const int N = SpectralEngine::sizes[si];
        SpectralEngine e; e.prepare (sr); e.setWindowSizeIndex (si);
        ZeroLatencyDuck dk; dk.prepare (sr);
        auto pipeline = [&] (EngineParams p, float depthDuck, const std::vector<float>& in)
        {
            p.zeroLatency = true; e.setParams (p); e.reset(); dk.prepare (sr); dk.setBand (p.lowCutHz, p.highCutHz);
            std::vector<float> out (in.size());
            for (size_t i = 0; i < in.size(); ++i)
            {
                const float w = e.processSample (in[i]);
                out[i] = in[i] + (w - depthDuck * dk.midBand (in[i])) + e.getGrainOutput();
            }
            return out;
        };
        { // depth 0 -> bit-exact, no delay at all
            auto p = base(); p.depth = 0.0f;
            auto out = pipeline (p, 0.0f, noise);
            double err = 0; for (size_t i = 0; i < len; ++i) err = std::max (err, (double) std::abs (out[i] - noise[i]));
            CHECK (err == 0.0, "[%d] ZL depth=0 is bit-identical to the input with 0 samples of latency", N);
        }
        { // depth 100% -> tuned layer lands on the chord, outside the band untouched
            auto p = base(); p.root = 7; p.chord = ht::chordMinor;
            auto out = pipeline (p, 1.0f, noise);
            const double f = chordFraction (spectrum (out), 7, ht::chordMinor, 300, 6000, 15);
            CHECK (f > 0.70, "[%d] ZL depth=100%% noise -> chord tones (%.1f%% of in-band energy on G minor)", N, f * 100);
            auto sIn = spectrum (noise), sOut = spectrum (out);
            const double d = 10 * std::log10 (bandEnergy (sOut, 10000, 16000) / bandEnergy (sIn, 10000, 16000));
            const double d2 = 10 * std::log10 (bandEnergy (sOut, 20, 50) / bandEnergy (sIn, 20, 50));
            CHECK (std::abs (d) < 1.0 && std::abs (d2) < 0.5, "[%d] ZL outside the band is nearly untouched (high %+.2f dB, low %+.2f dB)", N, d, d2);
        }
        { // in-band level stays comparable to the input (equal-power crossfade)
            auto p = base(); auto out = pipeline (p, 1.0f, noise);
            auto sIn = spectrum (noise), sOut = spectrum (out);
            const double d = 10 * std::log10 (bandEnergy (sOut, 300, 6000) / bandEnergy (sIn, 300, 6000));
            CHECK (std::abs (d) < 3.0, "[%d] ZL in-band level vs input %+.1f dB", N, d);
        }
        { // sine: the dry tone is gone, the chord tone is there
            auto p = base(); p.root = 0; p.chord = ht::chordMajor; p.lowCutHz = 40; p.highCutHz = 12000;
            auto s = std::vector<float> (len); for (size_t i = 0; i < len; ++i) s[i] = 0.5f * (float) std::sin (6.283185307 * 1000.0 * (double) i / sr);
            auto out = pipeline (p, 1.0f, s);
            auto m = spectrum (out); const double binHz = sr / 32768.0;
            double eDry = 0, eChord = 0;
            for (size_t k = 1; k < m.size(); ++k) { const double f = (double) k * binHz; if (std::abs (f - 1000.0) < 8) eDry += (double) m[k] * m[k]; if (std::abs (f - 1046.50) < 8) eChord += (double) m[k] * m[k]; }
            CHECK (eChord > eDry * 20.0, "[%d] ZL 1 kHz sine -> C6 (1046.5 Hz); leftover dry tone is %.1f dB below it", N, 10 * std::log10 (eChord / std::max (eDry, 1e-12)));
        }
    }
    {
        StereoDelay d; d.prepare (sr);
        StereoDelay::Params p; p.timeMs = 100; p.feedback = 0.5f; p.tone = 0.0f; p.width = 0.0f;
        d.setParams (p); d.reset();
        std::vector<float> L (48000, 0.0f), R (48000, 0.0f);
        for (size_t i = 0; i < L.size(); ++i) { float in = i == 0 ? 0.2f : 0.0f, ol, orr; d.process (in, in, ol, orr); L[i] = ol; R[i] = orr; }
        auto peakNear = [&] (size_t c) { float m = 0; for (size_t i = c - 20; i < c + 20; ++i) m = std::max (m, std::abs (L[i])); return m; };
        CHECK (std::abs (peakNear (4800) - 0.2f) < 0.01f && std::abs (peakNear (9600) - 0.0987f) < 0.01f,
               "delay: echoes at 100 ms (%.3f of 0.200), 50%% feedback decays (second echo %.3f)", peakNear (4800), peakNear (9600));
        p.width = 1.0f; d.setParams (p); d.reset();
        std::vector<float> L2 (48000, 0.0f), R2 (48000, 0.0f);
        for (size_t i = 0; i < L2.size(); ++i) { float in = i == 0 ? 1.0f : 0.0f; d.process (in, 0.0f, L2[i], R2[i]); }
        double eR = 0; for (size_t i = 8000; i < 20000; ++i) eR += (double) R2[i] * R2[i];
        CHECK (eR > 1.0e-4, "delay: width 100%% ping-pongs energy into the other channel (R energy %.4f)", eR);
        // 1.0.1: long synced notes at slow tempos (1/1 at 70 bpm = 3429 ms) must arrive in time, on both sides
        for (double bpm : { 140.0, 90.0, 70.0, 45.0 })
        {
            StereoDelay s; s.prepare (sr); StereoDelay::Params q; q.timeMs = (float) (240000.0 / bpm); q.feedback = 0; q.tone = 0; q.width = 0.5f; s.setParams (q); s.reset();
            float ml = 0, mr = 0; double tl = 0, tr = 0;
            for (int i = 0; i < (int) (sr * 7); ++i) { float ol, orr; const float in = i == 0 ? 1.0f : 0.0f; s.process (in, in, ol, orr);
                if (std::abs (ol) > ml) { ml = std::abs (ol); tl = i * 1000.0 / sr; } if (std::abs (orr) > mr) { mr = std::abs (orr); tr = i * 1000.0 / sr; } }
            CHECK (std::abs (tl - q.timeMs) < 2.0 && std::abs (tr - q.timeMs * 1.06) < 2.0, "delay: 1/1 at %.0f bpm = %.0f ms -> L %.0f, R %.0f ms (width offset 6%%)", bpm, q.timeMs, tl, tr);
        }
        { // slower than the buffer can hold: drop to half the note, so it stays on the grid
            StereoDelay s; s.prepare (sr); StereoDelay::Params q; q.timeMs = 240000.0f / 25.0f; q.feedback = 0; q.tone = 0; q.width = 0; s.setParams (q); s.reset();
            float ml = 0; double tl = 0;
            for (int i = 0; i < (int) (sr * 7); ++i) { float ol, orr; s.process (i == 0 ? 1.0f : 0.0f, 0, ol, orr); if (std::abs (ol) > ml) { ml = std::abs (ol); tl = i * 1000.0 / sr; } }
            CHECK (std::abs (tl - 4800.0) < 2.0, "delay: 1/1 at 25 bpm (9600 ms) falls back to 1/2 (%.0f ms, expect 4800)", tl);
        }
        // tone: low-pass in the feedback path darkens repeats
        auto hfRatio = [&] (float tone) {
            StereoDelay dd; dd.prepare (sr); StereoDelay::Params q; q.timeMs = 50; q.feedback = 0.8f; q.tone = tone; q.width = 0; dd.setParams (q); dd.reset();
            juce::Random r (5); double eIn = 0, eOut = 0; float ol, orr;
            for (int i = 0; i < 48000; ++i) { float x = i < 2400 ? (r.nextFloat() * 2 - 1) * 0.5f : 0.0f; dd.process (x, x, ol, orr); if (i > 12000) eOut += (double) ol * ol; }
            return eOut; };
        const double eFlat = hfRatio (0.0f), eDark = hfRatio (-0.9f);
        CHECK (eDark < eFlat * 0.6, "delay: tone -90%% makes the repeats quieter/darker (energy %.4f vs %.4f flat)", eDark, eFlat);
        bool ok = true; juce::Random r (9);
        p.feedback = 0.95f; p.width = 1.0f; p.tone = 0.5f; p.timeMs = 20; d.setParams (p); d.reset();
        for (int i = 0; i < 480000 && ok; ++i) { float ol, orr; d.process (r.nextFloat() * 2 - 1, r.nextFloat() * 2 - 1, ol, orr); if (! std::isfinite (ol) || std::abs (ol) > 20.0f) ok = false; if (i == 100000) { p.timeMs = 1500; d.setParams (p); } }
        CHECK (ok, "delay: 95%% feedback + ping-pong + time jumps stays finite and bounded");
    }
    {
        std::printf ("\n-- licence --\n");
        using namespace LicenseCore;
        Record r; r.key = "85DB562A-C11D4B06-A2335A6B-8C079166"; r.email = "buyer@example.com"; r.activatedOn = "2026-11-01"; r.uses = 1;
        const auto m = machineHash();
        CHECK (m.length() == 64, "licence: machine hash is a SHA-256 (%d chars)", m.length());
        CHECK (fromXml (toXml (r, m), m).has_value(), "licence: a written licence file reads back on the same computer");
        CHECK (! fromXml (toXml (r, m), "other-machine").has_value(), "licence: a licence file copied to another computer is rejected");
        CHECK (! fromXml (toXml (r, m).replace ("buyer@example.com", "thief@example.com"), m).has_value(), "licence: an edited licence file is rejected");
        CHECK (! fromXml ("garbage", m).has_value(), "licence: garbage is rejected");
        CHECK (looksLikeKey (" 85DB562A-C11D4B06-A2335A6B-8C079166 \n") && ! looksLikeKey ("hello world"), "licence: key shape check");

        auto reply = [] (const char* json) { return juce::JSON::parse (juce::String (json)); };
        auto ok = evaluate (reply (R"({"success":true,"uses":0,"purchase":{"email":"a@b.c","refunded":false,"chargebacked":false}})"), true);
        CHECK (ok.ok && ok.email == "a@b.c", "licence: valid unused key passes the pre-check");
        CHECK (! evaluate (reply (R"({"success":true,"uses":3,"purchase":{"refunded":false}})"), true).ok, "licence: 3 computers already -> refused before counting");
        CHECK (evaluate (reply (R"({"success":true,"uses":3,"purchase":{"refunded":false}})"), false).ok, "licence: the 3rd activation itself is allowed");
        CHECK (! evaluate (reply (R"({"success":true,"uses":4,"purchase":{}})"), false).ok, "licence: a 4th activation is refused");
        CHECK (! evaluate (reply (R"({"success":true,"uses":0,"purchase":{"refunded":true}})"), true).ok, "licence: refunded purchase refused");
        CHECK (! evaluate (reply (R"({"success":true,"uses":0,"purchase":{"chargebacked":true}})"), true).ok, "licence: charged-back purchase refused");
        const auto bad = evaluate (reply (R"({"success":false,"message":"That license does not exist for the provided product."})"), true);
        CHECK (! bad.ok && bad.message.contains ("wasn't found"), "licence: unknown key gives a friendly message");
        CHECK (! evaluate (juce::var(), true).ok, "licence: empty reply refused");

        // pirate notice: a genuine licence always proves itself, a made-up one never does
        CHECK (selfCheck(), "licence: self-check passes in an untouched build");
        const auto genuine = fromXml (toXml (r, m), m);
        CHECK (genuine.has_value() && proves (*genuine, m), "licence: a genuine licence file proves itself");
        CHECK (! proves (Record {}, m) && ! proves (r, m) && ! proves (*genuine, "other-machine"), "licence: empty, unsigned or foreign licences don't");

        // 1.0.1: a failed activation must never cost the buyer one of their 3 computers
        struct FakeGumroad
        {
            int uses = 0; bool dropCountReply = false, dropCountRequest = false, offlineAfterDrop = false; bool offline = false;
            juce::var post (bool increment, juce::String& err)
            {
                if (offline) { err = "offline"; return {}; }
                if (increment && dropCountRequest) { err = "offline"; dropCountRequest = false; offline = offlineAfterDrop; return {}; }
                if (increment) ++uses;
                if (increment && dropCountReply) { err = "offline"; dropCountReply = false; offline = offlineAfterDrop; return {}; }
                return juce::JSON::parse (R"({"success":true,"uses":)" + juce::String (uses) + R"(,"purchase":{"email":"a@b.c"}})");
            }
        };
        const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("partikl-licence-test");
        const auto activate = [&] (FakeGumroad& g, const juce::File& dir) { return runActivation (r.key, m, dir, [&g] (bool inc, juce::String& e) { return g.post (inc, e); }); };
        const auto saved = [&] (const juce::File& dir) { return fromXml (dir.getChildFile ("license.xml").loadFileAsString(), m).has_value(); };

        { tmp.deleteRecursively(); FakeGumroad g; const auto o = activate (g, tmp);
          CHECK (proves (o.record, m), "licence: a fresh activation proves itself right away");
          CHECK (o.ok && g.uses == 1 && saved (tmp) && tmp.getNumberOfChildFiles (juce::File::findFiles) == 1, "licence: normal activation counts once and leaves only the licence file"); }
        { tmp.deleteRecursively(); tmp.replaceWithText ("a file where the folder should be"); FakeGumroad g; const auto o = activate (g, tmp);
          CHECK (! o.ok && g.uses == 0, "licence: a folder that can't be written is refused BEFORE counting (uses %d)", g.uses); tmp.deleteFile(); }
        { tmp.deleteRecursively(); FakeGumroad g; g.dropCountReply = true; const auto o = activate (g, tmp);
          CHECK (o.ok && g.uses == 1 && saved (tmp), "licence: counted but the reply got lost -> still activates (uses %d)", g.uses); }
        { tmp.deleteRecursively(); FakeGumroad g; g.uses = 2; g.dropCountReply = true; g.offlineAfterDrop = true; const auto a = activate (g, tmp); g.offline = false; const auto o = activate (g, tmp);
          CHECK (! a.ok && o.ok && g.uses == 3 && saved (tmp), "licence: internet drops after counting the 3rd computer -> trying again works and isn't counted twice (uses %d)", g.uses); }
        { tmp.deleteRecursively(); FakeGumroad g; g.dropCountRequest = true; const auto a = activate (g, tmp); const auto o = activate (g, tmp);
          CHECK (! a.ok && o.ok && g.uses == 1, "licence: a count that never reached Gumroad is counted on the next try (uses %d)", g.uses); }
        { tmp.deleteRecursively(); FakeGumroad g; g.uses = 3; const auto o = activate (g, tmp);
          CHECK (! o.ok && g.uses == 3 && ! saved (tmp), "licence: a 4th computer is still refused"); }
        tmp.deleteRecursively();
    }
    std::printf ("\n%s (%d failure%s)\n", failures ? "TESTS FAILED" : "ALL TESTS PASSED", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
