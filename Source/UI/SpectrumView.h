// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Theme.h"
#include "../PluginProcessor.h"

/** Partial scope - dots only, built to be cheap:
      * bezel + vignette are cached images (re-baked only when the pixel scale changes)
      * every dot is ONE pre-baked sprite (colour bin x size class) - no gradients/ellipses per frame
      * the view is opaque, so the editor behind it is never repainted
      * quality adapts automatically if painting ever gets slow
    Dot size follows the live energy at that frequency (a patch with no low end shrinks the low dots).
    The soft shaded areas are the Low/High cut; drag the grips (or the edge) to move them.            */
class SpectrumView : public juce::Component
{
public:
    explicit SpectrumView (PartiklAudioProcessor& p)
        : proc (p),
          lowAtt  (*p.apvts.getParameter (ParamID::lowCut),  [this] (float v) { lowHz = v;  }),
          highAtt (*p.apvts.getParameter (ParamID::highCut), [this] (float v) { highHz = v; })
    {
        setOpaque (true);
        lowAtt.sendInitialUpdate();
        highAtt.sendInitialUpdate();
        juce::Random r (42);
        for (auto& d : dots)
        {
            d.px = r.nextFloat() * 6.28f;  d.py = r.nextFloat() * 6.28f;  d.px2 = r.nextFloat() * 6.28f;
            d.sx = 0.25f + r.nextFloat() * 0.7f;  d.sy = 0.12f + r.nextFloat() * 0.45f;  d.sx2 = 0.5f + r.nextFloat() * 1.1f;
            d.slot = r.nextInt (SpectralEngine::numSlots);
            d.slotMidi = ht::hzToMidi (SpectralEngine::slotFrequency (d.slot));
            d.thr = r.nextFloat() * 0.88f;  d.rj = r.nextFloat() * 2.0f - 1.0f;
        }
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        const double t0 = Time::getMillisecondCounterHiRes();
        const auto area = getLocalBounds().toFloat();
        const float scale = jmax (1.0f, std::round (g.getInternalContext().getPhysicalPixelScaleFactor() * 2.0f) * 0.5f);
        ensureCache (scale);

        g.drawImage (bgCache, area);

        const auto inner = area.reduced (3.0f);
        const auto plot = inner.reduced (14.0f, 16.0f);
        ht::NearestChord nearestOf;
        nearestOf.build (currentSettings());
        const auto ps = currentParams();
        constexpr float inv2Log1000 = 1.0f / 9.965784284662087f;      // 1 / log2 (1000)
        const float t = (float) t0 * 0.001f;
        const auto& eng = proc.getVisualEngine();
        const auto& sp = Theme::dotSprites();

        const int count = quality == 2 ? (int) dots.size() : quality == 1 ? 190 : 110;
        for (int i = 0; i < count; ++i)
        {
            auto& d = dots[(size_t) i];
            const float wander = 1.35f * std::sin (t * d.sx + d.px) + 0.65f * std::sin (t * d.sx2 + d.px2);
            const float measured = signalPresent ? eng.getVizOffsetSemitones (d.slot) : 0.0f;
            const float rawMidi = d.slotMidi + wander * 0.85f + measured;

            // same maths as the DSP: a dot is "tuned" with probability = Depth, only inside the band and Range window
            const float inBand = bandMask (ht::midiToHz (rawMidi), ps);
            const float target = (float) nearestOf.nearest (rawMidi);
            const float distC = std::abs (rawMidi - target) * 100.0f;
            const float inRange = ps.rangeCents >= 599.0f ? 1.0f : 1.0f - smooth (ps.rangeCents * 0.6f, ps.rangeCents, distC);
            const float snap = smooth (d.thr, d.thr + 0.12f, ps.depth) * inBand * inRange;
            const float jitter = (ps.spread * 0.01f) * (0.8f * d.rj + 0.2f * std::sin (t * d.sx2));
            const float hz = ht::midiToHz (rawMidi + snap * (target + jitter - rawMidi));
            if (hz < 20.0f || hz > 20000.0f) continue;

            // energy -> size: quiet frequencies shrink to tiny dots
            const float targetLevel = signalPresent ? jlimit (0.0f, 1.0f, (eng.getVizLevelDb (d.slot) + 90.0f) / 55.0f) : 0.55f;
            d.level += levelCoef * (targetLevel - d.level);

            const float fx = std::log2 (hz * (1.0f / 20.0f)) * inv2Log1000;
            const float x = plot.getX() + plot.getWidth() * fx;
            const float yN = 0.5f + 0.46f * std::sin (t * d.sy + d.py) * std::cos (t * d.sy * 0.37f + d.px);
            const float y = plot.getY() + plot.getHeight() * yN;

            const int sizeClass = d.level < 0.30f ? 0 : d.level < 0.62f ? 1 : 2;
            const int colour = inBand < 0.5f ? Theme::DotSprites::numColours - 1 : jlimit (0, Theme::DotSprites::numColours - 2, (int) (fx * (Theme::DotSprites::numColours - 2) + 0.5f));
            const auto& img = sp.img[colour][sizeClass];
            g.setOpacity ((inBand < 0.5f ? 0.55f : 0.50f + 0.50f * jmin (1.0f, d.level * 1.4f)));
            g.drawImageAt (img, (int) (x - (float) img.getWidth() * 0.5f), (int) (y - (float) img.getHeight() * 0.5f));
        }
        g.setOpacity (1.0f);

        g.drawImage (overlayCache, area);
        drawBand (g, plot, inner);

        // adaptive quality: if painting gets slow, draw fewer dots; recover when it is fast again
        const float ms = (float) (Time::getMillisecondCounterHiRes() - t0);
        avgMs += 0.1f * (ms - avgMs);
        if (avgMs > 9.0f && quality > 0)      { --quality; avgMs = 5.0f; }
        else if (avgMs < 3.0f && quality < 2) { if (++calmFrames > 120) { ++quality; calmFrames = 0; } }
        else calmFrames = 0;

       #ifdef PARTIKL_SHOW_FPS
        g.setColour (Colours::white.withAlpha (0.8f));
        g.setFont (11.0f);
        g.drawText (String (fps, 1) + " fps  " + String (avgMs, 1) + " ms  q" + String (quality),
                    getLocalBounds().reduced (10, 6), Justification::topRight);
       #endif
    }

