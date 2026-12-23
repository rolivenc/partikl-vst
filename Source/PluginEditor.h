// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include "PluginProcessor.h"
#include "PresetManager.h"
#include "UI/Theme.h"
#include "UI/Controls.h"
#include "UI/ParamWatch.h"
#include "UI/Popups.h"
#include "UI/KeyChordDock.h"
#include "UI/Visuals.h"
#include "UI/SpectrumView.h"
#include "UI/ActivationOverlay.h"
#include "UI/PirateNotice.h"

//==============================================================================
// All GUI lives in this fixed-width (720 px) layer; the editor scales it with a transform for the size menu.
// The ADVANCED drawer makes it taller (instead of covering the main controls).
class EditorContent : public juce::Component, private juce::Timer
{
public:
    static constexpr int W = 720, Hclosed = 406, Hopen = 580;

    explicit EditorContent (PartiklAudioProcessor&);
    ~EditorContent() override { setLookAndFeel (nullptr); }

    std::function<void (float)> onScale;
    std::function<void()> onSizeChanged;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent& e) override { updateHint (e.eventComponent); }
    void mouseExit (const juce::MouseEvent&) override    { setHint ({}); }
    void setAdvancedOpen (bool open);

   #ifdef HT_TESTING
    void debugOpen (int which);
    juce::Component& debugView() { return view; }
    void debugHint (const juce::String& s) { setHint (s); }
    void debugKnobStates();        // marks one knob selected and one "automated by the DAW" for screenshots
   #endif

private:
    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
        juce::String caption;
        juce::Colour colour;
        int size = 52;                      // diameter of the arc
        bool secondary = false, advanced = false, dynamicCaption = false;
        int cx = 0, valueY = 0;
        float lastAuto = 0.0f;
        bool lastDim = false, lastSel = false;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        std::unique_ptr<ParamWatch> watch;
        juce::Rectangle<int> valueRect() const   { return { cx - 32, valueY, 64, 15 }; }
        juce::Rectangle<int> captionRect() const { return { cx - 40, valueY + 15, 80, 13 }; }
    };

    void addKnob (Knob&, const juce::String& caption, const char* paramId, juce::Colour colour, int size, bool secondary, bool advanced, const juce::String& hint);
    void place (Knob&, int cx, int cy, int valueY);
    void renderStatic (juce::Graphics&);
    void renderAdvancedPanel (juce::Graphics&);
    void ensureBackground (float scale);
    void updateHint (juce::Component*);
    void setHint (const juce::String&);
    void refreshLabels();
    void updateSyncVisibility();
    void updateKnobStates();
    void updateAdvancedVisibility();
    void stepPreset (int dir);
    void openPopup (std::unique_ptr<juce::Component> panel, juce::Rectangle<int> anchor);
    void timerCallback() override;
    int  footerY() const { return getHeight() - 26; }
    bool zeroLatencyMode() const;

    // MUST stay the first member: keeps the shared typefaces / images alive for every child below (see Theme::Assets)
    juce::SharedResourcePointer<Theme::Assets> themeAssets;

    PartiklAudioProcessor& proc;
    TunerLookAndFeel laf;

    SpectrumView view;
    TuneViz tuneViz;
    FollowViz followViz;

    Knob range, depth, focus, spread, envelope, tone,                       // main: TUNE and FOLLOW
         ring, shimmer, dLevel, mix, output,                                // main: texture + output
         grainSize, grainDens,                                              // advanced: shimmer
         dTime, dRate, dFeedback, dFilter, dWidth, dFeed;                   // advanced: echo
    std::vector<Knob*> knobs;
    Knob* selected = nullptr;
    Knob* testAuto = nullptr;
    juce::uint32 selectedAt = 0;
    int tickCount = 0;

    Segmented qualitySeg, windowSeg, pitchSeg;
    SelectorButton keyBtn, presetBtn;          // keyBtn = combined KEY / CHORD menu
    juce::TextButton prevPreset { "<" }, nextPreset { ">" };
    ClickArea logoBtn, menuBtn, advBtn;
    juce::ToggleButton syncToggle { "SYNC" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> syncAttachment;

    PopupHost host;
    KeyChordDock dock;                          // KEY / CHORD, docked over the texture strip
    void showPirateNoticeIfNeeded();
    std::unique_ptr<PirateNotice> pirateNotice;      // friendly, once per DAW session, modified copies only
    std::unique_ptr<ActivationOverlay> activation;   // covers everything until the licence is activated

    juce::Image bg, advBg;
    float bgScale = 0.0f;
    float advAmt = 0.0f;                    // 0..1 fade of the advanced drawer contents
    bool advOpen = false;
    juce::String hintText, modeTitle, modeLine, latencyText;
    bool lastSync = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EditorContent)
};

//==============================================================================
class PartiklAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit PartiklAudioProcessorEditor (PartiklAudioProcessor&);
    ~PartiklAudioProcessorEditor() override { proc.setEditorOpen (false); }
    void resized() override {}
   #ifdef HT_TESTING
    EditorContent& debugContent() { return content; }
   #endif

private:
    void applyScale (float s);
    PartiklAudioProcessor& proc;
    EditorContent content;
    float scale = 1.0f;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PartiklAudioProcessorEditor)
};
