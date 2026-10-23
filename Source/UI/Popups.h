#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Theme.h"
#include "Controls.h"
#include "../PresetManager.h"

#ifndef JucePlugin_VersionString
 #define JucePlugin_VersionString "dev"
#endif

//==============================================================================
// Overlay that hosts one panel at a time with an eased fade/slide in and out, and click-outside-to-close.
// Everything lives inside the editor, so it scales with the UI-size setting (native popup menus would not).
class PopupHost : public juce::Component, private juce::Timer
{
public:
    PopupHost() { setVisible (false); }

    bool isOpen() const { return panel != nullptr && ! closing; }

    void show (std::unique_ptr<juce::Component> p, juce::Rectangle<int> anchor)
    {
        if (panel) finish();
        panel = std::move (p);
        addAndMakeVisible (*panel);
        const auto b = panel->getBounds();
        int x = anchor.getCentreX() - b.getWidth() / 2;
        int y = anchor.getBottom() - 4;
        if (y + b.getHeight() > getHeight() - 4) y = anchor.getY() - b.getHeight() + 4;
        target = { juce::jlimit (4, juce::jmax (4, getWidth() - b.getWidth() - 4), x), juce::jmax (4, y) };
        panel->setBounds (target.x, target.y + 10, b.getWidth(), b.getHeight());
        panel->setAlpha (0.0f);
        amt = 0.0f; closing = false;
        setVisible (true);
        toFront (false);
        t0 = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (60);
    }

    void close()
    {
        if (panel == nullptr || closing) return;
        closing = true;
        t0 = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (60);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black.withAlpha (0.40f * amt)); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (panel == nullptr || ! panel->getBounds().contains (e.getPosition())) close();
    }

private:
    void timerCallback() override
    {
        const float p = (float) ((juce::Time::getMillisecondCounterHiRes() - t0) / (closing ? 110.0 : 170.0));
        amt = closing ? 1.0f - Theme::easeOut (p) : Theme::easeOut (p);
        if (panel)
        {
            panel->setAlpha (amt);
            panel->setTopLeftPosition (target.x, target.y + (int) ((1.0f - amt) * 10.0f));
        }
        repaint();
        if (p >= 1.0f) { stopTimer(); if (closing) finish(); }
    }

    void finish()
    {
        stopTimer();
        if (panel) { removeChildComponent (panel.get()); panel.reset(); }
        setVisible (false);
        closing = false;
        amt = 0.0f;
    }

    std::unique_ptr<juce::Component> panel;
    juce::Point<int> target;
    double t0 = 0.0;
    float amt = 0.0f;
    bool closing = false;
};

namespace PanelUI
{
    constexpr int M = 12;   // margin for the soft shadow

