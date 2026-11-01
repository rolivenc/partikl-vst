// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <cstring>
#include "Popups.h"

//==============================================================================
// KEY / CHORD, docked over the TEXTURE / OUTPUT strip instead of a popup.
//   left  : ROOT NOTE - a name with < > arrows and a 12-key piano (pick it before or after the scale / chord)
//   right : a list of scale FAMILIES (Major, Minor, Pentatonic, Modes, Other). The selected row shows a
//           context-aware < extension > stepper: Major offers major chords, Minor offers minor chords, and so on.
// Everything maps onto the same ht::chordTable indices as always, so saved sessions are unaffected.
class KeyChordDock : public juce::Component, private juce::Timer
{
public:
    explicit KeyChordDock (juce::AudioProcessorValueTreeState& s)
        : key (*s.getParameter (ParamID::key)), chord (*s.getParameter (ParamID::chord)), custom (*s.getParameter (ParamID::custom)), notes (*s.getParameter (ParamID::customNotes))
    {
        struct E { const char* label; const char* table; };
        struct F { const char* name; std::vector<E> ext; };
        const std::vector<F> defs =
        {
            { "MAJOR",      { { "scale", "Major Scale" }, { "maj", "Major" }, { "6", "Major 6" }, { "maj7", "Maj7" }, { "7", "Dom7" },
                              { "add9", "Add9" }, { "maj9", "Maj9" }, { "9", "Dom9" } } },
            { "MINOR",      { { "scale", "Natural Minor" }, { "min", "Minor" }, { "6", "Minor 6" }, { "min7", "Min7" }, { "minMaj7", "MinMaj7" },
                              { "add9", "Min add9" }, { "min9", "Min9" }, { "min11", "Min11" } } },
            { "PENTATONIC", { { "major", "Major Pent" }, { "minor", "Minor Pent" } } },
            { "MODES",      { { "dorian", "Dorian" }, { "phrygian", "Phrygian" }, { "lydian", "Lydian" }, { "mixolydian", "Mixolydian" },
                              { "harm min", "Harmonic Minor" } } },
            { "OTHER",      { { "chromatic", "Chromatic" }, { "whole tone", "Whole Tone" }, { "sus2", "Sus2" }, { "sus4", "Sus4" },
                              { "power", "Power (1-5)" }, { "dim", "Diminished" }, { "min7b5", "Min7b5" }, { "aug", "Augmented" } } },
        };
        for (auto& d : defs)
        {
            Family f; f.name = d.name;
            for (auto& e : d.ext) f.ext.push_back ({ e.label, find (e.table) });
            fams.push_back (std::move (f));
        }
        setVisible (false);
        sync();
    }

    bool isOpen() const { return open; }

