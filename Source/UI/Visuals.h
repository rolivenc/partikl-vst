// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Theme.h"
#include "../PluginProcessor.h"

/** Abstract, parameter-driven module visuals.
    Synced to the display refresh. They repaint while a parameter value is easing, while audio is playing
    (when given the live engine), or while a subclass animation is still settling - and cost nothing at rest. */
class ParamViz : public juce::Component
{
public:
    ParamViz (juce::AudioProcessorValueTreeState& s, std::vector<const char*> paramIds, const SpectralEngine* liveEngine = nullptr)
        : apvts (s), live (liveEngine), ids (std::move (paramIds))
    {
        setInterceptsMouseClicks (false, false);
        for (auto* id : ids) prms.push_back (apvts.getParameter (id));
        cur.assign (ids.size(), 0.0f);
        tgt.assign (ids.size(), 0.0f);
        pullTargets();
        cur = tgt;
        bands.fill (0.0f);
    }

protected:
    static constexpr int numBands = 64;

    float v (size_t i) const { return cur[i]; }        // eased 0..1 (normalised) value
    float activity() const   { return act; }           // 0 = silent / stopped, 1 = audio playing (eased)
    float now() const        { return (float) clock; } // seconds, for idle motion
    // live input level 0..1 at a log-frequency position (0 = 20 Hz, 1 = 20 kHz), smoothed with a fast attack / slow release
    float band (float x01) const
    {
        const float p = juce::jlimit (0.0f, 1.0f, x01) * (float) (numBands - 1);
        const int i = juce::jmin ((int) p, numBands - 2);
        return bands[(size_t) i] + (p - (float) i) * (bands[(size_t) i + 1] - bands[(size_t) i]);
    }
    // per-frame hook for subclasses; return true while something is still moving
    virtual bool animate (float /*dt*/) { return false; }

    juce::AudioProcessorValueTreeState& apvts;

private:
    void pullTargets() { for (size_t i = 0; i < prms.size(); ++i) tgt[i] = prms[i]->getValue(); }

    void updateLive (float dt)
    {
        float peak = -200.0f;
        const float atk = 1.0f - std::exp (-dt / 0.03f), rel = 1.0f - std::exp (-dt / 0.28f);
        for (int b = 0; b < numBands; ++b)
        {
            const int s0 = b * SpectralEngine::numSlots / numBands, s1 = (b + 1) * SpectralEngine::numSlots / numBands;
            float db = -200.0f;
            for (int s = s0; s < s1; s += 2) db = juce::jmax (db, live->getVizLevelDb (s));
            peak = juce::jmax (peak, db);
            const float t = juce::jlimit (0.0f, 1.0f, (db + 90.0f) / 55.0f);
            auto& bv = bands[(size_t) b];
            bv += (t > bv ? atk : rel) * (t - bv);
        }
        const float target = peak > -100.0f ? 1.0f : 0.0f;
        act += (1.0f - std::exp (-dt / 0.18f)) * (target - act);
        if (act < 0.001f && target == 0.0f) act = 0.0f;
    }

    void onVBlank (double nowSec)
    {
        const double dt = lastVBlank > 0.0 ? juce::jlimit (0.001, 0.1, nowSec - lastVBlank) : 1.0 / 60.0;
        lastVBlank = nowSec;
        clock += dt;
        const float k = 1.0f - std::pow (0.7f, (float) (dt * 30.0));   // same easing speed as the old 0.3 @ 30 Hz
        pullTargets();
        bool moving = first;
        for (size_t i = 0; i < ids.size(); ++i)
        {
            const float d = tgt[i] - cur[i];
            if (std::abs (d) > 0.0007f) { cur[i] += d * k; moving = true; } else cur[i] = tgt[i];
        }
        if (live != nullptr) { updateLive ((float) dt); if (act > 0.0f) moving = true; }
        if (animate ((float) dt)) moving = true;
        first = false;
        if (moving) repaint();
    }

    const SpectralEngine* live;
    std::vector<const char*> ids;
    std::vector<juce::RangedAudioParameter*> prms;
    std::vector<float> cur, tgt;
    std::array<float, numBands> bands;
    float act = 0.0f;
    double clock = 0.0;
    bool first = true;
    double lastVBlank = 0.0;
    juce::VBlankAttachment vblank { this, [this] (double t) { onVBlank (t); } };
};