    inline void background (juce::Graphics& g, juce::Rectangle<float> r)
    {
        using namespace juce;
        for (int i = 6; i >= 1; --i)
        {
            g.setColour (Colours::black.withAlpha (0.08f));
            g.fillRoundedRectangle (r.expanded ((float) i * 1.4f).translated (0.0f, (float) i), Theme::rPanel + (float) i * 0.7f);
        }
        g.setGradientFill (ColourGradient (Colour (0xff282a2f), 0, r.getY(), Colour (0xff15161a), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, Theme::rPanel);
        g.setColour (Colours::white.withAlpha (0.10f));
        g.drawRoundedRectangle (r.reduced (0.5f), Theme::rPanel, 1.0f);
    }

    inline void pill (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c)
    {
        g.setColour (c.withAlpha (0.18f));
        g.fillRoundedRectangle (r.expanded (2.0f), Theme::rCtl);
        g.setGradientFill (juce::ColourGradient (c.brighter (0.1f), r.getX(), r.getY(), c.darker (0.55f), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, Theme::rCtl);
    }
}

//==============================================================================
// KEY & CHORD in one panel: root / custom notes on the left, Chromatic + the Major / Minor / Extra columns on the right.
// It stays open while you audition; click outside to close.
class KeyChordPanel : public juce::Component
{
public:
    KeyChordPanel (PopupHost&, juce::AudioProcessorValueTreeState& s)
        : key (*s.getParameter (ParamID::key)), chord (*s.getParameter (ParamID::chord)),
          custom (*s.getParameter (ParamID::custom)), notes (*s.getParameter (ParamID::customNotes))
    {
        const char* last = nullptr;
        for (int i = 0; i < ht::numChords; ++i)
        {
            if (i == ht::chordChromatic) continue;                       // Chromatic has its own button
            if (last == nullptr || std::strcmp (last, ht::chordTable[i].group) != 0)
            {
                groups.push_back ({ ht::chordTable[i].group, {} });
                last = ht::chordTable[i].group;
            }
            groups.back().items.push_back (i);
        }
        int rows = 0;
        for (auto& gr : groups) rows = juce::jmax (rows, (int) gr.items.size());

        noteBox.setTextToShowWhenEmpty ("type notes, e.g.  C Eb G Bb", Theme::faint);
        noteBox.setFont (Theme::font (12.0f));
        noteBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0b0c0e));
        noteBox.setColour (juce::TextEditor::outlineColourId, juce::Colours::white.withAlpha (0.10f));
        noteBox.setColour (juce::TextEditor::focusedOutlineColourId, Theme::specHigh.withAlpha (0.6f));
        noteBox.setColour (juce::TextEditor::textColourId, Theme::text);
        noteBox.setText (maskToText (getI (notes)), false);
        noteBox.onReturnKey = [this] { applyTyped(); };
        addAndMakeVisible (noteBox);

        setSize (leftW + rightW + 2 * PanelUI::M, headerY + rows * rowH + scaleGap + bottomPad + 2 * PanelUI::M);
    }

