// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "UI/ParamWatch.h"
#include "License/License.h"

using namespace juce;

static StringArray chordNames()
{
    StringArray a;
    for (int i = 0; i < ht::numChords; ++i) a.add (ht::chordTable[i].name);
    return a;
}

AudioProcessorValueTreeState::ParameterLayout PartiklAudioProcessor::createLayout()
{
    std::vector<std::unique_ptr<RangedAudioParameter>> p;
    const auto pct = [] (float v, int) { return String (juce::roundToInt (v)) + " %"; };
    const auto hz  = [] (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, 2) + " kHz" : String (juce::roundToInt (v)) + " Hz"; };
    const auto pctParam = [&] (const char* id, const char* name, float def)
    {
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (0.0f, 100.0f, 0.1f), def,
                     AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
    };

    // --- tuning ---
    pctParam (ParamID::depth, "Depth", 60.0f);
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::range, 1 }, "Range",
                 NormalisableRange<float> (25.0f, 600.0f, 1.0f, 0.6f), 600.0f,
                 AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return v >= 599.0f ? String ("Full") : String (juce::roundToInt (v)) + " ct"; })));
    pctParam (ParamID::focus, "Focus", 100.0f);      // 100% = tune every bin, lower = only the strong tonal peaks
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::spread, 1 }, "Spread",
                 NormalisableRange<float> (0.0f, 100.0f, 0.1f, 0.7f), 20.0f,
                 AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (juce::roundToInt (v)) + " ct"; })));
    pctParam (ParamID::envelope, "Envelope", 50.0f);
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::tone, 1 }, "Tone",
                 NormalisableRange<float> (-6.0f, 6.0f, 0.1f), -1.5f,
                 AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB/o"; })));
    pctParam (ParamID::ring, "Ring", 0.0f);

    // --- shimmer (partial grains) ---
    pctParam (ParamID::grain, "Shimmer", 0.0f);
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::grainSize, 1 }, "Grain Size",
                 NormalisableRange<float> (10.0f, 600.0f, 1.0f, 0.5f), 120.0f,
                 AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (juce::roundToInt (v)) + " ms"; })));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::grainDens, 1 }, "Grain Density",
                 NormalisableRange<float> (1.0f, 120.0f, 0.1f, 0.5f), 24.0f,
                 AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (juce::roundToInt (v)) + " /s"; })));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::grainPitch, 1 }, "Grain Pitch",
                 StringArray { "Same", "Oct Up", "Oct +/-", "Climb", "Shimmer" }, 4));

    // --- key / chord / window / band ---
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::key, 1 }, "Key",
                 StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 0));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::chord, 1 }, "Chord", chordNames(), ht::chordChromatic));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { ParamID::custom, 1 }, "Custom Chord", false));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { ParamID::customNotes, 1 }, "Custom Notes", 1, 4095, (int) ht::bits (0, 4, 7),
                 AudioParameterIntAttributes().withAutomatable (false)));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::window, 1 }, "Window", StringArray { "512", "1024", "2048", "4096" }, 1));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::quality, 2 }, "Quality",
                 StringArray { "Zero Latency", "High Quality" }, 0));

    NormalisableRange<float> freqRange (20.0f, 20000.0f, 1.0f);
    freqRange.setSkewForCentre (1000.0f);
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::lowCut, 1 }, "Low Cut", freqRange, 80.0f,
                 AudioParameterFloatAttributes().withStringFromValueFunction (hz)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::highCut, 1 }, "High Cut", freqRange, 12000.0f,
                 AudioParameterFloatAttributes().withStringFromValueFunction (hz)));

    // --- output ---
    pctParam (ParamID::mix, "Mix", 100.0f);
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::output, 1 }, "Output",
                 NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
                 AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB"; })));

    // --- delay (linked to the shimmer grains) ---
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::dTime, 2 }, "Delay Time",
                 NormalisableRange<float> (10.0f, 1500.0f, 1.0f, 0.45f), 375.0f,
                 AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (juce::roundToInt (v)) + " ms"; })));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { ParamID::dSync, 2 }, "Delay Sync", false));
    {
        StringArray divs; for (int i = 0; i < numDelayDivs; ++i) divs.add (delayDivNames[i]);
        p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::dDiv, 2 }, "Delay Rate", divs, 7));
    }
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::dFeedback, 2 }, "Delay Feedback",
                 NormalisableRange<float> (0.0f, 95.0f, 0.1f), 40.0f, AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::dTone, 2 }, "Delay Tone",
                 NormalisableRange<float> (-100.0f, 100.0f, 0.1f), -30.0f,
                 AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return v < -2.0f ? "LP " + String (juce::roundToInt (-v)) : v > 2.0f ? "HP " + String (juce::roundToInt (v)) : String ("Flat"); })));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::dWidth, 2 }, "Delay Width",
                 NormalisableRange<float> (0.0f, 100.0f, 0.1f), 50.0f, AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::dMix, 2 }, "Delay Mix",
                 NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::dFeed, 2 }, "Delay Feed",
                 NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, AudioParameterFloatAttributes().withStringFromValueFunction (pct)));

    return { p.begin(), p.end() };
}