namespace VizUI
{
    inline void frame (juce::Graphics& g, juce::Rectangle<float> r)
    {
        using namespace juce;
        g.setGradientFill (ColourGradient (Colour (0xff060607), 0, r.getY(), Colour (0xff17181b), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, Theme::rPanel);
        g.setColour (Colours::white.withAlpha (0.06f));
        g.drawRoundedRectangle (r.reduced (0.5f), Theme::rPanel, 1.0f);
    }
    inline float smooth (float e0, float e1, float x) { const float t = juce::jlimit (0.0f, 1.0f, (x - e0) / (e1 - e0)); return t * t * (3.0f - 2.0f * t); }
}

//==============================================================================
// TUNE: scattered partial bars snap onto an even grid of "chord columns" as Depth rises.
// Range decides which bars are close enough to snap; lowering Focus dims the weak (non-tonal) bars.
// While audio plays, bar heights follow the live energy at their frequency, loose (unsnapped) bars drift
// like untuned partials, and snapped bars lock to their column and pulse with the signal.
class TuneViz : public ParamViz
{
public:
    TuneViz (juce::AudioProcessorValueTreeState& s, const SpectralEngine* liveEngine = nullptr)
        : ParamViz (s, { ParamID::depth, ParamID::range, ParamID::focus }, liveEngine)
    {
        juce::Random r (11);
        for (auto& b : bars)
        {
            b.base = r.nextFloat();
            const float peaky = r.nextFloat();
            b.h = peaky > 0.78f ? 0.78f + 0.22f * r.nextFloat() : 0.18f + 0.45f * r.nextFloat();
            b.thr = r.nextFloat() * 0.85f;
            b.grid = (std::floor (b.base * (float) cols) + 0.5f) / (float) cols;
            b.x = b.base; b.a = 1.0f; b.lh = b.h;
            b.ph = r.nextFloat() * 6.2832f; b.sp = 0.6f + r.nextFloat() * 1.4f;
        }
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        const auto r = getLocalBounds().toFloat();
        VizUI::frame (g, r);
        Graphics::ScopedSaveState ss (g);
        Path clip; clip.addRoundedRectangle (r.reduced (1.0f), Theme::rPanel - 1.0f); g.reduceClipRegion (clip);

        const float depth = v (0), range = v (1), focus = 1.0f - v (2);   // knob 100% = every bin = no dimming
        const float act = activity(), t = now();
        const auto plot = r.reduced (14.0f, 4.0f);
        const float maxDist = 0.5f / (float) cols;
        for (auto& b : bars)
        {
            const float dist = std::abs (b.base - b.grid) / maxDist;
            const float inRange = range > 0.985f ? 1.0f : 1.0f - VizUI::smooth (range * 0.6f, range, dist);
            const float snap = VizUI::smooth (b.thr, b.thr + 0.15f, depth) * inRange;
            const float drift = act * (1.0f - snap) * 0.45f * maxDist * std::sin (t * b.sp + b.ph);     // loose partials wander
            const float tx = b.base + snap * (b.grid - b.base) + drift;
            const float peak = b.h > 0.7f ? 1.0f : 0.22f;
            const float ta = 1.0f + focus * (peak - 1.0f);
            b.x += (tx - b.x) * 0.5f;  b.a += (ta - b.a) * 0.5f;

            const float lvl = band (b.x);                                                               // live energy here
            const float th = b.h * (1.0f - act + act * (0.18f + 0.95f * lvl));
            b.lh += (th - b.lh) * 0.45f;
            const float glow = 1.0f + act * snap * lvl * 0.9f;                                          // snapped bars pulse

            const float x = plot.getX() + plot.getWidth() * b.x;
            const float h = jmax (2.0f, plot.getHeight() * jmin (1.0f, b.lh));
            const auto col = Theme::cDepth.interpolatedWith (Theme::cRange, b.x);
            g.setColour (col.withAlpha (jmin (1.0f, 0.10f * b.a * glow)));
            g.fillRoundedRectangle (x - 4.0f, plot.getCentreY() - h * 0.5f - 2.0f, 8.0f, h + 4.0f, 4.0f);
            g.setColour (col.withAlpha (jmin (1.0f, (0.25f + 0.70f * b.a) * (0.8f + 0.2f * glow))));
            g.fillRoundedRectangle (x - 1.3f, plot.getCentreY() - h * 0.5f, 2.6f, h, 1.3f);
        }
    }

private:
    struct Bar { float base, h, thr, grid, x, a, lh, ph, sp; };
    static constexpr int cols = 11;
    std::array<Bar, 46> bars;
};

//==============================================================================
// FOLLOW (the Envelope / Spread / Tone / Ring module): a row of lamps across the spectrum, lit by the input.
//   Envelope - lamps go from the raw, spiky partial levels (0%) to the smooth spectral contour (100%)
//   Spread   - faint ghost lamps either side of each lamp
//   Tone     - tilts the row darker / brighter
//   Ring     - a peak-hold cap above every lamp that falls slower the more Ring you dial in (afterglow)
// With no audio it shows a demo contour, so the knobs still read.
class FollowViz : public ParamViz
{
public:
    FollowViz (juce::AudioProcessorValueTreeState& s, const SpectralEngine* liveEngine = nullptr)
        : ParamViz (s, { ParamID::envelope, ParamID::spread, ParamID::tone, ParamID::ring }, liveEngine)
    {
        caps.fill (0.0f);
        lamps.fill (0.0f);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        const auto r = getLocalBounds().toFloat();
        VizUI::frame (g, r);
        Graphics::ScopedSaveState ss (g);
        Path clip; clip.addRoundedRectangle (r.reduced (1.0f), Theme::rPanel - 1.0f); g.reduceClipRegion (clip);

        const auto plot = r.reduced (12.0f, 4.0f);
        const float spread = v (1);
        const float gap = plot.getWidth() / (float) n;
        const float baseY = plot.getBottom();

        // faint floor line
        g.setColour (Colours::white.withAlpha (0.05f));
        g.fillRect (Rectangle<float> (plot.getX(), baseY - 0.5f, plot.getWidth(), 1.0f));

        for (int i = 0; i < n; ++i)
        {
            const float x01 = ((float) i + 0.5f) / (float) n;
            const float cx = plot.getX() + gap * ((float) i + 0.5f);
            const float lv = lamps[(size_t) i];
            const float h = jmax (1.5f, plot.getHeight() * lv);
            const auto col = Theme::cEnv.interpolatedWith (Theme::specHigh, x01);

            if (spread > 0.02f)                                                             // ghost lamps
            {
                const float off = gap * (0.18f + 0.22f * spread);
                g.setColour (col.withAlpha (0.10f + 0.25f * spread));
                for (float sx : { -off, off })
                    g.fillRoundedRectangle (cx + sx - 0.8f, baseY - h * 0.82f, 1.6f, h * 0.82f, 0.8f);
            }
            g.setColour (col.withAlpha (0.12f));                                            // lamp glow
            g.fillRoundedRectangle (cx - 3.0f, baseY - h - 1.5f, 6.0f, h + 1.5f, 3.0f);
            g.setGradientFill (ColourGradient (col.withAlpha (0.95f), cx, baseY - h, col.withAlpha (0.35f), cx, baseY, false));
            g.fillRoundedRectangle (cx - 1.2f, baseY - h, 2.4f, h, 1.2f);

            const float cap = caps[(size_t) i];                                              // afterglow cap
            if (cap > lv + 0.02f)
            {
                const float cy = baseY - plot.getHeight() * cap;
                g.setColour (col.brighter (0.3f).withAlpha (0.35f + 0.6f * jmin (1.0f, (cap - lv) * 3.0f)));
                g.fillRoundedRectangle (cx - 2.2f, cy - 1.0f, 4.4f, 2.0f, 1.0f);
            }
        }
    }

private:
    static constexpr int n = 26;

