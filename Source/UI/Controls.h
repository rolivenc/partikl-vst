// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Theme.h"
#include "../PluginProcessor.h"

inline void tagHint (juce::Component& c, const juce::String& text) { c.getProperties().set ("hint", text); }

//==============================================================================
// Analog-style knobs (each Slider carries its own colour in the "col" property)
class TunerLookAndFeel : public juce::LookAndFeel_V4
{
public:
    TunerLookAndFeel()
    {
        setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0b0c0e));
        setColour (juce::TextEditor::textColourId, Theme::text);
        setColour (juce::TextEditor::outlineColourId, juce::Colour (0x22ffffff));
        setColour (juce::TextEditor::focusedOutlineColourId, Theme::specMid);
        setColour (juce::CaretComponent::caretColourId, Theme::specHigh);
    }

    static juce::Colour knobColour (const juce::Slider& s)
    {
        return juce::Colour ((juce::uint32) (int) s.getProperties().getWithDefault ("col", (int) 0xff3fe3d0));
    }

    /** PARTIKL knob: dark face, one illuminated arc with a soft glow hugging the arc only, and the same pointer on
        every knob. Slider properties drive the look:
          "secondary" (bool)  - quieter arc/pointer for advanced controls
          "dim"       (bool)  - control is currently inactive (e.g. shimmer size while shimmer is 0)
          "sel"       (bool)  - last-touched knob: ring + brighter arc
          "auto"      (float) - 0..1, the DAW is driving this parameter: white-hot arc, dotted ring and marker   */
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float a0, float a1, juce::Slider& s) override
    {
        using namespace juce;
        const auto& pr = s.getProperties();
        const bool secondary = (bool) pr.getWithDefault ("secondary", false);
        const bool dim       = (bool) pr.getWithDefault ("dim", false);
        const bool sel       = (bool) pr.getWithDefault ("sel", false) || s.isMouseButtonDown();
        const float au       = (float) (double) pr.getWithDefault ("auto", 0.0);
        const bool hot       = s.isMouseOver();

        Colour col = knobColour (s);
        if (secondary) col = col.withMultipliedSaturation (0.55f).withMultipliedBrightness (0.80f);
        if (dim)       col = col.withMultipliedSaturation (0.25f).withMultipliedBrightness (0.55f);
        if (au > 0.0f) col = col.interpolatedWith (Colours::white, 0.55f * au);
        const float level = dim ? 0.55f : (secondary && ! sel && ! hot ? 0.80f : 1.0f);

        const auto c = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).getCentre();
        const float R = (float) jmin (w, h) * 0.5f - 7.0f;           // arc radius (leaves room for the glow)
        const float r = R - 6.0f;                                    // knob face
        const float thick = jlimit (2.2f, 3.4f, R * 0.075f);
        const float ang = a0 + pos * (a1 - a0);

        Path track; track.addCentredArc (c.x, c.y, R, R, 0.0f, a0, a1, true);
        g.setColour (Colour (0xff25272c));
        g.strokePath (track, PathStrokeType (thick, PathStrokeType::curved, PathStrokeType::rounded));

        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
        const float zeroAng = a0 + (float) s.valueToProportionOfLength (0.0) * (a1 - a0);
        const float from = bipolar ? zeroAng : a0;
        if (std::abs (ang - from) > 0.002f)
        {
            Path val; val.addCentredArc (c.x, c.y, R, R, 0.0f, from, ang, true);
            const float gl = (sel ? 1.6f : hot ? 1.2f : 1.0f) * level;
            // soft glow: four wide, faint layers that fall off smoothly, hugging the lit arc only
            const float glowW[] = { 11.0f, 8.0f, 5.0f, 2.6f }, glowA[] = { 0.035f, 0.05f, 0.075f, 0.11f };
            for (int i = 0; i < 4; ++i)
            {
                g.setColour (col.withAlpha (jmin (1.0f, glowA[i] * gl)));
                g.strokePath (val, PathStrokeType (thick + glowW[i], PathStrokeType::curved, PathStrokeType::rounded));
            }
            g.setColour (col.withAlpha (level));      g.strokePath (val, PathStrokeType (thick, PathStrokeType::curved, PathStrokeType::rounded));
        }

        // face: dark, flat-ish, thin rim
        g.setColour (Colours::black.withAlpha (0.35f));
        g.fillEllipse (c.x - r - 1.0f, c.y - r + 1.2f, 2 * r + 2.0f, 2 * r + 2.0f);
        g.setGradientFill (ColourGradient (Colour (0xff2c2e34), c.x, c.y - r, Colour (0xff0e0f11), c.x, c.y + r, false));
        g.fillEllipse (c.x - r, c.y - r, 2 * r, 2 * r);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (hot || sel ? 0.20f : 0.12f), c.x, c.y - r, Colours::black.withAlpha (0.6f), c.x, c.y + r, false));
        g.drawEllipse (c.x - r + 0.5f, c.y - r + 0.5f, 2 * r - 1.0f, 2 * r - 1.0f, 1.0f);

        if (sel)                                                       // selected: thin ring around the face
        {
            g.setColour (col.withAlpha (0.55f));
            g.drawEllipse (c.x - r - 2.2f, c.y - r - 2.2f, 2 * r + 4.4f, 2 * r + 4.4f, 1.0f);
        }
        if (au > 0.01f)                                                // automated by the DAW: dotted ring + marker
        {
            Path ring; ring.addEllipse (c.x - r - 2.4f, c.y - r - 2.4f, 2 * r + 4.8f, 2 * r + 4.8f);
            Path dashed; const float dl[] = { 1.4f, 2.6f };
            PathStrokeType (1.2f).createDashedStroke (dashed, ring, dl, 2);
            g.setColour (Colours::white.withAlpha (0.75f * au)); g.fillPath (dashed);
            const float mx = c.x + R * 0.86f, my = c.y - R * 0.86f;
            g.setColour (Colours::white.withAlpha (0.20f * au)); g.fillEllipse (mx - 4.5f, my - 4.5f, 9.0f, 9.0f);
            g.setColour (Colours::white.withAlpha (au));         g.fillEllipse (mx - 2.0f, my - 2.0f, 4.0f, 4.0f);
        }

        // pointer - identical on every knob
        const float p0 = r * 0.34f, p1 = r * 0.86f;
        const Point<float> pa { c.x + p0 * std::sin (ang), c.y - p0 * std::cos (ang) }, pb { c.x + p1 * std::sin (ang), c.y - p1 * std::cos (ang) };
        g.setColour (Theme::pointer.withAlpha ((sel ? 1.0f : 0.92f) * (dim ? 0.45f : secondary ? 0.72f : 1.0f)));
        g.drawLine (Line<float> (pa, pb), jlimit (1.8f, 2.4f, r * 0.07f + 0.9f));
        g.fillEllipse (pb.x - 1.2f, pb.y - 1.2f, 2.4f, 2.4f);
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool hover, bool) override
    {
        using namespace juce;
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = b.getToggleState();
        g.setGradientFill (ColourGradient (Colour (0xff0a0b0d), r.getX(), r.getY(), Colour (0xff1a1b1f), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, Theme::rCtl);
        g.setColour (Colours::white.withAlpha (hover ? 0.12f : 0.06f));
        g.drawRoundedRectangle (r, Theme::rCtl, 1.0f);
        const auto led = Rectangle<float> (r.getX() + 9.0f, r.getCentreY() - 3.5f, 7.0f, 7.0f);
        if (on) { g.setColour (Theme::cDensity.withAlpha (0.25f)); g.fillEllipse (led.expanded (5.0f)); g.setColour (Theme::cDensity); }
        else g.setColour (Theme::faint);
        g.fillEllipse (led);
        g.setColour (on ? Theme::text : Theme::dim);
        Theme::drawSpaced (g, b.getButtonText(), r.withTrimmedLeft (22.0f), Justification::centredLeft, 1.2f, Theme::font (9.5f, true));
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool hover, bool down) override
    {
        if (hover || down)
        {
            g.setColour (juce::Colours::white.withAlpha (down ? 0.10f : 0.05f));
            g.fillRoundedRectangle (b.getLocalBounds().toFloat().reduced (2.0f), Theme::rSmall + 1.0f);
        }
    }
    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool hover, bool) override
    {
        g.setColour (hover ? Theme::text : Theme::dim);
        g.setFont (Theme::font (17.0f));
        g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
    }
};