PartiklAudioProcessor::PartiklAudioProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  AudioChannelSet::stereo(), true)
                        .withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    const auto raw = [this] (const char* id) { return apvts.getRawParameterValue (id); };
    pDepth = raw (ParamID::depth);  pRange = raw (ParamID::range);  pFocus = raw (ParamID::focus);  pSpread = raw (ParamID::spread);
    pEnv = raw (ParamID::envelope); pTone = raw (ParamID::tone);    pRing = raw (ParamID::ring);    pGrain = raw (ParamID::grain);
    pGrainSize = raw (ParamID::grainSize); pGrainDens = raw (ParamID::grainDens); pGrainPitch = raw (ParamID::grainPitch);
    pKey = raw (ParamID::key); pChord = raw (ParamID::chord); pCustom = raw (ParamID::custom); pCustomNotes = raw (ParamID::customNotes); pWindow = raw (ParamID::window); pQuality = raw (ParamID::quality);
    pLow = raw (ParamID::lowCut); pHigh = raw (ParamID::highCut); pMix = raw (ParamID::mix); pOut = raw (ParamID::output);
    pDTime = raw (ParamID::dTime); pDSync = raw (ParamID::dSync); pDDiv = raw (ParamID::dDiv); pDFb = raw (ParamID::dFeedback);
    pDTone = raw (ParamID::dTone); pDWidth = raw (ParamID::dWidth); pDMix = raw (ParamID::dMix); pDFeed = raw (ParamID::dFeed);

    apvts.state.setProperty ("stateVer", stateVersion, nullptr);
    License::load();                               // reads the licence file once per process

    engines[0].setGrainSeed (0x1111);
    engines[1].setGrainSeed (0x2222);          // decorrelated shimmer = natural stereo width
    setLatencySamples (reportedLatency());
}

int PartiklAudioProcessor::reportedLatency() const noexcept
{
    if (! License::isActivated()) return 0;                                 // pass-through until activated
    return pQuality->load() > 0.5f ? engines[0].getLatencySamples() : 0;   // zero-latency mode keeps the dry path live
}

bool PartiklAudioProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (out == AudioChannelSet::mono() || out == AudioChannelSet::stereo());
}

EngineParams PartiklAudioProcessor::readParams() const
{
    EngineParams e;
    e.depth        = pDepth->load() * 0.01f;
    e.rangeCents   = pRange->load();
    e.focus        = 1.0f - pFocus->load() * 0.01f;          // knob: 100% = every bin  ->  engine: 0 = every bin
    e.spreadCents  = pSpread->load();
    e.envelope     = pEnv->load() * 0.01f;
    e.toneDbPerOct = pTone->load();
    e.ring         = pRing->load() * 0.01f;
    e.grainAmount  = pGrain->load() * 0.01f;
    e.grainSizeMs  = pGrainSize->load();
    e.grainDensity = pGrainDens->load();
    e.grainMode    = (int) pGrainPitch->load();
    e.root         = (int) pKey->load();
    e.chord        = jlimit (0, ht::numChords - 1, (int) pChord->load());
    e.customOn     = pCustom->load() > 0.5f;
    e.customMask   = jlimit (1, 4095, (int) pCustomNotes->load());
    e.lowCutHz     = pLow->load();
    e.highCutHz    = jmax (pLow->load(), pHigh->load());
    e.cutOutside   = false;                      // outside the band always bypasses (dry)
    e.zeroLatency  = pQuality->load() < 0.5f;
    e.mix          = e.zeroLatency ? 1.0f : pMix->load() * 0.01f;   // HQ: blends tuned layer vs dry inside the spectral frame (latency-exact)
    return e;
}

