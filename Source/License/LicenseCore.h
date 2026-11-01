// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <juce_core/juce_core.h>
#include <juce_cryptography/juce_cryptography.h>
#include <optional>
#include "LicenseConfig.h"

// Pure licence logic (no GUI, no threads) so the tests can exercise it.
// One-time activation: the key is checked against Gumroad once, then a small signed file bound to this computer
// is written. From then on PARTIKL never goes online again.
namespace LicenseCore
{
    struct Record
    {
        juce::String key, email, activatedOn;
        int uses = 0;
    };

    struct Verdict
    {
        bool ok = false;
        juce::String message;       // user-facing text when !ok
        juce::String email;
        int uses = 0;
    };

    inline juce::String normaliseKey (const juce::String& k)
    {
        return k.trim().removeCharacters (" \t\r\n");
    }

    // A rough shape check before going online (Gumroad keys look like 8-8-8-8 hex groups).
    inline bool looksLikeKey (const juce::String& k)
    {
        const auto n = normaliseKey (k);
        return n.length() >= 16 && n.length() <= 64 && n.containsOnly ("0123456789abcdefABCDEF-");
    }

    inline juce::String machineHash()
    {
        auto id = juce::SystemStats::getUniqueDeviceID();
        if (id.isEmpty())
            id = juce::SystemStats::getComputerName() + "|" + juce::SystemStats::getLogonName()
               + "|" + juce::SystemStats::getMachineIdentifiers (juce::SystemStats::MachineIdFlags::fileSystemId).joinIntoString (",");
        return juce::SHA256 (id.toUTF8()).toHexString();
    }

    inline juce::String salt()
    {
        // assembled at run time so it is not a plain string in the binary
        static constexpr unsigned char x[] = { 0xd7, 0xd5, 0xd3, 0xcc, 0x88, 0xd4, 0xc9, 0xc3, 0xcc, 0x9d, 0x9d, 0xd7, 0xc6, 0xd5,
                                               0xd3, 0xce, 0xc4, 0xcb, 0xc2, 0xd4, 0x8a, 0xc1, 0xc6, 0xcb, 0xcb, 0x8a, 0xce, 0xc9,
                                               0xd3, 0xc8, 0x8a, 0xcb, 0xce, 0xc9, 0xc2, 0xd4, 0x9d, 0x9d, 0x95, 0x97, 0x95, 0x91 };
        char s[sizeof (x) + 1] {};
        for (size_t i = 0; i < sizeof (x); ++i) s[i] = (char) (x[i] ^ 0xA7);
        return juce::String (s);
    }

    inline juce::String signature (const Record& r, const juce::String& machine)
    {
        const auto text = salt() + "\n" + LicenseConfig::gumroadProductId + "\n" + r.key + "\n" + r.email.toLowerCase()
                        + "\n" + r.activatedOn + "\n" + machine;
        return juce::SHA256 (text.toUTF8()).toHexString();
    }

    inline juce::File licenseFile()
    {
       #if JUCE_MAC
        const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support");
       #else
        const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #endif
        return base.getChildFile ("Soundkiller").getChildFile ("PARTIKL").getChildFile ("license.xml");
    }

    inline juce::String toXml (const Record& r, const juce::String& machine)
    {
        juce::XmlElement e ("PARTIKL_LICENSE");
        e.setAttribute ("key", r.key);
        e.setAttribute ("email", r.email);
        e.setAttribute ("activated", r.activatedOn);
        e.setAttribute ("uses", r.uses);
        e.setAttribute ("sig", signature (r, machine));
        return e.toString();
    }

    // Returns a record only if the file is intact and was written on this computer.
    inline std::optional<Record> fromXml (const juce::String& text, const juce::String& machine)
    {
        const auto xml = juce::parseXML (text);
        if (xml == nullptr || ! xml->hasTagName ("PARTIKL_LICENSE")) return std::nullopt;
        Record r;
        r.key = xml->getStringAttribute ("key");
        r.email = xml->getStringAttribute ("email");
        r.activatedOn = xml->getStringAttribute ("activated");
        r.uses = xml->getIntAttribute ("uses");
        if (r.key.isEmpty() || xml->getStringAttribute ("sig") != signature (r, machine)) return std::nullopt;
        return r;
    }

    inline juce::String friendlyError (const juce::String& gumroadMessage)
    {
        const auto m = gumroadMessage.toLowerCase();
        if (m.contains ("product id") || m.contains ("product_id"))
            return "Activation isn't set up correctly in this build. Please contact Soundkiller.";
        if (m.contains ("does not exist") || m.contains ("not found"))
            return "That key wasn't found for PARTIKL. Copy it exactly from your Gumroad receipt.";
        if (m.contains ("disabled"))
            return "This license key has been disabled. Please contact Soundkiller through Gumroad.";
        if (m.contains ("expired") || m.contains ("access"))
            return "This license is no longer active.";
        return gumroadMessage.isNotEmpty() ? gumroadMessage : juce::String ("Gumroad couldn't verify this key. Please try again.");
    }

    // Judges one reply from https://api.gumroad.com/v2/licenses/verify.
    // beforeIncrement: the first, non-counting check (uses must still leave room for this computer).
    inline Verdict evaluate (const juce::var& json, bool beforeIncrement)
    {
        Verdict v;
        if (! json.isObject())
        {
            v.message = "Unexpected reply from Gumroad. Please try again in a moment.";
            return v;
        }
        if (! (bool) json.getProperty ("success", false))
        {
            v.message = friendlyError (json.getProperty ("message", "").toString());
            return v;
        }
        const auto purchase = json.getProperty ("purchase", juce::var());
        const auto flag = [&purchase] (const char* name) { return (bool) purchase.getProperty (name, false); };
        if (flag ("refunded") || flag ("chargebacked") || flag ("disputed"))
        {
            v.message = "This purchase was refunded or disputed, so the key can't be activated.";
            return v;
        }
        v.uses = (int) json.getProperty ("uses", 0);
        if (beforeIncrement ? v.uses >= LicenseConfig::maxComputers : v.uses > LicenseConfig::maxComputers)
        {
            v.message = "This key is already active on " + juce::String (LicenseConfig::maxComputers)
                      + " computers. Contact Soundkiller through Gumroad to move it.";
            return v;
        }
        v.email = purchase.getProperty ("email", "").toString();
        v.ok = true;
        return v;
    }
}
