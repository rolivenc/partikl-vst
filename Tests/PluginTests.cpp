// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
//
// Tests of the whole plugin (processor, windows, licence state). They write a temporary licence for this computer, so
// they refuse to run where a real one exists. Run with a scratch home folder:   HOME=$(mktemp -d) ./PartiklPluginTests
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/License/License.h"
#include <cstdio>

using namespace juce;

static int failures = 0;
#define CHECK(cond, ...) do { if (cond) std::printf("  PASS  "); else { std::printf("  FAIL  "); ++failures; } std::printf(__VA_ARGS__); std::printf("\n"); } while (0)

static constexpr double sr = 48000.0;
static constexpr int block = 256;

static void pumpMessages (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); }

template <typename Type>
static bool shows (Component& c)
{
    for (auto* child : c.getChildren())
        if ((dynamic_cast<Type*> (child) != nullptr && child->isVisible()) || shows<Type> (*child)) return true;
    return false;
}
static bool showsLockScreen (Component& c) { return shows<ActivationOverlay> (c); }

static void set (PartiklAudioProcessor& p, const char* id, float value)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (value));
}

// runs `blocks` blocks of a stereo signal; returns the left output
template <typename Signal>
static std::vector<float> render (PartiklAudioProcessor& p, int blocks, int64& pos, bool bypassed, Signal&& signal)
{
    std::vector<float> out;
    AudioBuffer<float> b (2, block); MidiBuffer midi;
    for (int n = 0; n < blocks; ++n)
    {
        for (int i = 0; i < block; ++i) { const float x = signal (pos + i); b.setSample (0, i, x); b.setSample (1, i, x); }
        pos += block;
        if (bypassed) p.processBlockBypassed (b, midi); else p.processBlock (b, midi);
        out.insert (out.end(), b.getReadPointer (0), b.getReadPointer (0) + block);
    }
    return out;
}

struct LatencyWatcher : AudioProcessorListener
{
    std::vector<int> seen;
    void audioProcessorParameterChanged (AudioProcessor*, int, float) override {}
    void audioProcessorChanged (AudioProcessor* p, const ChangeDetails& d) override { if (d.latencyChanged) seen.push_back (p->getLatencySamples()); }
};

