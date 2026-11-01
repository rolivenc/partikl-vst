// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "UI/ParamWatch.h"

/** Presets store the knobs (and the band edges) - NEVER the key, the chord or the window size, so you can
    flip through presets and hear only the knob differences in the key/chord you are working in.

    Where they live (created on first use, and by the installers):
        Documents/Soundkiller/PARTIKL/Presets/Factory   - shipped presets (the installer copies them here)
        Documents/Soundkiller/PARTIKL/Presets/User      - presets you save
    The installers also drop the factory set in a shared, read-only spot; on first run any factory preset missing
    from Documents is copied over from there (so a user who deletes one gets it back after a reinstall):
        macOS   /Library/Application Support/Soundkiller/PARTIKL/Factory Presets
        Windows C:\ProgramData\Soundkiller\PARTIKL\Factory Presets

    File format (*.partikl, XML):
        <PartiklPreset name="Chroma" author="Nasko" ver="2"> <P id="depth" v="60"/> ... </PartiklPreset>
    "Init" is built in (all knobs at default) and always first.                                                   */
namespace PresetManager
{
    inline const juce::String ext = ".partikl";
    inline const juce::String initName = "Init";

    struct Info { juce::String name, author; juce::File file; bool factory = false; };

    inline bool isExcluded (const juce::String& id)
    {
        return id == ParamID::key || id == ParamID::chord || id == ParamID::custom || id == ParamID::customNotes
            || id == ParamID::window || id == ParamID::quality;
    }

