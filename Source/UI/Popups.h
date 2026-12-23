// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Theme.h"
#include "Controls.h"
#include "../PresetManager.h"
#include "../License/License.h"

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
class PresetPanel : public juce::Component
{
public:
    PresetPanel (PopupHost& h, PartiklAudioProcessor& p, std::function<void()> onChange)
        : host (h), proc (p), changed (std::move (onChange))
    {
        rebuild();
        current = proc.getPresetName();

        const bool isUser = std::any_of (rows.begin(), rows.end(), [&] (const Row& r) { return ! r.header && ! r.info.factory && r.info.name == current; });
        for (auto* box : { &nameBox, &authorBox })
        {
            box->setFont (Theme::font (12.0f));
            addAndMakeVisible (*box);
        }
        nameBox.setTextToShowWhenEmpty ("preset name", Theme::faint);
        nameBox.setText (isUser ? current : "", false);
        authorBox.setTextToShowWhenEmpty ("author", Theme::faint);
        authorBox.setText (PresetManager::lastAuthor(), false);
        nameBox.onReturnKey = authorBox.onReturnKey = [this] { doSave(); };

        saveBtn.painter = [] (juce::Graphics& g, juce::Rectangle<float> b, bool hov) { drawButton (g, b, "SAVE", hov, Theme::specHigh); };
        saveBtn.onClick = [this] { doSave(); };
        folderBtn.painter = [] (juce::Graphics& g, juce::Rectangle<float> b, bool hov) { drawButton (g, b, "FOLDER", hov, Theme::dim); };
        folderBtn.onClick = [] { PresetManager::ensureFolders(); PresetManager::root().revealToUser(); };
        addAndMakeVisible (saveBtn);
        addAndMakeVisible (folderBtn);
        setSize (w + 2 * PanelUI::M, headerH + visibleRows * rowH + footerH + 2 * PanelUI::M);
        resized();
    }