    bool animate (float dt) override
    {
        const float env = v (0), tilt = (v (2) - 0.5f) * 2.0f, ring = v (3), act = activity(), t = now();
        const float fall = 2.6f - 2.4f * std::sqrt (ring);                     // cap fall speed (height / s)
        bool settling = false;
        for (int i = 0; i < n; ++i)
        {
            const float x01 = ((float) i + 0.5f) / (float) n;

            // live: raw partial level vs a smoothed contour of the neighbouring bands
            const float raw = band (x01);
            float sm = 0.0f, wsum = 0.0f;
            for (int k = -3; k <= 3; ++k) { const float w = 1.0f - std::abs ((float) k) / 4.0f; sm += w * band (x01 + (float) k * 0.035f); wsum += w; }
            sm /= wsum;
            const float liveV = (raw * 1.15f) + env * (sm * 1.05f - raw * 1.15f);

            // demo (no audio): spiky partials under a gentle contour that breathes slowly
            const float contour = 0.50f + 0.24f * std::sin (6.2832f * (x01 * 1.2f + 0.08f) + 0.4f * std::sin (t * 0.35f))
                                + 0.10f * std::sin (6.2832f * (x01 * 2.7f + 0.4f));
            const float spike = (i % 3 == 0) ? 1.0f : (i % 3 == 1 ? 0.45f : 0.25f);
            const float demoV = contour * (spike + env * (0.85f - spike));

            float target = demoV + act * (liveV - demoV);
            target *= 1.0f + 0.5f * tilt * (x01 - 0.5f);
            target = juce::jlimit (0.03f, 1.0f, target);

            auto& l = lamps[(size_t) i];
            l += (1.0f - std::exp (-dt / 0.05f)) * (target - l);
            auto& c = caps[(size_t) i];
            c = juce::jmax (l, c - fall * dt);
            if (std::abs (target - l) > 0.002f || c > l + 0.002f) settling = true;
        }
        return settling;
    }