    // ---- low / high cut grips inside the window ----
    void mouseMove (const juce::MouseEvent& e) override
    {
        const int h = hitGrip (e.position.x);
        if (h != hover) { hover = h; setMouseCursor (h ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor); }
    }
    void mouseExit (const juce::MouseEvent&) override { hover = 0; }
    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = hitGrip (e.position.x);
        if (dragging == 0) dragging = std::abs (e.position.x - freqToX (lowHz)) <= std::abs (e.position.x - freqToX (highHz)) ? 1 : 2;
        (dragging == 1 ? lowAtt : highAtt).beginGesture();
        mouseDrag (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging == 0) return;
        const float f = xToFreq (e.position.x), sep = 1.26f;
        if (dragging == 1) lowAtt.setValueAsPartOfGesture  (juce::jlimit (20.0f, juce::jmax (20.0f, highHz / sep), f));
        else               highAtt.setValueAsPartOfGesture (juce::jlimit (juce::jmin (20000.0f, lowHz * sep), 20000.0f, f));
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging == 1) lowAtt.endGesture(); else if (dragging == 2) highAtt.endGesture();
        dragging = 0;
    }

private:
    struct Dot { float px, py, px2, sx, sy, sx2, thr = 0.0f, rj = 0.0f, level = 0.5f, slotMidi = 0.0f; int slot = 0; };
    struct ViewParams { float depth, rangeCents, spread, lowHz, highHz; };

    juce::Rectangle<float> plotArea() const { return getLocalBounds().toFloat().reduced (3.0f).reduced (14.0f, 16.0f); }
    float freqToX (float f) const { const auto p = plotArea(); return p.getX() + p.getWidth() * std::log (juce::jlimit (20.0f, 20000.0f, f) / 20.0f) / std::log (1000.0f); }
    float xToFreq (float x) const { const auto p = plotArea(); return 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, (x - p.getX()) / p.getWidth())); }
    int hitGrip (float x) const
    {
        const float dl = std::abs (x - freqToX (lowHz)), dh = std::abs (x - freqToX (highHz));
        if (dl < 12.0f && dl <= dh) return 1;
        if (dh < 12.0f) return 2;
        return 0;
    }

    static float smooth (float e0, float e1, float x) { const float t = juce::jlimit (0.0f, 1.0f, (x - e0) / (e1 - e0)); return t * t * (3.0f - 2.0f * t); }
    static float bandMask (float hz, const ViewParams& ps)
    {
        const float e = 1.0f / 6.0f;
        return smooth (-e, e, std::log2 (hz / ps.lowHz)) * (1.0f - smooth (-e, e, std::log2 (hz / ps.highHz)));
    }

    ht::TuningSettings currentSettings() const
    {
        ht::TuningSettings ts;
        ts.root = (int) pKey->load();
        ts.chord = (int) pChord->load();
        ts.custom = pCustom->load() > 0.5f;
        ts.customMask = (uint16_t) juce::jlimit (1, 4095, (int) pCustomNotes->load());
        ts.rebuild();
        return ts;
    }
    ViewParams currentParams() const
    {
        return { pDepth->load() * 0.01f, pRange->load(), pSpread->load(), lowHz, highHz };
    }

    // soft shaded areas outside the band (no hard lines) + grips; labels only while hovering / dragging
    void drawBand (juce::Graphics& g, juce::Rectangle<float> plot, juce::Rectangle<float> inner)
    {
        using namespace juce;
        const float xl = freqToX (lowHz), xh = freqToX (highHz);
        const auto dark = Colours::black.withAlpha (0.46f);
        const float soft = 10.0f;
        if (xl > inner.getX() + soft)
        {
            g.setColour (dark); g.fillRect (Rectangle<float> (inner.getX(), inner.getY(), xl - soft - inner.getX(), inner.getHeight()));
            g.setGradientFill (ColourGradient (dark, xl - soft, 0, Colours::transparentBlack, xl, 0, false));
            g.fillRect (Rectangle<float> (xl - soft, inner.getY(), soft, inner.getHeight()));
        }
        if (xh < inner.getRight() - soft)
        {
            g.setColour (dark); g.fillRect (Rectangle<float> (xh + soft, inner.getY(), inner.getRight() - xh - soft, inner.getHeight()));
            g.setGradientFill (ColourGradient (Colours::transparentBlack, xh, 0, dark, xh + soft, 0, false));
            g.fillRect (Rectangle<float> (xh, inner.getY(), soft, inner.getHeight()));
        }

        for (int k = 1; k <= 2; ++k)
        {
            const float x = k == 1 ? xl : xh;
            const bool active = hover == k || dragging == k;
            const auto grip = Rectangle<float> (x - 11.0f, inner.getBottom() - 15.0f, 22.0f, 7.0f);
            g.setColour (Theme::spectral ((x - plot.getX()) / plot.getWidth()).withAlpha (active ? 0.30f : 0.16f));
            g.fillRoundedRectangle (grip.expanded (3.0f), Theme::rSmall + 1.0f);
            g.setGradientFill (ColourGradient (Colour (0xffcfd2d8), grip.getX(), grip.getY(), Colour (0xff6c7078), grip.getX(), grip.getBottom(), false));
            g.fillRoundedRectangle (grip, 3.5f);
            if (active)
            {
                const String t = String (k == 1 ? "LOW  " : "HIGH  ") + Theme::fmtHz (k == 1 ? lowHz : highHz).toUpperCase();
                auto lab = Rectangle<float> (jlimit (inner.getX() + 4.0f, inner.getRight() - 104.0f, x - 50.0f), inner.getBottom() - 38.0f, 100.0f, 17.0f);
                g.setColour (Colour (0xff0b0c0e).withAlpha (0.88f)); g.fillRoundedRectangle (lab, Theme::rSmall + 1.0f);
                g.setColour (Theme::text);
                Theme::drawSpaced (g, t, lab, Justification::centred, 1.0f, Theme::font (9.0f, true));
            }
        }
    }

    void ensureCache (float scale)
    {
        const int w = getWidth(), h = getHeight();
        if (scale == cachedScale && w == cachedW && h == cachedH && bgCache.isValid()) return;
        cachedScale = scale; cachedW = w; cachedH = h;
        const int pw = juce::roundToInt ((float) w * scale), ph = juce::roundToInt ((float) h * scale);
        using namespace juce;

        bgCache = Image (Image::ARGB, pw, ph, true);
        {
            Graphics g (bgCache);
            g.addTransform (AffineTransform::scale (scale));
            const auto area = Rectangle<float> (0, 0, (float) w, (float) h);
            g.fillAll (Colour (0xff17181c));                               // opaque corners (matches the panel)
            g.setGradientFill (ColourGradient (Colour (0xff040405), 0, 0, Colour (0xff1c1d21), 0, area.getBottom(), false));
            g.fillRoundedRectangle (area, Theme::rPanel);
            const auto inner = area.reduced (3.0f);
            g.setGradientFill (ColourGradient (Colour (0xff0f1013), 0, inner.getY(), Colour (0xff09090b), 0, inner.getBottom(), false));
            g.fillRoundedRectangle (inner, Theme::rPanel - 2.0f);
        }
        overlayCache = Image (Image::ARGB, pw, ph, true);
        {
            Graphics g (overlayCache);
            g.addTransform (AffineTransform::scale (scale));
            const auto inner = Rectangle<float> (0, 0, (float) w, (float) h).reduced (3.0f);
            Path clip; clip.addRoundedRectangle (inner, Theme::rPanel - 2.0f);
            g.reduceClipRegion (clip);
            g.setGradientFill (ColourGradient (Colours::transparentBlack, inner.getCentreX(), inner.getCentreY(), Colours::black.withAlpha (0.55f), inner.getX(), inner.getY(), true));
            g.fillRect (inner);
            g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.05f), 0, inner.getY(), Colours::transparentWhite, 0, inner.getY() + inner.getHeight() * 0.45f, false));
            g.fillRect (inner);
            g.setColour (Colours::white.withAlpha (0.05f));
            g.drawRoundedRectangle (inner, Theme::rPanel - 2.0f, 1.0f);
        }
    }

    // Called once per display refresh (60/120 Hz) instead of a jittery 24 Hz message-thread timer.
    void onVBlank (double nowSec)
    {
        const double dt = lastVBlank > 0.0 ? juce::jlimit (0.001, 0.1, nowSec - lastVBlank) : 1.0 / 60.0;
        lastVBlank = nowSec;
        levelCoef = 1.0f - std::pow (0.78f, (float) (dt * 24.0));   // same feel as the old 0.22 @ 24 Hz, at any frame rate
       #ifdef PARTIKL_SHOW_FPS
        fps += 0.05f * ((float) (1.0 / dt) - fps);
       #endif

        const auto& eng = proc.getVisualEngine();
        float peak = -200.0f;
        for (int s = 0; s < SpectralEngine::numSlots; s += 8) peak = juce::jmax (peak, eng.getVizLevelDb (s));
        signalPresent = peak > -100.0f;
        repaint();
    }

    PartiklAudioProcessor& proc;
    // looked up once (a by-name lookup per paint, 60-120 times a second, adds up)
    std::atomic<float>* const pKey        = proc.apvts.getRawParameterValue (ParamID::key);
    std::atomic<float>* const pChord      = proc.apvts.getRawParameterValue (ParamID::chord);
    std::atomic<float>* const pCustom     = proc.apvts.getRawParameterValue (ParamID::custom);
    std::atomic<float>* const pCustomNotes= proc.apvts.getRawParameterValue (ParamID::customNotes);
    std::atomic<float>* const pDepth      = proc.apvts.getRawParameterValue (ParamID::depth);
    std::atomic<float>* const pRange      = proc.apvts.getRawParameterValue (ParamID::range);
    std::atomic<float>* const pSpread     = proc.apvts.getRawParameterValue (ParamID::spread);
    juce::ParameterAttachment lowAtt, highAtt;
    float lowHz = 80.0f, highHz = 12000.0f;
    int dragging = 0, hover = 0, quality = 2, calmFrames = 0;
    float avgMs = 2.0f;
    bool signalPresent = false;
    juce::Image bgCache, overlayCache;
    float cachedScale = 0.0f; int cachedW = 0, cachedH = 0;
    std::array<Dot, 260> dots;
    double lastVBlank = 0.0;
    float levelCoef = 0.22f;
   #ifdef PARTIKL_SHOW_FPS
    float fps = 0.0f;
   #endif
    juce::VBlankAttachment vblank { this, [this] (double t) { onVBlank (t); } };   // declared last: constructed after everything it uses
};