    void resized() override
    {
        noteBox.setBounds (PanelUI::M + pad, PanelUI::M + 214, leftW - 2 * pad - 58, 26);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        const auto r = getLocalBounds().toFloat().reduced ((float) PanelUI::M);
        PanelUI::background (g, r);

        const int root = getI (key), ch = getI (chord), mask = juce::jlimit (1, 4095, getI (notes));
        const bool isCustom = getI (custom) != 0;
        ht::TuningSettings ts; ts.root = root; ts.chord = ch; ts.custom = isCustom; ts.customMask = (uint16_t) mask; ts.rebuild();

        g.setColour (Theme::dim);
        Theme::drawSpaced (g, "KEY & CHORD", Rectangle<float> (r.getX() + 16, r.getY() + 12, 200, 12), Justification::left, 2.4f, Theme::font (9.0f, true));

        // divider between the note side and the chord side
        g.setColour (Colours::white.withAlpha (0.06f));
        g.fillRect (Rectangle<float> ((float) (PanelUI::M + leftW), r.getY() + 40.0f, 1.0f, r.getHeight() - 52.0f));

        // ---------------- left: notes ----------------
        g.setColour (isCustom ? Theme::specHigh : Theme::dim);
        Theme::drawSpaced (g, isCustom ? "CUSTOM NOTES  -  CLICK TO ADD / REMOVE" : "ROOT NOTE",
                           Rectangle<float> (r.getX() + (float) pad, (float) (PanelUI::M + 40), (float) leftW - 2 * pad, 12), Justification::left, 1.6f, Theme::font (8.5f, true));

        for (int pc = 0; pc < 12; ++pc)
        {
            const auto c = centre (pc);
            const bool lit = ts.isChordPitchClass (pc);                         // in the chord / scale
            const bool isRoot = ! isCustom && ch != ht::chordChromatic && pc == root;
            const bool isHover = hover == hitNote0 + pc;
            const float rad = (float) dia * 0.5f;
            const Colour litCol = Theme::specHigh.darker (0.15f);
            g.setGradientFill (lit ? ColourGradient (litCol.brighter (0.1f), c.x, c.y - rad, litCol.darker (0.6f), c.x, c.y + rad, false)
                                   : ColourGradient (Colour (0xff3a3c42), c.x, c.y - rad, Colour (0xff121316), c.x, c.y + rad, false));
            g.fillEllipse (c.x - rad, c.y - rad, rad * 2, rad * 2);
            g.setColour (Colours::white.withAlpha (isHover ? 0.45f : lit ? 0.22f : 0.10f));
            g.drawEllipse (c.x - rad, c.y - rad, rad * 2, rad * 2, 1.0f);
            if (isRoot)                                                          // root: ring around its (lit) note
            {
                g.setColour (Theme::specLow);
                g.drawEllipse (c.x - rad - 3.0f, c.y - rad - 3.0f, rad * 2 + 6.0f, rad * 2 + 6.0f, 1.6f);
            }
            g.setColour (lit ? Colours::white : Theme::dim);
            g.setFont (Theme::font (10.5f, true));
            g.drawText (ht::noteNames[pc], Rectangle<float> (c.x - rad, c.y - rad, rad * 2, rad * 2), Justification::centred);
        }

        // custom toggle
        {
            const auto tr = customToggleRect().toFloat();
            const bool hov = hover == hitCustom;
            g.setColour (Colours::white.withAlpha (hov ? 0.07f : 0.03f));
            g.fillRoundedRectangle (tr, Theme::rCtl);
            const auto sw = Rectangle<float> (tr.getX() + 10.0f, tr.getCentreY() - 7.0f, 26.0f, 14.0f);
            g.setColour (isCustom ? Theme::specHigh.withAlpha (0.85f) : Colour (0xff2a2c31));
            g.fillRoundedRectangle (sw, 7.0f);
            g.setColour (isCustom ? Colours::white : Theme::dim);
            const float kx = isCustom ? sw.getRight() - 12.0f : sw.getX() + 2.0f;
            g.fillEllipse (kx, sw.getY() + 2.0f, 10.0f, 10.0f);
            g.setColour (isCustom ? Theme::text : Theme::dim);
            Theme::drawSpaced (g, "CUSTOM CHORD", tr.withTrimmedLeft (46.0f), Justification::centredLeft, 1.8f, Theme::font (9.0f, true));
        }

        // "SET" button next to the note text box
        {
            const auto sr = setRect().toFloat();
            const bool hov = hover == hitSet;
            g.setColour (Theme::specHigh.withAlpha (hov ? 0.30f : 0.16f));
            g.fillRoundedRectangle (sr, Theme::rCtl);
            g.setColour (hov ? Colours::white : Theme::text);
            Theme::drawSpaced (g, "SET", sr, Justification::centred, 1.6f, Theme::font (9.0f, true));
        }
        g.setColour (badInput ? Theme::warn : Theme::faint);
        g.setFont (Theme::font (9.0f));
        g.drawText (badInput ? "couldn't read that - use note names like C, F#, Bb"
                             : "press Enter or SET - typing turns Custom on",
                    Rectangle<int> (PanelUI::M + pad, PanelUI::M + 244, leftW - 2 * pad, 14), Justification::centredLeft);

        // ---------------- right: chords ----------------
        {
            const auto cr = chromaticRect().toFloat();
            const bool on = ! isCustom && ch == ht::chordChromatic;
            if (on) PanelUI::pill (g, cr, Theme::specMid.darker (0.2f));
            else { g.setColour (Colours::white.withAlpha (hover == ht::chordChromatic ? 0.10f : 0.05f)); g.fillRoundedRectangle (cr, Theme::rCtl); }
            g.setColour (on ? Colours::white : Theme::text.withAlpha (isCustom ? 0.45f : 0.85f));
            Theme::drawSpaced (g, "CHROMATIC", cr, Justification::centred, 1.8f, Theme::font (9.0f, true));
        }

        const Colour cols[] = { Theme::specLow, Theme::specHigh, Theme::cRange };
        const float dimA = isCustom ? 0.40f : 1.0f;
        for (int c = 0; c < (int) groups.size(); ++c)
        {
            g.setColour (cols[c % 3].withMultipliedAlpha (dimA));
            Theme::drawSpaced (g, String (groups[(size_t) c].name).toUpperCase(),
                               Rectangle<float> ((float) (colX (c) + 8), (float) (PanelUI::M + 40), (float) colW, 12), Justification::left, 1.8f, Theme::font (8.5f, true));
            for (int k = 0; k < (int) groups[(size_t) c].items.size(); ++k)
            {
                const int idx = groups[(size_t) c].items[(size_t) k];
                const auto ir = itemRect (c, k).toFloat();
                if (k > 0 && ht::chordTable[idx].scale && ! ht::chordTable[groups[(size_t) c].items[(size_t) k - 1]].scale)
                {
                    g.setColour (Colours::white.withAlpha (0.07f));
                    g.fillRect (Rectangle<float> (ir.getX() + 8.0f, ir.getY() - (float) scaleGap * 0.5f - 1.0f, ir.getWidth() - 16.0f, 1.0f));
                }
                const bool sel = ! isCustom && idx == ch;
                if (sel) PanelUI::pill (g, ir, cols[c % 3].darker (0.2f));
                else if (idx == hover) { g.setColour (Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (ir, Theme::rCtl); }
                g.setColour (sel ? Colours::white : (ht::chordTable[idx].scale ? Theme::dim : Theme::text).withMultipliedAlpha (dimA * 0.95f));
                g.setFont (Theme::font (11.0f, sel));
                g.drawText (ht::chordTable[idx].name, ir.withTrimmedLeft (10.0f), Justification::centredLeft);
            }
        }
    }

    void mouseMove (const juce::MouseEvent& e) override { const int h = hit (e.getPosition()); if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const juce::MouseEvent&) override   { hover = -1; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int h = hit (e.getPosition());
        if (h < 0) return;
        if (h >= hitNote0 && h < hitNote0 + 12)
        {
            const int pc = h - hitNote0;
            if (getI (custom) != 0)
            {
                const int m = juce::jlimit (1, 4095, getI (notes)) ^ (1 << pc);
                if (m != 0) { set (notes, (float) m); noteBox.setText (maskToText (m), false); }     // never empty
            }
            else set (key, (float) pc);
        }
        else if (h == hitCustom) set (custom, getI (custom) != 0 ? 0.0f : 1.0f);
        else if (h == hitSet)    applyTyped();
        else { set (chord, (float) h); set (custom, 0.0f); }                                       // a table chord (incl. Chromatic)
        badInput = false;
        repaint();
    }

    // "C Eb G Bb", "c,e,g", "F#A#C#" ... -> 12-bit mask; 0 if unreadable
    static int parseNotes (const juce::String& s)
    {
        static const int letterPc[7] = { 9, 11, 0, 2, 4, 5, 7 };          // A B C D E F G
        int mask = 0, cur = -1;
        auto flush = [&] { if (cur >= 0) mask |= 1 << ((cur % 12 + 12) % 12); cur = -1; };
        for (auto ch : s)
        {
            const bool afterNote = cur >= 0;
            if (afterNote && (ch == '#' || ch == 0x266F))               { ++cur; continue; }
            if (afterNote && (ch == 'b' || ch == 0x266D))               { --cur; continue; }
            const auto up = juce::CharacterFunctions::toUpperCase (ch);
            if (up >= 'A' && up <= 'G')                                 { flush(); cur = letterPc[up - 'A']; continue; }
            if (ch == ' ' || ch == ',' || ch == '-' || ch == '/' || ch == '\t') { flush(); continue; }
            return 0;                                                   // anything else = unreadable
        }
        flush();
        return mask;
    }

private:
    struct Group { const char* name; std::vector<int> items; };
    static constexpr int hitNote0 = 1000, hitCustom = 2000, hitSet = 2001;
    static constexpr int step = 38, dia = 30, pad = 16;
    static constexpr int leftW = 7 * step + 2 * pad, colW = 106, rightW = 3 * colW + 2 * pad;
    static constexpr int headerY = 58, rowH = 19, scaleGap = 8, bottomPad = 14;

    static int getI (juce::RangedAudioParameter& p) { return juce::roundToInt (p.convertFrom0to1 (p.getValue())); }
    static void set (juce::RangedAudioParameter& p, float v)
    {
        p.beginChangeGesture();
        p.setValueNotifyingHost (p.convertTo0to1 (v));
        p.endChangeGesture();
    }
    static juce::String maskToText (int m)
    {
        juce::String t;
        for (int pc = 0; pc < 12; ++pc) if ((m >> pc) & 1) t << (t.isEmpty() ? "" : " ") << ht::noteNames[pc];
        return t;
    }
    void applyTyped()
    {
        const int m = parseNotes (noteBox.getText());
        badInput = m == 0;
        if (! badInput)
        {
            set (notes, (float) m);
            set (custom, 1.0f);
            noteBox.setText (maskToText (m), false);
        }
        repaint();
    }

    juce::Point<float> centre (int pc) const
    {
        static const int whites[7] = { 0, 2, 4, 5, 7, 9, 11 };
        static const int blacks[5] = { 1, 3, 6, 8, 10 };
        static const float blackAt[5] = { 1, 2, 4, 5, 6 };
        const float x0 = (float) (PanelUI::M + pad);
        for (int i = 0; i < 7; ++i) if (whites[i] == pc) return { x0 + (float) i * (float) step + (float) step * 0.5f, (float) PanelUI::M + 120.0f };
        for (int i = 0; i < 5; ++i) if (blacks[i] == pc) return { x0 + blackAt[i] * (float) step, (float) PanelUI::M + 82.0f };
        return {};
    }
    juce::Rectangle<int> customToggleRect() const { return { PanelUI::M + pad, PanelUI::M + 176, leftW - 2 * pad, 28 }; }
    juce::Rectangle<int> setRect() const          { return { PanelUI::M + leftW - pad - 52, PanelUI::M + 214, 52, 26 }; }
    int colX (int c) const                        { return PanelUI::M + leftW + pad + c * colW; }
    juce::Rectangle<int> chromaticRect() const    { return { PanelUI::M + leftW + rightW - pad - 120, PanelUI::M + 9, 120, 22 }; }
    juce::Rectangle<int> itemRect (int c, int k) const
    {
        const auto& items = groups[(size_t) c].items;
        int y = PanelUI::M + headerY + k * rowH;
        for (int j = 1; j <= k; ++j)
            if (ht::chordTable[items[(size_t) j]].scale && ! ht::chordTable[items[(size_t) j - 1]].scale) { y += scaleGap; break; }
        return { colX (c), y, colW - 6, rowH - 2 };
    }
    int hit (juce::Point<int> p) const
    {
        for (int pc = 0; pc < 12; ++pc) if (centre (pc).getDistanceFrom (p.toFloat()) <= (float) dia * 0.5f + 3.0f) return hitNote0 + pc;
        if (customToggleRect().contains (p)) return hitCustom;
        if (setRect().contains (p)) return hitSet;
        if (chromaticRect().contains (p)) return ht::chordChromatic;
        for (int c = 0; c < (int) groups.size(); ++c)
            for (int k = 0; k < (int) groups[(size_t) c].items.size(); ++k)
                if (itemRect (c, k).contains (p)) return groups[(size_t) c].items[(size_t) k];
        return -1;
    }

    juce::RangedAudioParameter &key, &chord, &custom, &notes;
    juce::TextEditor noteBox;
    std::vector<Group> groups;
    int hover = -1;
    bool badInput = false;
};

//==============================================================================
class PresetPanel : public juce::Component
{
public:
    PresetPanel (PopupHost& h, PartiklAudioProcessor& p, std::function<void()> onChange)
        : host (h), proc (p), changed (std::move (onChange))
    {
        rebuild();
        current = proc.getPresetName();

        nameBox.setTextToShowWhenEmpty ("name your preset...", Theme::faint);
        nameBox.setFont (Theme::font (12.0f));
        nameBox.setText (PresetManager::userNames().contains (current) ? current : "", false);
        addAndMakeVisible (nameBox);
        saveBtn.painter = [] (juce::Graphics& g, juce::Rectangle<float> b, bool hov) { drawButton (g, b, "SAVE", hov, Theme::specHigh); };
        saveBtn.onClick = [this] { doSave(); };
        folderBtn.painter = [] (juce::Graphics& g, juce::Rectangle<float> b, bool hov) { drawButton (g, b, "FOLDER", hov, Theme::dim); };
        folderBtn.onClick = [] { PresetManager::folder().revealToUser(); };
        addAndMakeVisible (saveBtn);
        addAndMakeVisible (folderBtn);
        setSize (w + 2 * PanelUI::M, headerH + visibleRows * rowH + footerH + 2 * PanelUI::M);
        resized();
    }