    void setOpen (bool o)
    {
        if (o == open) return;
        open = o;
        if (open) { sync(); setVisible (true); toFront (false); }
        startTimerHz (60);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        PanelUI::background (g, getLocalBounds().toFloat());
        const Colour accent = Theme::specLow;

        // back / close arrow
        {
            const auto cr = closeRect().toFloat();
            g.setColour (hover == hitClose ? Theme::text : Theme::dim);
            chevron (g, cr.getCentreX() + 2.0f, cr.getCentreY(), -1.0f, 5.0f, 1.6f);
            g.drawLine (cr.getCentreX() - 5.0f, cr.getCentreY(), cr.getCentreX() + 6.0f, cr.getCentreY(), 1.6f);
        }

        // ---- root note / custom chord
        g.setColour (customNow ? Theme::specHigh : Theme::dim);
        Theme::drawSpaced (g, customNow ? "CUSTOM CHORD" : "ROOT NOTE", Rectangle<float> (0.0f, 9.0f, (float) dividerX, 12.0f), Justification::centred, 2.0f, Theme::font (9.0f, true));
        if (! customNow)
        {
            for (int side = 0; side < 2; ++side)
            {
                g.setColour (hover == hitRootStep + side ? Theme::text : Theme::dim);
                chevron (g, (float) (side == 0 ? rootArrowL() : rootArrowR()), 36.0f, side == 0 ? -1.0f : 1.0f, 5.5f, 1.8f);
            }
            g.setColour (Theme::text);
            g.setFont (Theme::font (20.0f, true));
            g.drawText (ht::noteNames[rootNow], Rectangle<int> (dividerX / 2 - 40, 24, 80, 24), Justification::centred);
        }
        else
        {
            g.setColour (Theme::dim);
            g.setFont (Theme::font (10.0f));
            g.drawText ("click notes to build it", Rectangle<int> (dividerX / 2 - 90, 26, 180, 20), Justification::centred);
        }

        // custom toggle
        {
            const auto tr = customRect().toFloat();
            g.setColour (Colours::white.withAlpha (hover == hitCustom ? 0.09f : 0.04f));
            g.fillRoundedRectangle (tr, Theme::rCtl);
            const auto sw = Rectangle<float> (tr.getX() + 8.0f, tr.getCentreY() - 6.0f, 22.0f, 12.0f);
            g.setColour (customNow ? Theme::specHigh.withAlpha (0.85f) : Colour (0xff2a2c31));
            g.fillRoundedRectangle (sw, 6.0f);
            g.setColour (customNow ? Colours::white : Theme::dim);
            g.fillEllipse (customNow ? sw.getRight() - 10.0f : sw.getX() + 2.0f, sw.getY() + 2.0f, 8.0f, 8.0f);
            g.setColour (customNow ? Theme::text : Theme::dim);
            Theme::drawSpaced (g, "CUSTOM", tr.withTrimmedLeft (36.0f), Justification::centredLeft, 1.4f, Theme::font (8.5f, true));
        }

        // circle keyboard: notes of the current chord / scale are lit, the root gets a ring
        ht::TuningSettings ts;
        ts.root = rootNow; ts.chord = juce::jlimit (0, ht::numChords - 1, getI (chord)); ts.custom = customNow;
        ts.customMask = (uint16_t) juce::jlimit (1, 4095, getI (notes)); ts.rebuild();
        const float rad = (float) dia * 0.5f;
        for (int pc = 0; pc < 12; ++pc)
        {
            const auto c = circleCentre (pc);
            const bool lit = ts.isChordPitchClass (pc);
            const bool isRoot = ! customNow && ts.chord != ht::chordChromatic && pc == rootNow;
            const bool hov = hover == hitNote0 + pc;
            const Colour litCol = (customNow ? Theme::specHigh : accent).darker (0.1f);
            g.setGradientFill (lit ? ColourGradient (litCol.brighter (0.1f), c.x, c.y - rad, litCol.darker (0.6f), c.x, c.y + rad, false)
                                   : ColourGradient (Colour (0xff2c2e33), c.x, c.y - rad, Colour (0xff131417), c.x, c.y + rad, false));
            g.fillEllipse (c.x - rad, c.y - rad, rad * 2, rad * 2);
            g.setColour (Colours::white.withAlpha (hov ? 0.45f : lit ? 0.25f : 0.10f));
            g.drawEllipse (c.x - rad, c.y - rad, rad * 2, rad * 2, 1.0f);
            if (isRoot)
            {
                g.setColour (Colours::white.withAlpha (0.9f));
                g.drawEllipse (c.x - rad - 3.0f, c.y - rad - 3.0f, rad * 2 + 6.0f, rad * 2 + 6.0f, 1.5f);
            }
            g.setColour (lit ? Colours::white : Theme::dim);
            g.setFont (Theme::font (9.5f, true));
            g.drawText (ht::noteNames[pc], Rectangle<float> (c.x - rad, c.y - rad, rad * 2, rad * 2), Justification::centred);
        }

        g.setColour (Colours::white.withAlpha (0.08f));
        g.drawVerticalLine (dividerX, 10.0f, (float) getHeight() - 10.0f);

        // ---- scale families (greyed out while a custom chord is in use)
        for (int i = 0; i < (int) fams.size(); ++i)
        {
            Graphics::ScopedSaveState rowState (g);
            if (customNow) g.beginTransparencyLayer (0.30f);
            const auto r = rowRect (i).toFloat();
            const bool sel = i == famSel;
            if (sel)
            {
                g.setGradientFill (ColourGradient (accent.brighter (0.1f), r.getX(), r.getY(), accent.darker (0.45f), r.getX(), r.getBottom(), false));
                g.fillRoundedRectangle (r, 4.0f);
            }
            else if (hover == hitRow0 + i)
            {
                g.setColour (Colours::white.withAlpha (0.06f));
                g.fillRoundedRectangle (r, 4.0f);
            }
            g.setColour (sel ? Colours::white : Theme::text.withAlpha (0.85f));
            g.setFont (Theme::font (10.5f, true));
            g.drawText (fams[(size_t) i].name, r.withTrimmedLeft (10.0f), Justification::centredLeft);

            if (sel)
            {
                const auto& f = fams[(size_t) i];
                const float cy = r.getCentreY();
                for (int side = 0; side < 2; ++side)
                {
                    g.setColour (hover == hitStep + side ? Colours::white : Colours::white.withAlpha (0.75f));
                    chevron (g, side == 0 ? r.getRight() - 112.0f : r.getRight() - 12.0f, cy, side == 0 ? -1.0f : 1.0f, 4.0f, 1.6f);
                }
                g.setColour (Colours::white);
                g.setFont (Theme::font (10.5f, true));
                g.drawFittedText (f.ext[(size_t) extSel[(size_t) i]].label, Rectangle<int> (roundToInt (r.getRight()) - 104, roundToInt (r.getY()), 84, roundToInt (r.getHeight())),
                                  Justification::centred, 1);
            }
            if (customNow) g.endTransparencyLayer();
        }
    }