void PartiklAudioProcessor::prepareToPlay (double sampleRate, int)
{
    {
        // Hosts (FL Studio around a render) can call this while the audio thread is still inside processBlock.
        // JUCE's VST3 wrapper holds the callback lock for processBlock but NOT around prepareToPlay, so take it here.
        const ScopedLock sl (getCallbackLock());

        const int wi = (int) pWindow->load();
        for (auto& e : engines) { e.prepare (sampleRate); e.setWindowSizeIndex (wi); }
        delay.prepare (sampleRate);
        for (auto& d : duck) d.prepare (sampleRate);
        duckGain.reset (sampleRate, 0.02);
        duckGain.setCurrentAndTargetValue (0.0f);
        delayWasOn = false;
        lastZl = pQuality->load() < 0.5f;
        silentIn = stuckOut = 0;
        prevOutL = 0.0f;
        outGain.reset (sampleRate, 0.03);
        outGain.setCurrentAndTargetValue (Decibels::decibelsToGain (pOut->load()));
        for (auto* s : { &mixAmt, &echoAmt, &feedAmt }) s->reset (sampleRate, 0.02);
        mixAmt.setCurrentAndTargetValue (pMix->load() * 0.01f);
        echoAmt.setCurrentAndTargetValue (pDMix->load() * 0.01f);
        feedAmt.setCurrentAndTargetValue (pDFeed->load() * 0.01f);
        for (auto& h : history) h.fill (0.0f);
        historyPos = 0;
    }
    setLatencySamples (reportedLatency());       // outside the lock: the host may call straight back in
}

void PartiklAudioProcessor::releaseResources() {}

void PartiklAudioProcessor::handleAsyncUpdate()
{
    const int flags = eventFlags.exchange (0);
    if ((flags & 1) != 0) logEvent ("NaN/Inf reached the output - DSP state was reset");
    if ((flags & 2) != 0)
        logEvent ("DC watchdog: output stuck at a constant level with silent input - DSP state was reset.  out=" + String (dbgOut.load(), 4)
                  + "  engine=" + String (dbgEngine.load(), 4) + "  duckMid=" + String (dbgDuck.load(), 4) + "  duckGain=" + String (dbgDuckGain.load(), 4)
                  + "  delay=" + String (dbgDelay.load(), 4)
                  + "  |  depth=" + String (pDepth->load(), 1) + "  mix=" + String (pMix->load(), 1) + "  low=" + String (pLow->load(), 0) + "  high=" + String (pHigh->load(), 0)
                  + "  echo=" + String (pDMix->load(), 1) + "  shimmer=" + String (pGrain->load(), 1) + "  ring=" + String (pRing->load(), 1));
    setLatencySamples (reportedLatency());
}

// Small text log (Documents/Soundkiller/PARTIKL/partikl-log.txt) written only when a safety reset fires. Never called on the audio thread.
void PartiklAudioProcessor::logEvent (const String& text)
{
    const auto f = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Soundkiller").getChildFile ("PARTIKL").getChildFile ("partikl-log.txt");
    if (! f.getParentDirectory().createDirectory().wasOk()) return;
    if (f.getSize() > 200 * 1024) f.deleteFile();
    f.appendText (Time::getCurrentTime().toString (true, true, true, true) + "  " + text + "\n");
}

void PartiklAudioProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    const int numCh = jmin (buffer.getNumChannels(), (int) engines.size());
    const int numSamples = buffer.getNumSamples();
    if (numCh < 1) return;

    const int wi = (int) pWindow->load();
    if (wi != engines[0].getWindowSizeIndex())
    {
        for (auto& e : engines) e.setWindowSizeIndex (wi);
        for (auto& d : duck) d.reset();
    }
    if (reportedLatency() != getLatencySamples()) triggerAsyncUpdate();
    rememberInput (buffer);
    if (! License::isActivated()) return;           // not activated yet: audio passes through untouched
    License::noteProcessing (blocksWithoutLicence);

    const auto params = readParams();
    const bool zl = params.zeroLatency;
    if (zl != lastZl) { for (auto& e : engines) e.reset(); for (auto& d : duck) d.reset(); lastZl = zl; }
    for (auto& d : duck) d.setBand (params.lowCutHz, params.highCutHz);
    duckGain.setTargetValue ((1.0f - std::cos (params.depth * 1.5707963f)) * (1.0f - 0.75f * params.focus));
    for (int ch = 0; ch < numCh; ++ch) engines[(size_t) ch].setParams (params);

    // ---- delay setup (free ms or host-tempo synced) ----
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto b = pos->getBpm())
                if (*b > 20.0 && *b < 400.0) bpm = *b;

    StereoDelay::Params dp;
    dp.timeMs   = pDSync->load() > 0.5f ? (float) (60000.0 / bpm) * delayDivBeats[jlimit (0, numDelayDivs - 1, (int) pDDiv->load())]
                                        : pDTime->load();
    dp.feedback = pDFb->load() * 0.01f;
    dp.tone     = pDTone->load() * 0.01f;
    dp.width    = pDWidth->load() * 0.01f;
    delay.setParams (dp);

    mixAmt.setTargetValue (pMix->load() * 0.01f);
    echoAmt.setTargetValue (pDMix->load() * 0.01f);
    feedAmt.setTargetValue (pDFeed->load() * 0.01f);
    const bool delayOn = echoAmt.getTargetValue() > 0.001f || echoAmt.isSmoothing();     // fade out before switching off
    if (! delayOn && delayWasOn) { delay.reset(); delayWasOn = false; }
    if (delayOn) delayWasOn = true;

    outGain.setTargetValue (Decibels::decibelsToGain (pOut->load()));

    float* L = buffer.getWritePointer (0);
    float* R = numCh > 1 ? buffer.getWritePointer (1) : nullptr;

    bool bad = false;
    int bitsToLog = 0;
    const int watchdogLimit = (int) (0.25 * (getSampleRate() > 1000.0 ? getSampleRate() : 44100.0));   // 250 ms
    for (int i = 0; i < numSamples; ++i)
    {
        const float mixNow = mixAmt.getNextValue(), echoNow = echoAmt.getNextValue(), feedNow = feedAmt.getNextValue();
        const float rawL = L[i], rawR = R ? R[i] : 0.0f;
        const float dryL = std::isfinite (rawL) ? rawL : 0.0f, dryR = std::isfinite (rawR) ? rawR : 0.0f;
        float mL = engines[0].processSample (dryL);
        const float engL = mL;                                   // diagnostics: tuned layer straight out of the engine
        float dkV = 0.0f, midV = 0.0f, dlyV = 0.0f;
        const float gL = engines[0].getGrainOutput();
        float mR = mL, gR = gL;
        if (R) { mR = engines[1].processSample (dryR); gR = engines[1].getGrainOutput(); }
        if (zl)
        {
            // engine output is the tuned layer only; the live dry signal is ducked in the time domain (0 latency)
            const float dk = duckGain.getNextValue();
            const float mid = duck[0].midBand (dryL);
            dkV = dk; midV = mid;
            mL = dryL + mixNow * (mL - dk * mid);
            mR = R ? dryR + mixNow * (mR - dk * duck[1].midBand (dryR)) : mL;
        }

        // Mix already acts on the tuned layer inside the engine; here it also scales the shimmer grains
        float oL = mL + mixNow * gL, oR = mR + mixNow * gR;
        if (delayOn)
        {
            float dl, dr;
            delay.process (mixNow * gL + feedNow * mL, mixNow * gR + feedNow * mR, dl, dr);
            oL += echoNow * dl; oR += echoNow * dr;
            dlyV = dl;
        }
        const float g = outGain.getNextValue();
        oL *= g; oR *= g;
        if (! (std::isfinite (oL) && std::isfinite (oR))) { oL = oR = 0.0f; bad = true; bitsToLog |= 1; }   // a NaN must never latch in the engine / delay

        // Watchdog: a constant non-zero output while the input is silent is never legitimate (ring / echo tails move) -> heal.
        const bool inSilent = std::abs (dryL) < 1.0e-5f && std::abs (dryR) < 1.0e-5f;
        stuckOut = (inSilent && std::abs (oL) > 0.02f && std::abs (oL - prevOutL) < 1.0e-4f) ? stuckOut + 1 : 0;
        prevOutL = oL;
        if (stuckOut > watchdogLimit)
        {
            bad = true; bitsToLog |= 2; stuckOut = 0;
            dbgEngine = engL; dbgDuck = midV; dbgDuckGain = dkV; dbgDelay = dlyV; dbgOut = oL;
        }
        L[i] = oL;
        if (R) R[i] = oR;
    }

    if (bad)
    {
        for (auto& e : engines) e.reset();
        for (auto& d : duck) d.reset();
        delay.reset();
        duckGain.setCurrentAndTargetValue (0.0f);
        eventFlags.fetch_or (bitsToLog);
        triggerAsyncUpdate();
    }
}

