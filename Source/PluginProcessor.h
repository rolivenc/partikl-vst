// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "SpectralEngine.h"
#include "StereoDelay.h"
#include "ZeroLatencyPath.h"

namespace ParamID
{
    inline constexpr const char* depth      = "depth";
    inline constexpr const char* range      = "range";
    inline constexpr const char* focus      = "focus";
    inline constexpr const char* spread     = "spread";
    inline constexpr const char* envelope   = "env";
    inline constexpr const char* tone       = "tone";
    inline constexpr const char* ring       = "ring";
    inline constexpr const char* grain      = "grain";
    inline constexpr const char* grainSize  = "grainsize";
    inline constexpr const char* grainDens  = "graindens";
    inline constexpr const char* grainPitch = "grainpitch";
    inline constexpr const char* key        = "key";
    inline constexpr const char* chord      = "chord";
    inline constexpr const char* custom     = "custom";      // custom chord on/off
    inline constexpr const char* customNotes= "customnotes"; // 12-bit pitch-class mask, bit 0 = C
    inline constexpr const char* window     = "window";
    inline constexpr const char* quality    = "quality";   // 0 = Zero Latency, 1 = High Quality
    inline constexpr const char* lowCut     = "lowcut";
    inline constexpr const char* highCut    = "highcut";
    inline constexpr const char* mix        = "mix";
    inline constexpr const char* output     = "output";
    inline constexpr const char* dTime      = "dtime";
    inline constexpr const char* dSync      = "dsync";
    inline constexpr const char* dDiv       = "ddiv";
    inline constexpr const char* dFeedback  = "dfb";
    inline constexpr const char* dTone      = "dtone";
    inline constexpr const char* dWidth     = "dwidth";
    inline constexpr const char* dMix       = "dmix";
    inline constexpr const char* dFeed      = "dfeed";
}

inline const char* const delayDivNames[] = { "1/32", "1/16T", "1/16", "1/8T", "1/16.", "1/8", "1/4T", "1/8.", "1/4", "1/2T", "1/4.", "1/2", "1/1" };
inline constexpr float   delayDivBeats[] = { 0.125f, 1.0f / 6.0f, 0.25f, 1.0f / 3.0f, 0.375f, 0.5f, 2.0f / 3.0f, 0.75f, 1.0f, 4.0f / 3.0f, 1.5f, 2.0f, 4.0f };
inline constexpr int     numDelayDivs = 13;

class PartiklAudioProcessor : public juce::AudioProcessor,
                                    private juce::AsyncUpdater
{
public:
    PartiklAudioProcessor();
    ~PartiklAudioProcessor() override { cancelPendingUpdate(); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    using AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;

    // GUI-only settings kept in the saved state (not automatable)
    juce::String getPresetName() const        { return apvts.state.getProperty ("preset", "Init").toString(); }
    void setPresetName (const juce::String& n) { apvts.state.setProperty ("preset", n, nullptr); }
    juce::String getPresetAuthor() const        { return apvts.state.getProperty ("presetAuthor", "").toString(); }
    void setPresetAuthor (const juce::String& a) { apvts.state.setProperty ("presetAuthor", a, nullptr); }
    float getUiScale() const                  { return juce::jlimit (0.6f, 2.0f, (float) (double) apvts.state.getProperty ("uiScale", 1.0)); }
    void setUiScale (float s)                 { apvts.state.setProperty ("uiScale", (double) s, nullptr); }
    bool getAdvancedOpen() const              { return (bool) apvts.state.getProperty ("advOpen", false); }
    void setAdvancedOpen (bool b)             { apvts.state.setProperty ("advOpen", b, nullptr); }

    // Visual data comes from channel 0's engine
    const SpectralEngine& getVisualEngine() const noexcept { return engines[0]; }

    // the spectrum data is only worth calculating while somebody can see it
    void setEditorOpen (bool open) noexcept { engines[0].setPublishVisualData (open); }

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static constexpr int stateVersion = 2;     // 2 = inverted Focus + regrouped chord table
    static void migrateState (juce::ValueTree& state);

private:
    void handleAsyncUpdate() override;
    EngineParams readParams() const;

    std::array<SpectralEngine, 2> engines;
    StereoDelay delay;
    std::array<ZeroLatencyDuck, 2> duck;
    juce::SmoothedValue<float> duckGain;
    int reportedLatency() const noexcept;
    bool delayWasOn = false, lastZl = true;
    double bpm = 120.0;
    juce::SmoothedValue<float> outGain, mixAmt, echoAmt, feedAmt;    // smoothed, so automating them never clicks

    // the last inputs, so a bypassed plugin still plays with the latency the host was told about (Hi-Quality mode)
    static constexpr int historySize = 2 * SpectralEngine::maxSize;   // power of two, longer than the largest latency
    std::array<std::array<float, (size_t) historySize>, 2> history {};
    int historyPos = 0;
    void rememberInput (const juce::AudioBuffer<float>&) noexcept;

    std::atomic<float> *pDepth, *pRange, *pFocus, *pSpread, *pEnv, *pTone, *pRing, *pGrain, *pGrainSize, *pGrainDens, *pGrainPitch,
                       *pKey, *pChord, *pCustom, *pCustomNotes, *pWindow, *pQuality, *pLow, *pHigh, *pMix, *pOut,
                       *pDTime, *pDSync, *pDDiv, *pDFb, *pDTone, *pDWidth, *pDMix, *pDFeed;
    std::atomic<int> eventFlags { 0 };           // set on the audio thread, written to the log from handleAsyncUpdate
    int blocksWithoutLicence = 0;
    int silentIn = 0, stuckOut = 0;              // DC watchdog counters (audio thread)
    float prevOutL = 0.0f;
    std::atomic<float> dbgEngine { 0.0f }, dbgDuck { 0.0f }, dbgDuckGain { 0.0f }, dbgDelay { 0.0f }, dbgOut { 0.0f };   // snapshot taken when the watchdog fires
    static void logEvent (const juce::String& text);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PartiklAudioProcessor)
};