    // ---------------------------------------------------------------- folders
    inline juce::File root()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                   .getChildFile ("Soundkiller").getChildFile ("PARTIKL").getChildFile ("Presets");
    }
    inline juce::File factoryDir() { return root().getChildFile ("Factory"); }
    inline juce::File userDir()    { return root().getChildFile ("User"); }

    inline juce::File sharedFactoryDir()
    {
       #if JUCE_MAC
        return juce::File ("/Library/Application Support/Soundkiller/PARTIKL/Factory Presets");
       #else
        return juce::File::getSpecialLocation (juce::File::commonApplicationDataDirectory)
                   .getChildFile ("Soundkiller").getChildFile ("PARTIKL").getChildFile ("Factory Presets");
       #endif
    }

    // create the folders, copy in any missing factory presets, and bring over presets saved by older builds
    inline void ensureFolders()
    {
        static bool done = false;
        if (done) return;
        done = true;
        factoryDir().createDirectory();
        userDir().createDirectory();

        for (auto& f : sharedFactoryDir().findChildFiles (juce::File::findFiles, false, "*" + ext))
        {
            const auto dst = factoryDir().getChildFile (f.getFileName());
            if (! dst.existsAsFile()) f.copyFileTo (dst);
        }

        // presets from earlier PARTIKL / Harmonic Tuner builds (app-data folder, *.htpreset): move them into User once
        const auto old = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                             .getChildFile ("Soundkiller").getChildFile ("PARTIKL").getChildFile ("Presets");
        for (auto& f : old.findChildFiles (juce::File::findFiles, false, "*.htpreset"))
        {
            const auto dst = userDir().getChildFile (f.getFileNameWithoutExtension() + ext);
            if (! dst.existsAsFile()) f.copyFileTo (dst);
        }
    }

    // ---------------------------------------------------------------- reading
    inline std::unique_ptr<juce::XmlElement> readXml (const juce::File& f)
    {
        auto xml = juce::XmlDocument::parse (f);
        if (xml != nullptr && (xml->hasTagName ("PartiklPreset") || xml->hasTagName ("HTPreset"))) return xml;
        return nullptr;
    }

    inline std::vector<Info> list (const juce::File& dir, bool factory)
    {
        std::vector<Info> v;
        auto files = dir.findChildFiles (juce::File::findFiles, false, "*" + ext);
        files.sort();
        for (auto& f : files)
            if (auto xml = readXml (f))
                v.push_back ({ xml->getStringAttribute ("name", f.getFileNameWithoutExtension()),
                               xml->getStringAttribute ("author"), f, factory });
        return v;
    }
    inline std::vector<Info> factoryPresets() { ensureFolders(); return list (factoryDir(), true); }
    inline std::vector<Info> userPresets()    { ensureFolders(); return list (userDir(), false); }

    // flat list used by the prev/next arrows and the menu: Init, factory, then user
    inline std::vector<Info> all()
    {
        std::vector<Info> v { { initName, {}, {}, true } };
        for (auto& i : factoryPresets()) v.push_back (i);
        for (auto& i : userPresets())    v.push_back (i);
        return v;
    }

    inline Info find (const juce::String& name)
    {
        for (auto& i : all()) if (i.name == name) return i;
        return {};
    }

    // "Chroma  ·  Nasko" for the preset bar; just the name when there is no author
    inline juce::String displayName (const juce::String& name, const juce::String& author)
    {
        return author.isEmpty() ? name : name + juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  ")) + author;
    }

    // ---------------------------------------------------------------- applying
    inline void setParam (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float value)
    {
        if (auto* p = apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (value));
            p->endChangeGesture();
        }
    }

    inline void resetToDefaults (juce::AudioProcessorValueTreeState& apvts)
    {
        for (auto* p : apvts.processor.getParameters())
            if (auto* pid = dynamic_cast<juce::RangedAudioParameter*> (p))
                if (! isExcluded (pid->paramID))
                    setParam (apvts, pid->paramID, pid->convertFrom0to1 (pid->getDefaultValue()));
    }

    inline bool loadFile (juce::AudioProcessorValueTreeState& apvts, const juce::File& f)
    {
        auto xml = readXml (f);
        if (xml == nullptr) return false;
        ParamWatch::suppressFor (500);
        resetToDefaults (apvts);                                  // anything the file doesn't mention goes to default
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

    // loads by name; returns the author ("" for Init / unknown)
    inline bool loadByName (juce::AudioProcessorValueTreeState& apvts, const juce::String& name, juce::String* authorOut = nullptr)
    {
        if (authorOut) *authorOut = {};
        if (name == initName) { ParamWatch::suppressFor (500); resetToDefaults (apvts); return true; }
        const auto i = find (name);
        if (! i.file.existsAsFile()) return false;
        if (authorOut) *authorOut = i.author;
        return loadFile (apvts, i.file);
    }

    // ---------------------------------------------------------------- saving (always into User)
    inline bool nameTaken (const juce::String& name)
    {
        if (name.equalsIgnoreCase (initName)) return true;
        for (auto& i : factoryPresets()) if (i.name.equalsIgnoreCase (name)) return true;
        return false;                                            // an existing USER preset of that name is overwritten
    }

    inline bool save (juce::AudioProcessorValueTreeState& apvts, const juce::String& rawName, const juce::String& author)
    {
        ensureFolders();
        const auto name = rawName.trim();
        const auto fileName = juce::File::createLegalFileName (name);
        if (fileName.isEmpty() || nameTaken (name)) return false;
        juce::XmlElement xml ("PartiklPreset");
        xml.setAttribute ("name", name);
        xml.setAttribute ("author", author.trim());
        xml.setAttribute ("ver", 2);                             // 2 = Focus 100% means every bin
        for (auto* p : apvts.processor.getParameters())
            if (auto* pid = dynamic_cast<juce::RangedAudioParameter*> (p))
                if (! isExcluded (pid->paramID))
                {
                    auto* e = xml.createNewChildElement ("P");
                    e->setAttribute ("id", pid->paramID);
                    e->setAttribute ("v", (double) pid->convertFrom0to1 (pid->getValue()));
                }
        return xml.writeTo (userDir().getChildFile (fileName + ext));
    }

    // the last author name typed, so you don't retype it every time
    // (opened per call, never a static: a static PropertiesFile is destroyed at DLL unload, after JUCE has shut down)
    inline juce::PropertiesFile::Options settingsOptions()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "PARTIKL"; o.folderName = "Soundkiller"; o.filenameSuffix = ".settings";
        o.osxLibrarySubFolder = "Application Support";
        return o;
    }
    inline juce::String lastAuthor()                    { juce::PropertiesFile pf (settingsOptions()); return pf.getValue ("author"); }
    inline void setLastAuthor (const juce::String& a)   { juce::PropertiesFile pf (settingsOptions()); pf.setValue ("author", a.trim()); pf.saveIfNeeded(); }
}