int main()
{
    const auto licence = LicenseCore::licenseFile();
    if (licence.existsAsFile())
    {
        std::printf ("A PARTIKL licence exists on this computer - run with a scratch HOME so it isn't touched.\n");
        return 2;
    }
    ScopedJuceInitialiser_GUI gui;

    std::printf ("\n-- lock screen --\n");
    {
        PartiklAudioProcessor a, b;
        std::unique_ptr<AudioProcessorEditor> ea (a.createEditor()), eb (b.createEditor());
        CHECK (showsLockScreen (*ea) && showsLockScreen (*eb), "both windows are locked before activation");
        pumpMessages (1500);
        CHECK (! shows<PirateNotice> (*ea) && ! License::looksModified(), "a copy that isn't activated yet is NOT called pirated");
        LicenseCore::Record r; r.key = "85DB562A-C11D4B06-A2335A6B-8C079166"; r.email = "test@example.com"; r.activatedOn = "2026-12-23"; r.uses = 1;
        licence.getParentDirectory().createDirectory();
        licence.replaceWithText (LicenseCore::toXml (r, LicenseCore::machineHash()));
        pumpMessages (2500);
        CHECK (! showsLockScreen (*ea) && ! showsLockScreen (*eb), "a licence activated elsewhere unlocks every open window by itself");
        int64 pos = 0; a.prepareToPlay (sr, block); render (a, 400, pos, false, [] (int64) { return 0.1f; });
        pumpMessages (6000);
        CHECK (! shows<PirateNotice> (*ea) && ! shows<PirateNotice> (*eb) && ! License::looksModified(), "a genuine copy never shows the pirate notice");
        ea.reset(); eb.reset();
        std::unique_ptr<AudioProcessorEditor> again (a.createEditor()); pumpMessages (300);
        CHECK (! shows<PirateNotice> (*again), "...also when the window is reopened");
    }
    {
        PartiklAudioProcessor p; set (p, ParamID::depth, 100); p.prepareToPlay (sr, block); int64 pos = 0;
        const auto level = [&] { render (p, 60, pos, false, [] (int64 i) { return 0.5f * (float) std::sin (6.283185307 * 1000.0 * (double) i / sr); });
                                 float db = -200; for (int s = 0; s < SpectralEngine::numSlots; ++s) db = jmax (db, p.getVisualEngine().getVizLevelDb (s)); return db; };
        const float closed = level();
        std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
        const float open = level();
        CHECK (closed <= -119.0f && open > -30.0f, "spectrum data is only calculated while the window is open (%.0f dB closed, %.0f dB open)", closed, open);
    }

    std::printf ("\n-- log --\n");
    {
        const auto log = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Soundkiller/PARTIKL/partikl-log.txt");
        log.deleteFile();
        PartiklAudioProcessor p; p.prepareToPlay (sr, block); p.releaseResources();
        CHECK (! log.existsAsFile(), "normal use writes no log file");
    }

    std::printf ("\n-- hi-quality latency --\n");
    for (int window = 0; window < 4; ++window)
    {
        const int N = SpectralEngine::sizes[window];
        PartiklAudioProcessor p; set (p, ParamID::quality, 1); set (p, ParamID::window, (float) window);
        p.prepareToPlay (sr, block);
        Random r (3); std::vector<float> in; for (int i = 0; i < 60000; ++i) in.push_back (r.nextFloat() - 0.5f);
        int64 pos = 0; const auto sig = [&] (int64 i) { return in[(size_t) i]; };
        render (p, 60, pos, false, sig);
        const auto from = pos;
        const auto out = render (p, 60, pos, true, sig);
        double err = 0; for (size_t i = 0; i < out.size(); ++i) err = jmax (err, (double) std::abs (out[i] - in[(size_t) from + i - (size_t) N]));
        CHECK (p.getLatencySamples() == N && err == 0.0, "[%d] bypassed audio keeps the reported latency (max err %.3f)", N, err);
    }
    {
        PartiklAudioProcessor p; int64 pos = 0; p.prepareToPlay (sr, block);
        const auto sig = [] (int64 i) { return (float) std::sin (0.05 * (double) i); };
        const auto out = render (p, 20, pos, true, sig);
        double err = 0; for (size_t i = 0; i < out.size(); ++i) err = jmax (err, (double) std::abs (out[i] - sig ((int64) i)));
        CHECK (err == 0.0 && p.getLatencySamples() == 0, "zero latency: bypassed audio is not delayed");
    }
    {
        PartiklAudioProcessor p; set (p, ParamID::quality, 1); p.prepareToPlay (sr, block);
        LatencyWatcher w; p.addListener (&w);
        int64 pos = 0; render (p, 40, pos, false, [] (int64 i) { return i % 2 ? 3.0e38f : -1.0e38f; });     // overflows inside the engine -> safety reset
        pumpMessages (200);
        const auto log = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Soundkiller/PARTIKL/partikl-log.txt");
        CHECK (log.loadFileAsString().contains ("DSP state was reset"), "a NaN / Inf inside the engine triggers the safety reset, and that is logged");
        CHECK (w.seen.empty() && p.getLatencySamples() == 1024, "a safety reset leaves the reported latency alone (%d changes, now %d)", (int) w.seen.size(), p.getLatencySamples());
        const auto after = render (p, 40, pos, false, [] (int64 i) { return 0.3f * (float) std::sin (0.05 * (double) i); });
        float peak = 0; bool finite = true; for (size_t i = after.size() / 2; i < after.size(); ++i) { peak = jmax (peak, std::abs (after[i])); finite = finite && std::isfinite (after[i]); }
        CHECK (finite && peak > 0.05f && peak < 2.0f, "...and audio recovers by itself (peak %.2f)", peak);
        p.removeListener (&w);
    }

    std::printf ("\n-- automation --\n");
    const auto worstJump = [] (const char* id, float from, float to, std::initializer_list<std::pair<const char*, float>> setup)
    {
        PartiklAudioProcessor p; for (auto& s : setup) set (p, s.first, s.second);
        set (p, id, from); p.prepareToPlay (sr, block);
        int64 pos = 0; const auto sig = [] (int64 i) { return 0.5f * (float) std::sin (6.283185307 * 100.0 * (double) i / sr); };
        auto prev = render (p, 200, pos, false, sig).back(); float worst = 0;
        for (int n = 0; n < 24; ++n)
        {
            set (p, id, n % 2 ? from : to);
            const auto out = render (p, 25 + n % 3, pos, false, sig);
            worst = jmax (worst, std::abs (out.front() - prev)); prev = out.back();
        }
        return worst;
    };
    // a 100 Hz sine moves < 0.01 per sample by itself
    const float jMix = worstJump (ParamID::mix, 100, 0, { { ParamID::depth, 100 } });
    CHECK (jMix < 0.05f, "MIX jumps don't click (step %.3f)", jMix);
    const float jEcho = worstJump (ParamID::dMix, 100, 20, { { ParamID::dFeed, 100 }, { ParamID::dTime, 113 } });
    CHECK (jEcho < 0.05f, "ECHO jumps don't click (step %.3f)", jEcho);
    const float jOff = worstJump (ParamID::dMix, 100, 0, { { ParamID::dFeed, 100 }, { ParamID::dTime, 13 } });
    CHECK (jOff < 0.05f, "ECHO off / on doesn't click (step %.3f)", jOff);
    const float jFeed = [&]
    {   // Feed goes INTO the echo, so its click comes out one echo time later: scan everything
        PartiklAudioProcessor p; set (p, ParamID::depth, 0); set (p, ParamID::dMix, 100); set (p, ParamID::dFeedback, 0); set (p, ParamID::dTone, 0); set (p, ParamID::dFeed, 100); set (p, ParamID::dTime, 113);
        p.prepareToPlay (sr, block); int64 pos = 0; const auto sig = [] (int64 i) { return 0.5f * (float) std::sin (6.283185307 * 100.0 * (double) i / sr); };
        float prev = render (p, 200, pos, false, sig).back(), worst = 0;
        for (int n = 0; n < 24; ++n) { set (p, ParamID::dFeed, n % 2 ? 100.0f : 0.0f); for (float v : render (p, 40 + n % 3, pos, false, sig)) { worst = jmax (worst, std::abs (v - prev)); prev = v; } }
        return worst;
    }();
    CHECK (jFeed < 0.05f, "FEED jumps don't click (step %.3f)", jFeed);

    licence.deleteFile();
    std::printf ("\n%s (%d failure%s)\n", failures ? "TESTS FAILED" : "ALL TESTS PASSED", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