    std::array<float, n> lamps, caps;
};

//==============================================================================
// DELAY: echo taps. Spacing = time, decay = feedback, height = level, vertical offset = width, colour = filter
class DelayViz : public ParamViz
{
public:
    explicit DelayViz (juce::AudioProcessorValueTreeState& s)
        : ParamViz (s, { ParamID::dTime, ParamID::dFeedback, ParamID::dMix, ParamID::dWidth, ParamID::dTone, ParamID::dSync, ParamID::dDiv }) {}

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        const auto r = getLocalBounds().toFloat();
        VizUI::frame (g, r);
        Graphics::ScopedSaveState ss (g);
        Path clip; clip.addRoundedRectangle (r.reduced (1.0f), Theme::rPanel - 1.0f); g.reduceClipRegion (clip);

        const float timeN = v (0), fb = v (1) * 0.95f, level = v (2), width = v (3), tone = v (4) * 2.0f - 1.0f, sync = v (5), div = v (6);
        const float freeGap = 10.0f + 36.0f * std::sqrt (timeN);
        const float syncGap = 10.0f + 36.0f * std::sqrt (jlimit (0.0f, 1.0f, delayDivBeats[jlimit (0, numDelayDivs - 1, (int) std::round (div * (numDelayDivs - 1)))] * 500.0f / 1500.0f));
        const float gap = freeGap + sync * (syncGap - freeGap);
        const auto plot = r.reduced (14.0f, 10.0f);
        const auto col = Theme::cDensity.interpolatedWith (Theme::cSize, (tone + 1.0f) * 0.5f);

        for (int i = 0; i < 9; ++i)
        {
            const float x = plot.getX() + 6.0f + gap * (float) i;
            if (x > plot.getRight()) break;
            const float amp = i == 0 ? 1.0f : std::pow (fb, (float) i) * (0.25f + 0.75f * level);
            const float h = plot.getHeight() * 0.9f * amp;
            const float off = (i % 2 ? 1.0f : -1.0f) * width * plot.getHeight() * 0.12f * (i == 0 ? 0.0f : 1.0f);
            const auto c = i == 0 ? Theme::cShimmer : col;
            g.setColour (c.withAlpha (0.10f * jmax (0.25f, amp)));
            g.fillRoundedRectangle (x - 4.5f, plot.getCentreY() - h * 0.5f + off - 2.0f, 9.0f, h + 4.0f, 4.5f);
            g.setColour (c.withAlpha (0.2f + 0.75f * amp));
            g.fillRoundedRectangle (x - 1.4f, plot.getCentreY() - h * 0.5f + off, 2.8f, juce::jmax (3.0f, h), 1.4f);
        }
    }
};