    void mouseMove (const juce::MouseEvent& e) override { setHover (hit (e.getPosition())); }
    void mouseExit (const juce::MouseEvent&) override   { setHover (-1); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        sync();
        const int h = hit (e.getPosition());
        if (h == hitClose) { setOpen (false); return; }
        if (h >= hitNote0 && h < hitNote0 + 12)
        {
            const int pc = h - hitNote0;
            if (customNow)
            {
                const int m = juce::jlimit (1, 4095, getI (notes)) ^ (1 << pc);
                if (m != 0) setI (notes, (float) m);                         // toggle the note (never empty)
                repaint();
            }
            else setRoot (pc);
            return;
        }
        if (h == hitCustom)
        {
            if (! customNow)
            {
                // start from what is selected now, so you edit it rather than start over
                const int ch = getI (chord);
                if (ch != ht::chordChromatic)
                {
                    ht::TuningSettings ts; ts.root = rootNow; ts.chord = ch; ts.rebuild();
                    int m = 0;
                    for (int pc = 0; pc < 12; ++pc) if (ts.isChordPitchClass (pc)) m |= 1 << pc;
                    if (m != 0) setI (notes, (float) m);
                }
                setI (custom, 1.0f);
            }
            else setI (custom, 0.0f);
            sync(); repaint();
            return;
        }
        if (h == hitRootStep)     { setRoot ((rootNow + 11) % 12); return; }
        if (h == hitRootStep + 1) { setRoot ((rootNow + 1) % 12); return; }
        if (h >= hitRow0 && h < hitRow0 + (int) fams.size())
        {
            const int f = h - hitRow0;
            if (f != famSel || customNow) apply (f, extSel[(size_t) f]);
            return;
        }
        if ((h == hitStep || h == hitStep + 1) && famSel >= 0)
        {
            const int n = (int) fams[(size_t) famSel].ext.size();
            apply (famSel, (extSel[(size_t) famSel] + (h == hitStep ? n - 1 : 1)) % n);
        }
    }

private:
    struct Ext { juce::String label; int idx; };
    struct Family { juce::String name; std::vector<Ext> ext; };
    static constexpr int hitClose = 1, hitRootStep = 2, hitNote0 = 100, hitRow0 = 200, hitStep = 300, hitCustom = 400;
    static constexpr int dividerX = 448, rowH = 20, rowsY = 8;
    static constexpr int step = 40, dia = 25, blackCy = 65, whiteCy = 95;

    static int find (const char* name)
    {
        for (int i = 0; i < ht::numChords; ++i) if (std::strcmp (ht::chordTable[i].name, name) == 0) return i;
        return 0;
    }
    static int getI (juce::RangedAudioParameter& p) { return juce::roundToInt (p.convertFrom0to1 (p.getValue())); }
    static void setI (juce::RangedAudioParameter& p, float v)
    {
        p.beginChangeGesture();
        p.setValueNotifyingHost (p.convertTo0to1 (v));
        p.endChangeGesture();
    }

