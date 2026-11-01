// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"
#include "Controls.h"
#include "Popups.h"          // PanelUI
#include "../License/License.h"

//==============================================================================
// Runs the (blocking) Gumroad activation off the message thread. Destroying it cancels a request in flight.
class ActivationJob : private juce::Thread
{
public:
    ActivationJob (juce::String k, std::function<void (License::Outcome)> cb)
        : juce::Thread ("PARTIKL activation"), key (std::move (k)), done (std::move (cb))
    {
        startThread();
    }

    ~ActivationJob() override
    {
        signalThreadShouldExit();
        {
            const juce::ScopedLock sl (streamLock);
            if (stream != nullptr) stream->cancel();
        }
        stopThread (6000);
    }

private:
    void run() override
    {
        auto out = License::activate (key, [this] { return threadShouldExit(); },
                                      [this] (juce::WebInputStream* s) { const juce::ScopedLock sl (streamLock); stream = s; });
        if (threadShouldExit()) return;
        juce::MessageManager::callAsync ([cb = done, out] { cb (out); });
    }

    juce::String key;
    std::function<void (License::Outcome)> done;
    juce::CriticalSection streamLock;
    juce::WebInputStream* stream = nullptr;
};

//==============================================================================
// Covers the whole editor until PARTIKL is activated. Audio passes through untouched meanwhile (see processBlock).
class ActivationOverlay : public juce::Component
{
public:
    std::function<void()> onActivated;

    ActivationOverlay()
    {
        keyField.setJustification (juce::Justification::centred);
        keyField.setFont (Theme::font (14.0f, Theme::medium));
        keyField.setTextToShowWhenEmpty ("XXXXXXXX-XXXXXXXX-XXXXXXXX-XXXXXXXX", Theme::faint);
        keyField.setInputRestrictions (80);
        keyField.setSelectAllWhenFocused (true);
        keyField.onReturnKey = [this] { start(); };
        keyField.onTextChange = [this] { if (! busy && statusIsError) setStatus ({}, false); };
        addAndMakeVisible (keyField);

        pasteBtn.painter    = [this] (juce::Graphics& g, juce::Rectangle<float> r, bool h) { drawButton (g, r, "PASTE", h, false); };
        pasteBtn.onClick    = [this] { if (! busy) keyField.setText (juce::SystemClipboard::getTextFromClipboard().trim(), true); };
        activateBtn.painter = [this] (juce::Graphics& g, juce::Rectangle<float> r, bool h) { drawButton (g, r, busy ? "ACTIVATING..." : "ACTIVATE", h, true); };
        activateBtn.onClick = [this] { start(); };
        addAndMakeVisible (pasteBtn);
        addAndMakeVisible (activateBtn);

        const auto link = [this] (ClickArea& c, const juce::String& text, const char* url)
        {
            c.painter = [text] (juce::Graphics& g, juce::Rectangle<float> r, bool h)
            {
                g.setColour (h ? Theme::text : Theme::dim);
                Theme::drawSpaced (g, text, r, juce::Justification::centred, 1.4f, Theme::font (9.0f, true));
                if (h) { g.setColour (Theme::specMid); g.fillRect (r.getCentreX() - 22.0f, r.getBottom() - 2.0f, 44.0f, 1.0f); }
            };
            const juce::String u (url);
            c.onClick = [u] { juce::URL (u).launchInDefaultBrowser(); };
            c.setVisible (u.isNotEmpty());
            addChildComponent (c);
        };
        link (buyLink, "BUY PARTIKL", LicenseConfig::storeUrl);
        link (findLink, "FIND MY KEY", LicenseConfig::libraryUrl);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        g.fillAll (Theme::carbon.withAlpha (0.90f));
        PanelUI::background (g, card.toFloat());

        const auto& lg = Theme::logo();
        const float sc = g.getInternalContext().getPhysicalPixelScaleFactor();
        g.setOpacity (1.0f);
        constexpr float subCentre = (181.0f + 809.0f) * 0.5f / 1200.0f;     // see AboutPanel
        g.drawImage (Theme::smoothScaled (lg, roundToInt ((float) logoR.getWidth() * sc), roundToInt ((float) logoR.getHeight() * sc)),
                     logoR.toFloat().withX ((float) card.getCentreX() - (float) logoR.getWidth() * subCentre));

        g.setGradientFill (ColourGradient (Theme::specLow, (float) card.getX() + 60, 0, Theme::specHigh, (float) card.getRight() - 60, 0, false));
        g.fillRoundedRectangle ((float) card.getCentreX() - 40.0f, (float) lineY, 80.0f, 2.0f, 1.0f);

        g.setColour (Theme::text);
        Theme::drawSpaced (g, "ACTIVATE YOUR LICENSE", titleR.toFloat(), Justification::centred, 2.4f, Theme::font (10.5f, true));
        g.setColour (Theme::dim);
        g.setFont (Theme::font (11.0f));
        g.drawFittedText ("Paste the license key from your Gumroad receipt. Activation happens once, online - "
                          "after that PARTIKL works offline on this computer.", bodyR, Justification::centred, 2);

        if (status.isNotEmpty())
        {
            g.setColour (statusIsError ? Theme::warn : Theme::specHigh);
            g.setFont (Theme::font (11.5f, true));
            g.drawFittedText (status, statusR, Justification::centred, 2);
        }

        g.setColour (Theme::faint);
        g.setFont (Theme::font (9.5f));
        g.drawText ("One key activates up to " + String (LicenseConfig::maxComputers) + " computers.  Until then, audio passes through untouched.",
                    noteR, Justification::centred);
    }