    void resized() override
    {
        const int y = getHeight() - PanelUI::M - footerH + 10;
        nameBox.setBounds   (PanelUI::M + 12, y, w - 24, 26);
        authorBox.setBounds (PanelUI::M + 12, y + 32, w - 24 - 132, 26);
        saveBtn.setBounds   (PanelUI::M + w - 12 - 124, y + 32, 58, 26);
        folderBtn.setBounds (PanelUI::M + w - 12 - 62,  y + 32, 62, 26);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        const auto r = getLocalBounds().toFloat().reduced ((float) PanelUI::M);
        PanelUI::background (g, r);
        g.setColour (Theme::dim);
        Theme::drawSpaced (g, "PRESETS  -  KNOBS ONLY, KEY & CHORD STAY", Rectangle<float> (r.getX() + 14, r.getY() + 10, r.getWidth() - 20, 12), Justification::left, 1.6f, Theme::font (8.5f, true));

        if (saveError.isNotEmpty())
        {
            g.setColour (Theme::warn);
            g.setFont (Theme::font (9.0f));
            g.drawText (saveError, Rectangle<float> (r.getX() + 12, r.getBottom() - 15.0f, r.getWidth() - 24, 12), Justification::centredLeft, true);
        }

        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (listArea());
        for (int i = 0; i < (int) rows.size(); ++i)
        {
            const auto rr = rowRect (i).toFloat();
            if (rr.getBottom() < (float) listArea().getY() || rr.getY() > (float) listArea().getBottom()) continue;
            const auto& row = rows[(size_t) i];
            if (row.header)
            {
                g.setColour (row.info.factory ? Theme::specLow : Theme::specHigh);
                Theme::drawSpaced (g, row.info.name, rr.withTrimmedLeft (8.0f), Justification::left, 2.0f, Theme::font (8.5f, true));
                continue;
            }
            const bool sel = row.info.name == current;
            if (sel) PanelUI::pill (g, rr.reduced (2.0f, 1.0f), row.info.factory ? Theme::specLow.darker (0.2f) : Theme::specHigh.darker (0.2f));
            else if (i == hover) { g.setColour (Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (rr.reduced (2.0f, 1.0f), Theme::rSmall + 1.0f); }

            auto tr = rr.withTrimmedLeft (14.0f).withTrimmedRight (10.0f);
            if (row.info.author.isNotEmpty())                                     // author, right-aligned and quieter
            {
                const auto af = Theme::font (10.0f);
                const float aw = jmin (tr.getWidth() * 0.45f, Theme::textWidth (af, row.info.author) + 4.0f);
                g.setColour (sel ? Colours::white.withAlpha (0.75f) : Theme::dim);
                g.setFont (af);
                g.drawText (row.info.author, tr.removeFromRight (aw), Justification::centredRight, true);
                tr.removeFromRight (8.0f);
            }
            g.setColour (sel ? Colours::white : Theme::text.withAlpha (0.9f));
            g.setFont (Theme::font (12.0f, sel));
            g.drawText (row.info.name, tr, Justification::centredLeft, true);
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
        const auto& i = rows[(size_t) h].info;
        if (i.name == PresetManager::initName) PresetManager::loadByName (proc.apvts, i.name);
        else PresetManager::loadFile (proc.apvts, i.file);
        proc.setPresetName (i.name);
        proc.setPresetAuthor (i.author);
        changed();
        host.close();
    }

private:
    struct Row { PresetManager::Info info; bool header = false; };

    static void drawButton (juce::Graphics& g, juce::Rectangle<float> b, const juce::String& t, bool hov, juce::Colour c)
    {
        g.setColour (juce::Colours::white.withAlpha (hov ? 0.10f : 0.05f));
        g.fillRoundedRectangle (b.reduced (0.5f), Theme::rCtl);
        g.setColour (hov ? c : c.withAlpha (0.75f));
        g.drawRoundedRectangle (b.reduced (0.5f), Theme::rCtl, 1.0f);
        Theme::drawSpaced (g, t, b, juce::Justification::centred, 1.4f, Theme::font (9.0f, true));
    }

    static Row header (const juce::String& t, bool factory) { Row r; r.header = true; r.info.name = t; r.info.factory = factory; return r; }

    void rebuild()
    {
        rows.clear();
        rows.push_back (header ("FACTORY", true));
        { Row r; r.info = { PresetManager::initName, {}, {}, true }; rows.push_back (r); }
        for (auto& f : PresetManager::factoryPresets()) { Row r; r.info = f; rows.push_back (r); }
        const auto users = PresetManager::userPresets();
        rows.push_back (header ("USER", false));
        if (users.empty()) rows.push_back (header ("(none yet - save one below)", false));
        for (auto& u : users) { Row r; r.info = u; rows.push_back (r); }
    }

    void doSave()
    {
        const auto n = nameBox.getText().trim(), a = authorBox.getText().trim();
        if (juce::File::createLegalFileName (n).isEmpty()) { saveError = "give the preset a name"; repaint(); return; }
        if (PresetManager::nameTaken (n))                 { saveError = "\"" + n + "\" is a factory preset - pick another name"; repaint(); return; }
        if (! PresetManager::save (proc.apvts, n, a))     { saveError = "couldn't write to Documents / Soundkiller / PARTIKL"; repaint(); return; }
        PresetManager::setLastAuthor (a);
        proc.setPresetName (n);
        proc.setPresetAuthor (a);
        changed();
        host.close();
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
    juce::String current, saveError;
    juce::TextEditor nameBox, authorBox;
    ClickArea saveBtn, folderBtn;
    int hover = -1, scroll = 0;
    static constexpr int w = 300, headerH = 32, rowH = 22, visibleRows = 11, footerH = 84;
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
        if (h == 10) aboutCb(); else { PresetManager::ensureFolders(); PresetManager::root().revealToUser(); }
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
    explicit AboutPanel (PopupHost& h) : host (h), modified (License::looksModified())
    {
        // genuine copies get the tutorial, modified ones the channel
        const juce::String text (modified ? "VISIT MY YOUTUBE CHANNEL" : "WATCH THE PARTIKL TUTORIAL");
        const juce::String url (modified ? LicenseConfig::channelUrl : LicenseConfig::tutorialUrl);
        videoLink.painter = [text] (juce::Graphics& g, juce::Rectangle<float> b, bool hov)
        {
            g.setColour (juce::Colours::white.withAlpha (hov ? 0.12f : 0.05f));
            g.fillRoundedRectangle (b.reduced (0.5f), Theme::rCtl);
            g.setColour (Theme::specMid.withAlpha (hov ? 1.0f : 0.6f));
            g.drawRoundedRectangle (b.reduced (0.5f), Theme::rCtl, 1.0f);
            juce::Path play; const float cy = b.getCentreY(), px = b.getX() + 16.0f;
            play.addTriangle (px, cy - 4.5f, px, cy + 4.5f, px + 7.5f, cy);
            g.setColour (hov ? juce::Colours::white : Theme::specMid.brighter (0.3f));
            g.fillPath (play);
            g.setColour (hov ? juce::Colours::white : Theme::text);
            Theme::drawSpaced (g, text, b.withTrimmedLeft (18.0f), juce::Justification::centred, 1.4f, Theme::font (9.0f, true));
        };
        videoLink.onClick = [url] { juce::URL (url).launchInDefaultBrowser(); };
        addAndMakeVisible (videoLink);
        setSize (380 + 2 * PanelUI::M, 364 + 2 * PanelUI::M);
    }

    void resized() override { videoLink.setBounds (getWidth() / 2 - 115, PanelUI::M + 248, 230, 26); }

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
        const auto lic = License::current();
        const bool licensed = lic.key.isNotEmpty() && ! modified;
        g.setColour (licensed ? Theme::specHigh.withAlpha (0.85f) : Theme::warn);
        g.setFont (Theme::font (11.0f, true));
        g.drawText (licensed ? "Licensed to " + (lic.email.isNotEmpty() ? lic.email : String ("this computer"))
                                         : String (modified ? "Unofficial copy" : "Not activated"),
                    Rectangle<float> (r.getX(), r.getY() + 224.0f, r.getWidth(), 16.0f), Justification::centred);

        g.setColour (Theme::faint);
        g.setFont (Theme::font (10.0f));
        g.drawText (CharPointer_UTF8 ("\xc2\xa9 2026 Rafael Olivencia (Soundkiller). All rights reserved."),
                    Rectangle<float> (r.getX(), r.getBottom() - 78.0f, r.getWidth(), 14.0f), Justification::centred);
        g.drawText (String (CharPointer_UTF8 ("VST3  \xc2\xb7  JUCE ")) + SystemStats::getJUCEVersion().fromFirstOccurrenceOf ("JUCE v", false, false),
                    Rectangle<float> (r.getX(), r.getBottom() - 64.0f, r.getWidth(), 14.0f), Justification::centred);
        g.drawText ("Poppins typeface by The Poppins Project Authors, SIL Open Font License 1.1",
                    Rectangle<float> (r.getX(), r.getBottom() - 50.0f, r.getWidth(), 14.0f), Justification::centred);
        g.drawText ("VST is a registered trademark of Steinberg Media Technologies GmbH",
                    Rectangle<float> (r.getX(), r.getBottom() - 36.0f, r.getWidth(), 14.0f), Justification::centred);
        g.setColour (Theme::faint.withAlpha (0.8f));
        g.setFont (Theme::font (9.0f));
        g.drawText ("click anywhere to close", Rectangle<float> (r.getX(), r.getBottom() - 20.0f, r.getWidth(), 12.0f), Justification::centred);
    }

    void mouseDown (const juce::MouseEvent&) override { host.close(); }

private:
    PopupHost& host;
    const bool modified;
    ClickArea videoLink;
};
