// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"
#include "Controls.h"
#include "Popups.h"          // PanelUI
#include "../License/License.h"

//==============================================================================
// Shown once per DAW session in copies that were modified to run without a licence (see License::looksModified).
// It is only a message: PARTIKL sounds and works exactly the same, and one click closes it.
class PirateNotice : public juce::Component
{
public:
    std::function<void()> onClose;

    PirateNotice()
    {
        channelBtn.painter = [] (juce::Graphics& g, juce::Rectangle<float> r, bool h)
        {
            r = r.reduced (1.0f);
            PanelUI::pill (g, r, h ? Theme::specMid.brighter (0.15f) : Theme::specMid);
            g.setColour (juce::Colours::white);
            juce::Path play; const float cy = r.getCentreY(), px = r.getX() + 18.0f;
            play.addTriangle (px, cy - 5.0f, px, cy + 5.0f, px + 8.5f, cy);
            g.fillPath (play);
            Theme::drawSpaced (g, "VISIT MY YOUTUBE CHANNEL", r.withTrimmedLeft (20.0f), juce::Justification::centred, 1.6f, Theme::font (10.0f, true));
        };
        channelBtn.onClick = [this] { juce::URL (LicenseConfig::channelUrl).launchInDefaultBrowser(); close(); };
        continueBtn.painter = [] (juce::Graphics& g, juce::Rectangle<float> r, bool h)
        {
            r = r.reduced (1.0f);
            g.setColour (juce::Colours::white.withAlpha (h ? 0.10f : 0.05f));
            g.fillRoundedRectangle (r, Theme::rCtl);
            g.setColour (juce::Colours::white.withAlpha (0.10f));
            g.drawRoundedRectangle (r, Theme::rCtl, 1.0f);
            g.setColour (h ? Theme::text : Theme::dim);
            Theme::drawSpaced (g, "CONTINUE", r, juce::Justification::centred, 1.6f, Theme::font (10.0f, true));
        };
        continueBtn.onClick = [this] { close(); };
        addAndMakeVisible (channelBtn);
        addAndMakeVisible (continueBtn);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        g.fillAll (Theme::carbon.withAlpha (0.88f));
        PanelUI::background (g, card.toFloat());

        const auto& lg = Theme::logo();
        const float sc = g.getInternalContext().getPhysicalPixelScaleFactor();
        g.setOpacity (1.0f);
        constexpr float subCentre = (181.0f + 809.0f) * 0.5f / 1200.0f;     // see AboutPanel
        g.drawImage (Theme::smoothScaled (lg, roundToInt ((float) logoR.getWidth() * sc), roundToInt ((float) logoR.getHeight() * sc)),
                     logoR.toFloat().withX ((float) card.getCentreX() - (float) logoR.getWidth() * subCentre));

        g.setColour (Theme::text);
        Theme::drawSpaced (g, "LOOKS LIKE THIS IS A PIRATED COPY", titleR.toFloat(), Justification::centred, 2.2f, Theme::font (10.5f, true));
        g.setColour (Theme::dim);
        g.setFont (Theme::font (11.5f));
        g.drawFittedText ("No hard feelings! You can keep using it, just at your own risk: someone modified this copy, "
                          "so I can't vouch for it or keep it up to date.", riskR, Justification::centred, 3, 1.0f);
        g.setColour (Theme::text);
        g.drawFittedText ("I'm Soundkiller, the one person behind PARTIKL. If you like it, the best free way to support me "
                          "is my YouTube channel: sound design, heavy bass and tutorials.", supportR, Justification::centred, 3, 1.0f);
    }

    void resized() override
    {
        const auto& lg = Theme::logo();
        const int lw = 220, lh = lg.isValid() ? juce::roundToInt ((float) lw * (float) lg.getHeight() / (float) lg.getWidth()) : 70;
        const int cw = 450, ch = 18 + lh + 14 + 16 + 12 + 36 + 10 + 36 + 18 + 34 + 20;
        card = juce::Rectangle<int> (cw, ch).withCentre (getLocalBounds().getCentre());
        int y = card.getY() + 18;
        logoR    = { card.getX(), y, lw, lh };                  y += lh + 14;
        titleR   = { card.getX(), y, cw, 16 };                  y += 16 + 12;
        riskR    = { card.getX() + 36, y, cw - 72, 36 };        y += 36 + 10;
        supportR = { card.getX() + 36, y, cw - 72, 36 };        y += 36 + 18;
        channelBtn.setBounds  (card.getCentreX() - 185, y, 250, 34);
        continueBtn.setBounds (card.getCentreX() + 75, y, 110, 34);
    }

    void mouseDown (const juce::MouseEvent&) override {}      // clicks don't reach the controls underneath

private:
    void close() { if (auto cb = onClose) cb(); }

    ClickArea channelBtn, continueBtn;
    juce::Rectangle<int> card, logoR, titleR, riskR, supportR;
};