void PartiklAudioProcessor::rememberInput (const AudioBuffer<float>& buffer) noexcept
{
    const int numCh = jmin (buffer.getNumChannels(), (int) history.size()), n = buffer.getNumSamples();
    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* in = buffer.getReadPointer (ch);
        for (int i = 0; i < n; ++i) history[(size_t) ch][(size_t) ((historyPos + i) & (historySize - 1))] = in[i];
    }
    historyPos = (historyPos + n) & (historySize - 1);
}

// Bypassed by the host: the untouched input, delayed by the reported latency so the track stays in time
void PartiklAudioProcessor::processBlockBypassed (AudioBuffer<float>& buffer, MidiBuffer&)
{
    const int latency = reportedLatency(), n = buffer.getNumSamples();
    const int numCh = jmin (buffer.getNumChannels(), (int) history.size());
    for (int i = 0; i < n; ++i)
    {
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto& h = history[(size_t) ch];
            float* d = buffer.getWritePointer (ch);
            h[(size_t) historyPos] = d[i];
            d[i] = h[(size_t) ((historyPos - latency) & (historySize - 1))];
        }
        historyPos = (historyPos + 1) & (historySize - 1);
    }
}

AudioProcessorEditor* PartiklAudioProcessor::createEditor() { return new PartiklAudioProcessorEditor (*this); }

void PartiklAudioProcessor::getStateInformation (MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void PartiklAudioProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            ParamWatch::suppressFor (1500);
            auto vt = ValueTree::fromXml (*xml);
            migrateState (vt);
            apvts.replaceState (vt);
        }
}

// Older sessions: Focus was 0% = every bin (now 100%), and chords were stored by their index in the old table.
void PartiklAudioProcessor::migrateState (ValueTree& state)
{
    if ((int) state.getProperty ("stateVer", 1) < 2)
    {
        for (auto child : state)
        {
            const auto id = child.getProperty ("id").toString();
            if (id == ParamID::focus)
                child.setProperty ("value", 100.0 - (double) child.getProperty ("value", 0.0), nullptr);
            else if (id == ParamID::chord)
            {
                const int old = roundToInt ((double) child.getProperty ("value", 0.0));
                const int now = old >= 0 && old < ht::numLegacyChords ? ht::findChord (ht::legacyChordNames[old]) : -1;
                child.setProperty ("value", (double) (now >= 0 ? now : ht::chordMajor), nullptr);
            }
        }
    }
    state.setProperty ("stateVer", stateVersion, nullptr);
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PartiklAudioProcessor(); }