    static void chevron (juce::Graphics& g, float cx, float cy, float dir, float h, float w)
    {
        juce::Path p;
        p.startNewSubPath (cx - 0.5f * h * dir, cy - h);
        p.lineTo (cx + 0.5f * h * dir, cy);
        p.lineTo (cx - 0.5f * h * dir, cy + h);
        g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void setRoot (int pc) { setI (key, (float) pc); sync(); repaint(); }

    void apply (int f, int e)
    {
        famSel = f;
        extSel[(size_t) f] = e;
        setI (chord, (float) fams[(size_t) f].ext[(size_t) e].idx);
        if (getI (custom) != 0) setI (custom, 0.0f);
        sync();
        repaint();
    }

    // reads the parameters and works out which family / extension they correspond to
    void sync()
    {
        rootNow = juce::jlimit (0, 11, getI (key));
        customNow = getI (custom) != 0;
        const int ch = juce::jlimit (0, ht::numChords - 1, getI (chord));
        famSel = -1;
        if (! customNow)
            for (size_t f = 0; f < fams.size(); ++f)
                for (size_t e = 0; e < fams[f].ext.size(); ++e)
                    if (fams[f].ext[e].idx == ch) { famSel = (int) f; extSel[f] = (int) e; }
    }

    juce::Rectangle<int> closeRect() const { return { 8, 6, 22, 22 }; }
    int rootArrowL() const { return dividerX / 2 - 66; }
    int rootArrowR() const { return dividerX / 2 + 66; }
    juce::Rectangle<int> rowRect (int i) const { return { dividerX + 12, rowsY + i * rowH, getWidth() - dividerX - 24, rowH - 2 }; }
    juce::Rectangle<int> customRect() const { return { dividerX - 92, 7, 80, 22 }; }
    juce::Point<float> circleCentre (int pc) const
    {
        static const int whites[7] = { 0, 2, 4, 5, 7, 9, 11 };
        static const int blacks[5] = { 1, 3, 6, 8, 10 };
        static const float blackAt[5] = { 1, 2, 4, 5, 6 };
        const float x0 = (float) dividerX * 0.5f - 3.5f * (float) step;
        for (int i = 0; i < 7; ++i) if (whites[i] == pc) return { x0 + ((float) i + 0.5f) * (float) step, (float) whiteCy };
        for (int i = 0; i < 5; ++i) if (blacks[i] == pc) return { x0 + blackAt[i] * (float) step, (float) blackCy };
        return {};
    }

    int hit (juce::Point<int> p) const
    {
        if (closeRect().contains (p)) return hitClose;
        if (customRect().contains (p)) return hitCustom;
        if (! customNow)
        {
            if (juce::Rectangle<int> (rootArrowL() - 14, 22, 28, 28).contains (p)) return hitRootStep;
            if (juce::Rectangle<int> (rootArrowR() - 14, 22, 28, 28).contains (p)) return hitRootStep + 1;
        }
        for (int pc = 0; pc < 12; ++pc) if (circleCentre (pc).getDistanceFrom (p.toFloat()) <= (float) dia * 0.5f + 3.0f) return hitNote0 + pc;
        for (int i = 0; i < (int) fams.size(); ++i)
        {
            const auto r = rowRect (i);
            if (! r.contains (p)) continue;
            if (i == famSel)
            {
                if (p.x >= r.getRight() - 126 && p.x < r.getRight() - 96) return hitStep;
                if (p.x >= r.getRight() - 28) return hitStep + 1;
            }
            return hitRow0 + i;
        }
        return -1;
    }

    void setHover (int h) { if (h != hover) { hover = h; repaint(); } }

    void timerCallback() override
    {
        if (fading())
        {
            amt = open ? juce::jmin (1.0f, amt + 0.14f) : juce::jmax (0.0f, amt - 0.18f);
            setAlpha (Theme::easeOut (amt));
            if (! open && amt <= 0.0f) { setVisible (false); stopTimer(); return; }
            if (open && amt >= 1.0f) startTimerHz (15);
            repaint();
            return;
        }
        const int sig = getI (key) | (getI (chord) << 4) | (getI (custom) << 12) | (getI (notes) << 13);
        if (sig != lastSig) { lastSig = sig; sync(); repaint(); }
    }
    bool fading() const { return open ? amt < 1.0f : amt > 0.0f; }

    juce::RangedAudioParameter &key, &chord, &custom, &notes;
    std::vector<Family> fams;
    int extSel[5] = { 0, 0, 0, 0, 0 };
    int famSel = 0, rootNow = 0, hover = -1, lastSig = -1;
    bool customNow = false, open = false;
    float amt = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KeyChordDock)
};