    void resized() override
    {
        const int y = getHeight() - PanelUI::M - footerH + 12;
        nameBox.setBounds (PanelUI::M + 12, y, w - 12 - 12 - 130, 26);
        saveBtn.setBounds (PanelUI::M + w - 12 - 124, y, 58, 26);
        folderBtn.setBounds (PanelUI::M + w - 12 - 62, y, 62, 26);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        const auto r = getLocalBounds().toFloat().reduced ((float) PanelUI::M);
        PanelUI::background (g, r);
        g.setColour (Theme::dim);
        Theme::drawSpaced (g, "PRESETS  -  KNOBS ONLY, KEY & CHORD STAY", Rectangle<float> (r.getX() + 14, r.getY() + 10, r.getWidth() - 20, 12), Justification::left, 1.6f, Theme::font (8.5f, true));

        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (listArea());
        for (int i = 0; i < (int) rows.size(); ++i)
        {
            const auto rr = rowRect (i).toFloat();
            if (rr.getBottom() < (float) listArea().getY() || rr.getY() > (float) listArea().getBottom()) continue;
            const auto& row = rows[(size_t) i];
            if (row.header)
            {
                g.setColour (row.factory ? Theme::specLow : Theme::specHigh);
                Theme::drawSpaced (g, row.name, rr.withTrimmedLeft (8.0f), Justification::left, 2.0f, Theme::font (8.5f, true));
                continue;
            }
            if (row.name == current) PanelUI::pill (g, rr.reduced (2.0f, 1.0f), row.factory ? Theme::specLow.darker (0.2f) : Theme::specHigh.darker (0.2f));
            else if (i == hover) { g.setColour (Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (rr.reduced (2.0f, 1.0f), Theme::rSmall + 1.0f); }
            g.setColour (row.name == current ? Colours::white : Theme::text.withAlpha (0.9f));
            g.setFont (Theme::font (12.0f, row.name == current));
            g.drawText (row.name, rr.withTrimmedLeft (14.0f), Justification::centredLeft);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override { const int h = hit (e.getPosition()); if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const juce::MouseEvent&) override   { hover = -1; repaint(); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& d) override
    {
        const int maxScroll = juce::jmax (0, (int) rows.size() * rowH - visibleRows * rowH);
        scroll = juce::jlimit (0, maxScroll, scroll - (int) (d.deltaY * 120.0f));
        repaint();
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int h = hit (e.getPosition());
        if (h < 0 || rows[(size_t) h].header) return;
        PresetManager::loadByName (proc.apvts, rows[(size_t) h].name);
        proc.setPresetName (rows[(size_t) h].name);
        changed();
        host.close();
    }

private:
    struct Row { juce::String name; bool header, factory; };

    static void drawButton (juce::Graphics& g, juce::Rectangle<float> b, const juce::String& t, bool hov, juce::Colour c)
    {
        g.setColour (juce::Colours::white.withAlpha (hov ? 0.10f : 0.05f));
        g.fillRoundedRectangle (b.reduced (0.5f), Theme::rCtl);
        g.setColour (hov ? c : c.withAlpha (0.75f));
        g.drawRoundedRectangle (b.reduced (0.5f), Theme::rCtl, 1.0f);
        Theme::drawSpaced (g, t, b, juce::Justification::centred, 1.4f, Theme::font (9.0f, true));
    }

    void rebuild()
    {
        rows.clear();
        rows.push_back ({ "FACTORY", true, true });
        for (auto& f : PresetManager::factory()) rows.push_back ({ f.name, false, true });
        const auto users = PresetManager::userNames();
        rows.push_back ({ "USER", true, false });
        if (users.isEmpty()) rows.push_back ({ "(none yet - save one below)", true, false });
        for (auto& u : users) rows.push_back ({ u, false, false });
    }

    void doSave()
    {
        const auto n = juce::File::createLegalFileName (nameBox.getText().trim());
        if (n.isEmpty() || PresetManager::factory().end() != std::find_if (PresetManager::factory().begin(), PresetManager::factory().end(),
                                                                         [&] (const PresetManager::Factory& f) { return n == f.name; }))
        { nameBox.setText ("", false); nameBox.setTextToShowWhenEmpty ("pick a unique name...", Theme::warn); nameBox.repaint(); return; }
        if (PresetManager::save (proc.apvts, n)) { proc.setPresetName (n); changed(); host.close(); }
    }

    juce::Rectangle<int> listArea() const { return { PanelUI::M + 6, PanelUI::M + headerH, w - 12, visibleRows * rowH }; }
    juce::Rectangle<int> rowRect (int i) const { return { PanelUI::M + 6, PanelUI::M + headerH + i * rowH - scroll, w - 12, rowH }; }
    int hit (juce::Point<int> p) const
    {
        if (! listArea().contains (p)) return -1;
        for (int i = 0; i < (int) rows.size(); ++i) if (rowRect (i).contains (p)) return i;
        return -1;
    }

    PopupHost& host;
    PartiklAudioProcessor& proc;
    std::function<void()> changed;
    std::vector<Row> rows;
    juce::String current;
    juce::TextEditor nameBox;
    ClickArea saveBtn, folderBtn;
    int hover = -1, scroll = 0;
    static constexpr int w = 264, headerH = 32, rowH = 22, visibleRows = 11, footerH = 50;
};

//==============================================================================
class MenuPanel : public juce::Component
{
public:
    MenuPanel (PopupHost& h, float currentScale, std::function<void (float)> onScale, std::function<void()> onAbout)
        : host (h), cur (currentScale), scaleCb (std::move (onScale)), aboutCb (std::move (onAbout))
    {
        setSize (w + 2 * PanelUI::M, 162 + 2 * PanelUI::M);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        const auto r = getLocalBounds().toFloat().reduced ((float) PanelUI::M);
        PanelUI::background (g, r);
        g.setColour (Theme::dim);
        Theme::drawSpaced (g, "INTERFACE SIZE", Rectangle<float> (r.getX() + 16, r.getY() + 12, 200, 12), Justification::left, 2.2f, Theme::font (8.5f, true));
        for (int i = 0; i < 4; ++i)
        {
            const auto c = chip (i).toFloat();
            const bool on = std::abs (cur - scales[i]) < 0.01f;
            if (on) PanelUI::pill (g, c, Theme::specMid);
            else if (hover == i) { g.setColour (Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (c, Theme::rCtl); }
            g.setColour (on ? Colours::white : Theme::text.withAlpha (0.85f));
            g.setFont (Theme::font (11.0f, true));
            g.drawText (String (roundToInt (scales[i] * 100)) + "%", c, Justification::centred);
        }
        for (int i = 0; i < 2; ++i)
        {
            const auto rr = rowRect (i).toFloat();
            if (hover == 10 + i) { g.setColour (Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (rr, Theme::rSmall + 1.0f); }
            g.setColour (Theme::text);
            Theme::drawSpaced (g, i == 0 ? "ABOUT / CREDITS" : "OPEN PRESET FOLDER", rr.withTrimmedLeft (12.0f), Justification::left, 1.6f, Theme::font (9.5f, true));
        }
    }

    void mouseMove (const juce::MouseEvent& e) override { const int h = hit (e.getPosition()); if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const juce::MouseEvent&) override   { hover = -1; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int h = hit (e.getPosition());
        if (h < 0) return;
        if (h < 4) { cur = scales[h]; scaleCb (cur); repaint(); return; }
        host.close();
        if (h == 10) aboutCb(); else PresetManager::folder().revealToUser();
    }

private:
    juce::Rectangle<int> chip (int i) const { return { PanelUI::M + 14 + i * 54, PanelUI::M + 36, 50, 26 }; }
    juce::Rectangle<int> rowRect (int i) const { return { PanelUI::M + 8, PanelUI::M + 80 + i * 36, w - 16, 30 }; }
    int hit (juce::Point<int> p) const
    {
        for (int i = 0; i < 4; ++i) if (chip (i).contains (p)) return i;
        for (int i = 0; i < 2; ++i) if (rowRect (i).contains (p)) return 10 + i;
        return -1;
    }

    PopupHost& host;
    float cur;
    std::function<void (float)> scaleCb;
    std::function<void()> aboutCb;
    int hover = -1;
    static constexpr int w = 232;
    static constexpr float scales[4] = { 0.75f, 1.0f, 1.25f, 1.5f };
};

//==============================================================================
class AboutPanel : public juce::Component
{
public:
    explicit AboutPanel (PopupHost& h) : host (h) { setSize (380 + 2 * PanelUI::M, 286 + 2 * PanelUI::M); }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        const auto r = getLocalBounds().toFloat().reduced ((float) PanelUI::M);
        PanelUI::background (g, r);

        const auto& lg = Theme::logo();
        const float lw = 250.0f, lh = lw * (float) lg.getHeight() / (float) lg.getWidth();
        g.setOpacity (1.0f);
        const float sc = g.getInternalContext().getPhysicalPixelScaleFactor();
        // the particle wave makes the image right-heavy: align the baked-in "Spectral Harmonic Tuner" subheader
        // (pixels 181..809 of the 1200 px source) with the centred text below, not the image's own centre
        constexpr float subCentre = (181.0f + 809.0f) * 0.5f / 1200.0f;
        g.drawImage (Theme::smoothScaled (lg, roundToInt (lw * sc), roundToInt (lh * sc)), Rectangle<float> (r.getCentreX() - lw * subCentre, r.getY() + 14.0f, lw, lh));

        g.setGradientFill (ColourGradient (Theme::specLow, r.getX() + 60, 0, Theme::specHigh, r.getRight() - 60, 0, false));
        g.fillRoundedRectangle (r.getCentreX() - 40.0f, r.getY() + 110.0f, 80.0f, 2.0f, 1.0f);

        g.setColour (Theme::text);
        g.setFont (Theme::font (13.0f, true));
        g.drawText (String ("Version ") + JucePlugin_VersionString, Rectangle<float> (r.getX(), r.getY() + 122.0f, r.getWidth(), 18.0f), Justification::centred);
        g.setFont (Theme::font (13.0f));
        g.drawText (CharPointer_UTF8 ("Created by Soundkiller"), Rectangle<float> (r.getX(), r.getY() + 144.0f, r.getWidth(), 18.0f), Justification::centred);

        g.setColour (Theme::dim);
        g.setFont (Theme::font (11.0f));
        g.drawFittedText ("PARTIKL is a spectral harmonic tuner: every partial of the signal is measured and pulled onto the chord or scale you choose, "
                          "then widened with spread, a chord-locked grain shimmer and an echo.",
                          Rectangle<int> ((int) r.getX() + 28, (int) r.getY() + 170, (int) r.getWidth() - 56, 46), Justification::centred, 3);
        g.setColour (Theme::faint);
        g.setFont (Theme::font (10.0f));
        g.drawText (String ("VST3  -  JUCE ") + SystemStats::getJUCEVersion().fromFirstOccurrenceOf ("JUCE v", false, false) + "  -  (c) " + String (Time::getCurrentTime().getYear()) + " Soundkiller",
                    Rectangle<float> (r.getX(), r.getBottom() - 50.0f, r.getWidth(), 14.0f), Justification::centred);
        g.drawText ("Poppins typeface by Indian Type Foundry, SIL Open Font License",
                    Rectangle<float> (r.getX(), r.getBottom() - 36.0f, r.getWidth(), 14.0f), Justification::centred);
        g.setColour (Theme::faint.withAlpha (0.8f));
        g.setFont (Theme::font (9.0f));
        g.drawText ("click anywhere to close", Rectangle<float> (r.getX(), r.getBottom() - 20.0f, r.getWidth(), 12.0f), Justification::centred);
    }

    void mouseDown (const juce::MouseEvent&) override { host.close(); }

private:
    PopupHost& host;
};
