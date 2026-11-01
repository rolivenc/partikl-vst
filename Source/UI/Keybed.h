// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Theme.h"
#include "../HarmonicTuning.h"

// One-octave piano keyboard. Click a key to choose the root; the chord tones light up.
class Keybed : public juce::Component, private juce::Timer
{
public:
    Keybed (juce::RangedAudioParameter& keyParam, juce::RangedAudioParameter& chordParam)
        : key (keyParam), chord (chordParam),
          attachment (keyParam, [this] (float) { repaint(); })
    {
        attachment.sendInitialUpdate();
        startTimerHz (20);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        ht::TuningSettings ts;
        ts.root = idx (key);
        ts.chord = idx (chord);
        ts.rebuild();

        static const int whiteNotes[7] = { 0, 2, 4, 5, 7, 9, 11 };
        static const int blackNotes[5] = { 1, 3, 6, 8, 10 };
        static const float blackPos[5] = { 1, 2, 4, 5, 6 };

        const float ww = (float) getWidth() / 7.0f;
        const float bh = (float) getHeight() * 0.60f;
        const float bw = ww * 0.60f;

        g.setColour (Colour (0xff050506));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);

        for (int i = 0; i < 7; ++i)
        {
            const int pc = whiteNotes[i];
            auto r = Rectangle<float> (ww * (float) i, 0.0f, ww, (float) getHeight()).reduced (1.5f, 2.0f);
            const bool isRoot = pc == ts.root, inChord = ts.isChordPitchClass (pc);
            if (isRoot || inChord)
            {
                const auto c = isRoot ? Theme::specLow : Theme::specHigh;
                g.setColour (c.withAlpha (isRoot ? 0.30f : 0.16f));
                g.fillRoundedRectangle (r.expanded (3.0f), 7.0f);
                g.setGradientFill (ColourGradient (c.brighter (0.1f), r.getX(), r.getY(), c.darker (0.55f), r.getX(), r.getBottom(), false));
            }
            else
                g.setGradientFill (ColourGradient (Colour (0xffd6d8dd), r.getX(), r.getY(), Colour (0xff8e919a), r.getX(), r.getBottom(), false));
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour ((isRoot || inChord) ? Colours::white : Colour (0xff3a3d45));
            g.setFont (Theme::font (10.5f, true));
            g.drawText (ht::noteNames[pc], r.withTrimmedBottom (5.0f), Justification::centredBottom);
        }
        for (int i = 0; i < 5; ++i)
        {
            const int pc = blackNotes[i];
            auto r = Rectangle<float> (ww * blackPos[i] - bw * 0.5f, 0.0f, bw, bh);
            const bool isRoot = pc == ts.root, inChord = ts.isChordPitchClass (pc);
            if (isRoot || inChord)
            {
                const auto c = isRoot ? Theme::specLow : Theme::specHigh;
                g.setColour (c.withAlpha (isRoot ? 0.35f : 0.18f));
                g.fillRoundedRectangle (r.expanded (3.0f), 6.0f);
                g.setGradientFill (ColourGradient (c, r.getX(), r.getY(), c.darker (0.7f), r.getX(), r.getBottom(), false));
            }
            else
                g.setGradientFill (ColourGradient (Colour (0xff2a2b30), r.getX(), r.getY(), Colour (0xff090909), r.getX(), r.getBottom(), false));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (Colours::white.withAlpha (0.10f));
            g.drawRoundedRectangle (r, 3.0f, 0.8f);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int pc = noteAt (e.position);
        if (pc >= 0)
            attachment.setValueAsCompleteGesture ((float) pc);
    }

private:
    static int idx (juce::RangedAudioParameter& p) { return juce::roundToInt (p.convertFrom0to1 (p.getValue())); }

    int noteAt (juce::Point<float> p) const
    {
        static const int whiteNotes[7] = { 0, 2, 4, 5, 7, 9, 11 };
        static const int blackNotes[5] = { 1, 3, 6, 8, 10 };
        static const float blackPos[5] = { 1, 2, 4, 5, 6 };
        const float ww = (float) getWidth() / 7.0f, bh = (float) getHeight() * 0.62f, bw = ww * 0.62f;
        if (p.y <= bh)
            for (int i = 0; i < 5; ++i)
                if (juce::Rectangle<float> (ww * blackPos[i] - bw * 0.5f, 0.0f, bw, bh).contains (p))
                    return blackNotes[i];
        const int w = juce::jlimit (0, 6, (int) (p.x / ww));
        return whiteNotes[w];
    }

    void timerCallback() override
    {
        const int sig = idx (key) * 4 + idx (chord);
        if (sig != lastSig) { lastSig = sig; repaint(); }
    }

    juce::RangedAudioParameter& key;
    juce::RangedAudioParameter& chord;
    juce::ParameterAttachment attachment;
    int lastSig = -1;
};
