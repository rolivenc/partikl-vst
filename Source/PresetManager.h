#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "UI/ParamWatch.h"

/** Presets store the knobs (and the band edges) - NEVER the key, the chord or the window size, so you can
    flip through presets and hear only the knob differences in the key/chord you are working in.
    User presets are small XML files in  <app data>/Soundkiller/PARTIKL/Presets/                 */
namespace PresetManager
{
    struct Factory { const char* name; std::vector<std::pair<const char*, float>> values; };

    inline const std::vector<Factory>& factory()
    {
        using namespace ParamID;
        static const std::vector<Factory> f =
        {
            { "Init", {} },
            { "Gentle Tuner",   { { depth, 35 }, { range, 150 }, { focus, 30 }, { spread, 8 },  { envelope, 30 }, { tone, -1.0f } } },
            { "Bass Glue",      { { depth, 55 }, { range, 350 }, { focus, 40 }, { spread, 18 }, { envelope, 70 }, { tone, -2.0f }, { ring, 10 }, { lowCut, 110 }, { highCut, 6000 } } },
            { "Sub Safe Color", { { depth, 70 }, { focus, 15 }, { spread, 25 }, { envelope, 60 }, { tone, -3.0f }, { lowCut, 140 }, { highCut, 9000 } } },
            { "Wide Resonator", { { depth, 80 }, { spread, 55 }, { envelope, 55 }, { tone, -1.0f }, { ring, 45 }, { lowCut, 100 } } },
            { "Glass Shimmer",  { { depth, 45 }, { spread, 30 }, { envelope, 65 }, { tone, 1.0f }, { ring, 25 }, { grain, 55 }, { grainSize, 160 }, { grainDens, 30 }, { grainPitch, 4 },
                                  { dMix, 30 }, { dFeedback, 45 }, { dTone, -30 }, { dWidth, 60 }, { dTime, 420 } } },
            { "Pad Bloom",      { { depth, 65 }, { spread, 70 }, { ring, 70 }, { grain, 40 }, { grainSize, 300 }, { grainDens, 16 }, { grainPitch, 3 },
                                  { dMix, 25 }, { dFeedback, 55 }, { dTone, -50 }, { dWidth, 80 } } },
            { "Tape Stars",     { { depth, 50 }, { spread, 25 }, { grain, 35 }, { grainSize, 90 }, { grainDens, 50 }, { grainPitch, 1 },
                                  { dMix, 45 }, { dFeedback, 50 }, { dTone, -40 }, { dSync, 1 }, { dDiv, 7 } } },
        };
        return f;
    }

    inline bool isExcluded (const juce::String& id)
    {
        return id == ParamID::key || id == ParamID::chord || id == ParamID::custom || id == ParamID::customNotes
            || id == ParamID::window || id == ParamID::quality;
    }

    inline juce::File folder()
    {
        auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                     .getChildFile ("Soundkiller").getChildFile ("PARTIKL").getChildFile ("Presets");
        d.createDirectory();
        return d;
    }

    inline juce::StringArray userNames()
    {
        juce::StringArray n;
        for (auto& f : folder().findChildFiles (juce::File::findFiles, false, "*.htpreset"))
            n.add (f.getFileNameWithoutExtension());
        n.sort (true);
        return n;
    }

    inline void setParam (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float value)
    {
        if (auto* p = apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (value));
            p->endChangeGesture();
        }
    }

    inline bool save (juce::AudioProcessorValueTreeState& apvts, const juce::String& rawName)
    {
        const auto name = juce::File::createLegalFileName (rawName.trim());
        if (name.isEmpty()) return false;
        juce::XmlElement xml ("HTPreset");
        xml.setAttribute ("name", name);
        xml.setAttribute ("ver", 2);            // 2 = Focus 100% means every bin
        for (auto* p : apvts.processor.getParameters())
            if (auto* pid = dynamic_cast<juce::RangedAudioParameter*> (p))
                if (! isExcluded (pid->paramID))
                {
                    auto* e = xml.createNewChildElement ("P");
                    e->setAttribute ("id", pid->paramID);
                    e->setAttribute ("v", (double) pid->convertFrom0to1 (pid->getValue()));
                }
        return xml.writeTo (folder().getChildFile (name + ".htpreset"));
    }

    inline bool loadUser (juce::AudioProcessorValueTreeState& apvts, const juce::String& name)
    {
        ParamWatch::suppressFor (500);
        auto xml = juce::XmlDocument::parse (folder().getChildFile (name + ".htpreset"));
        if (xml == nullptr || ! xml->hasTagName ("HTPreset")) return false;
        const bool legacyFocus = xml->getIntAttribute ("ver", 1) < 2;
        for (auto* e : xml->getChildIterator())
        {
            const auto id = e->getStringAttribute ("id");
            if (isExcluded (id)) continue;
            float v = (float) e->getDoubleAttribute ("v");
            if (legacyFocus && id == ParamID::focus) v = 100.0f - v;
            setParam (apvts, id, v);
        }
        return true;
    }

    inline bool loadFactory (juce::AudioProcessorValueTreeState& apvts, int index)
    {
        ParamWatch::suppressFor (500);
        const auto& f = factory();
        if (index < 0 || index >= (int) f.size()) return false;
        for (auto* p : apvts.processor.getParameters())      // start from defaults, then apply the preset values
            if (auto* pid = dynamic_cast<juce::RangedAudioParameter*> (p))
                if (! isExcluded (pid->paramID))
                    setParam (apvts, pid->paramID, pid->convertFrom0to1 (pid->getDefaultValue()));
        for (auto& kv : f[(size_t) index].values) setParam (apvts, kv.first, kv.second);
        return true;
    }

    // flat list used by the prev/next arrows: factory first, then user presets
    inline juce::StringArray allNames()
    {
        juce::StringArray n;
        for (auto& f : factory()) n.add (f.name);
        n.addArray (userNames());
        return n;
    }

    inline bool loadByName (juce::AudioProcessorValueTreeState& apvts, const juce::String& name)
    {
        const auto& f = factory();
        for (int i = 0; i < (int) f.size(); ++i)
            if (name == f[(size_t) i].name) return loadFactory (apvts, i);
        return loadUser (apvts, name);
    }
}