    void resized() override
    {
        const auto& lg = Theme::logo();
        const int lw = 220, lh = lg.isValid() ? juce::roundToInt ((float) lw * (float) lg.getHeight() / (float) lg.getWidth()) : 70;
        const int cw = 440, ch = 16 + lh + 10 + 2 + 14 + 16 + 8 + 32 + 12 + 34 + 12 + 30 + 8 + 30 + 8 + 16 + 14 + 12;
        card = juce::Rectangle<int> (cw, ch).withCentre (getLocalBounds().getCentre());
        int y = card.getY() + 16;
        logoR  = { card.getX(), y, lw, lh };                       y += lh + 10;
        lineY  = y;                                                y += 2 + 14;
        titleR = { card.getX(), y, cw, 16 };                       y += 16 + 8;
        bodyR  = { card.getX() + 40, y, cw - 80, 32 };             y += 32 + 12;
        keyField.setBounds (card.getCentreX() - 180, y, 360, 34);  y += 34 + 12;
        pasteBtn.setBounds (card.getCentreX() - 128, y, 92, 30);
        activateBtn.setBounds (card.getCentreX() - 28, y, 156, 30); y += 30 + 8;
        statusR = { card.getX() + 24, y, cw - 48, 30 };            y += 30 + 8;
        buyLink.setBounds (card.getCentreX() - 130, y, 120, 16);
        findLink.setBounds (card.getCentreX() + 10, y, 120, 16);
        if (! buyLink.isVisible()) findLink.setBounds (card.getCentreX() - 60, y, 120, 16);
        y += 16;
        noteR = { card.getX(), y, cw, 14 };
    }

    void visibilityChanged() override
    {
        if (isShowing())
            juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<juce::Component> (&keyField)]
                                             { if (sp != nullptr && sp->isShowing()) sp->grabKeyboardFocus(); });
    }

    void mouseDown (const juce::MouseEvent&) override {}      // swallow clicks so nothing underneath reacts

private:
    void drawButton (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text, bool hover, bool primary)
    {
        r = r.reduced (1.0f);
        if (primary) PanelUI::pill (g, r, busy ? Theme::faint : (hover ? Theme::specMid.brighter (0.15f) : Theme::specMid));
        else
        {
            g.setColour (juce::Colours::white.withAlpha (hover ? 0.10f : 0.05f));
            g.fillRoundedRectangle (r, Theme::rCtl);
            g.setColour (juce::Colours::white.withAlpha (0.10f));
            g.drawRoundedRectangle (r, Theme::rCtl, 1.0f);
        }
        g.setColour (primary ? juce::Colours::white : (hover ? Theme::text : Theme::dim));
        Theme::drawSpaced (g, text, r, juce::Justification::centred, 1.8f, Theme::font (10.0f, true));
    }

    void setStatus (const juce::String& s, bool isError)
    {
        status = s;
        statusIsError = isError;
        repaint();
    }

    void start()
    {
        if (busy) return;
        const auto key = keyField.getText();
        if (LicenseCore::normaliseKey (key).isEmpty()) { setStatus ("Enter your license key first.", true); return; }
        busy = true;
        keyField.setReadOnly (true);
        setStatus ("Contacting Gumroad...", false);
        activateBtn.repaint(); pasteBtn.repaint();

        job = std::make_unique<ActivationJob> (key, [sp = juce::Component::SafePointer<ActivationOverlay> (this)] (License::Outcome out)
        {
            if (sp != nullptr) sp->finished (out);
        });
    }

    void finished (const License::Outcome& out)
    {
        busy = false;
        keyField.setReadOnly (out.ok);
        setStatus (out.message, ! out.ok);
        activateBtn.repaint(); pasteBtn.repaint();
        if (out.ok && onActivated)
        {
            auto cb = onActivated;
            juce::Timer::callAfterDelay (1200, [sp = juce::Component::SafePointer<ActivationOverlay> (this), cb]
                                               { if (sp != nullptr) cb(); });
        }
    }

    juce::TextEditor keyField;
    ClickArea pasteBtn, activateBtn, buyLink, findLink;
    std::unique_ptr<ActivationJob> job;
    juce::Rectangle<int> card, logoR, titleR, bodyR, statusR, noteR;
    int lineY = 0;
    juce::String status;
    bool statusIsError = false, busy = false;
};
