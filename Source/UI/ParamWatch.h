// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>

/** Tells the GUI when the HOST (automation, MIDI learn, remote control) is moving a parameter, as opposed to the
    user dragging the knob (those changes are wrapped in begin/end gestures) or a preset being loaded (suppressed). */
class ParamWatch : private juce::AudioProcessorParameter::Listener
{
public:
    explicit ParamWatch (juce::RangedAudioParameter& p) : prm (p) { prm.addListener (this); }
    ~ParamWatch() override { prm.removeListener (this); }

    /** Call right before the plugin itself changes many parameters (preset load) so it isn't mistaken for automation. */
    static void suppressFor (int ms) { suppressUntil().store (juce::Time::getMillisecondCounter() + (juce::uint32) ms); }

    /** 1 while the host is moving the parameter, easing to 0 about a second after it stops. */
    float activity() const
    {
        const auto last = lastExternal.load();
        if (last == 0) return 0.0f;
        const double age = (double) (juce::Time::getMillisecondCounter() - last);
        return age < 250.0 ? 1.0f : age < 1400.0 ? (float) (1.0 - (age - 250.0) / 1150.0) : 0.0f;
    }

private:
    static std::atomic<juce::uint32>& suppressUntil() { static std::atomic<juce::uint32> s { 0 }; return s; }

    void parameterValueChanged (int, float) override
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (! gesture.load() && (juce::int32) (now - suppressUntil().load()) > 0)
            lastExternal.store (now | 1u);                       // never 0
    }
    void parameterGestureChanged (int, bool starting) override { gesture.store (starting); }

    juce::RangedAudioParameter& prm;
    std::atomic<juce::uint32> lastExternal { 0 };
    std::atomic<bool> gesture { false };
};