//==============================================================================
// Segmented selector bound to a choice parameter (window size, grain pitch)
class Segmented : public juce::Component
{
public:
    Segmented (juce::RangedAudioParameter& p, juce::StringArray labelsIn, juce::Colour accentIn, float fontSize = 10.5f)
        : labels (std::move (labelsIn)), accent (accentIn), fs (fontSize),
          att (p, [this] (float v) { index = juce::roundToInt (v); repaint(); })
    {
        att.sendInitialUpdate();
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setGradientFill (ColourGradient (Colour (0xff070708), r.getX(), r.getY(), Colour (0xff17181b), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, Theme::rCtl);
        g.setColour (Colours::white.withAlpha (0.06f));
        g.drawRoundedRectangle (r, Theme::rCtl, 1.0f);

        const float sw = r.getWidth() / (float) labels.size();
        for (int i = 0; i < labels.size(); ++i)
        {
            auto seg = Rectangle<float> (r.getX() + sw * (float) i, r.getY(), sw, r.getHeight()).reduced (2.5f);
            const bool on = i == index;
            if (on)
            {
                g.setColour (accent.withAlpha (0.16f));
                g.fillRoundedRectangle (seg.expanded (2.5f), Theme::rCtl);
                g.setGradientFill (ColourGradient (accent.brighter (0.15f), seg.getX(), seg.getY(), accent.darker (0.55f), seg.getX(), seg.getBottom(), false));
                g.fillRoundedRectangle (seg, Theme::rCtl);
                g.setColour (Colours::white.withAlpha (0.22f));
                g.drawRoundedRectangle (seg, Theme::rCtl, 0.8f);
            }
            g.setColour (on ? Colours::white : Theme::dim);
            g.setFont (Theme::font (fs, true));
            g.drawText (labels[i], seg, Justification::centred);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = juce::jlimit (0, labels.size() - 1, (int) (e.position.x / ((float) getWidth() / (float) labels.size())));
        att.setValueAsCompleteGesture ((float) i);
    }

private:
    juce::StringArray labels;
    juce::Colour accent;
    float fs;
    int index = 0;
    juce::ParameterAttachment att;
};

//==============================================================================
// Recessed pill that shows a value and opens a popup panel (key, chord, preset)
class SelectorButton : public juce::Component
{
public:
    explicit SelectorButton (juce::String captionIn, bool bigText = false) : caption (std::move (captionIn)), big (bigText) {}

    std::function<void()> onClick;
    void setValueText (const juce::String& t) { if (t != value) { value = t; repaint(); } }
    void setDot (juce::Colour c) { dot = c; hasDot = true; repaint(); }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setGradientFill (ColourGradient (Colour (0xff060607), 0, r.getY(), Colour (0xff1b1c20), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, Theme::rCtl);
        g.setColour (Colours::white.withAlpha (hover ? 0.16f : 0.07f));
        g.drawRoundedRectangle (r, Theme::rCtl, 1.0f);

        if (hasDot)
        {
            g.setColour (dot.withAlpha (0.28f)); g.fillEllipse (r.getX() + 8.0f, r.getCentreY() - 7.0f, 14.0f, 14.0f);
            g.setColour (dot);                   g.fillEllipse (r.getX() + 12.0f, r.getCentreY() - 3.0f, 6.0f, 6.0f);
        }
        const float tx = hasDot ? 26.0f : 12.0f;
        if (big)
        {
            g.setColour (Theme::text);
            g.setFont (Theme::font (15.0f, true));
            g.drawText (value, r.withTrimmedLeft (tx).withTrimmedRight (26.0f), Justification::centred);
        }
        else
        {
            g.setColour (Theme::dim);
            Theme::drawSpaced (g, caption, Rectangle<float> (r.getX() + tx, r.getY() + 4.0f, r.getWidth() - tx - 20.0f, 9.0f), Justification::left, 1.5f, Theme::font (7.5f, true));
            g.setColour (Theme::text);
            g.setFont (Theme::font (14.0f, true));
            g.drawText (value, Rectangle<float> (r.getX() + tx, r.getY() + 12.0f, r.getWidth() - tx - 22.0f, r.getHeight() - 14.0f), Justification::centredLeft);
        }
        Path p;
        const float cx = r.getRight() - 14.0f, cy = r.getCentreY();
        p.startNewSubPath (cx - 4.0f, cy - 2.0f); p.lineTo (cx, cy + 2.5f); p.lineTo (cx + 4.0f, cy - 2.0f);
        g.setColour (hover ? Theme::text : Theme::dim);
        g.strokePath (p, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit  (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseDown  (const juce::MouseEvent&) override { if (onClick) onClick(); }

private:
    juce::String caption, value;
    juce::Colour dot;
    bool hasDot = false, hover = false, big;
};

// Small clickable icon-style component (logo hit area, hamburger menu)
class ClickArea : public juce::Component
{
public:
    std::function<void()> onClick;
    std::function<void (juce::Graphics&, juce::Rectangle<float>, bool)> painter;
    void paint (juce::Graphics& g) override { if (painter) painter (g, getLocalBounds().toFloat(), hover); }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void mouseExit  (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseDown  (const juce::MouseEvent&) override { if (onClick) onClick(); }
private:
    bool hover = false;
};
