// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <juce_core/juce_core.h>
#include <juce_cryptography/juce_cryptography.h>
#include <functional>
#include <optional>
#include "LicenseConfig.h"

// Pure licence logic (no GUI, no threads) so the tests can exercise it.
// One-time activation: the key is checked against Gumroad once, then a small signed file bound to this computer
// is written. From then on PARTIKL never goes online again.
namespace LicenseCore
{
    struct Record
    {
        juce::String key, email, activatedOn, sig;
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

    inline constexpr const char* licenseFileName = "license.xml";

    inline juce::File licenseFile()
    {
       #if JUCE_MAC
        const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support");
       #else
        const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #endif
        return base.getChildFile ("Soundkiller").getChildFile ("PARTIKL").getChildFile (licenseFileName);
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
        r.sig = xml->getStringAttribute ("sig");
        if (r.key.isEmpty() || r.sig != signature (r, machine)) return std::nullopt;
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

    // ---- the activation itself (network and folder are passed in, so the tests can fake both) ----
    struct Outcome { bool ok = false; juce::String message; Record record; };

    // One request to Gumroad: increment = count this computer. Sets networkError when there was no usable reply.
    using Post = std::function<juce::var (bool increment, juce::String& networkError)>;

    inline juce::String saveError (const juce::File& folder)
    {
        return "PARTIKL couldn't save its license file in " + folder.getFullPathName() + ".";
    }

    // A small note written just BEFORE a computer is counted: "this key had N uses". If the reply is lost (or the
    // license can't be saved), the next try sees that the count went up and doesn't count this computer again.
    inline juce::File pendingFile (const juce::File& folder) { return folder.getChildFile ("activation-pending.txt"); }

    inline juce::String pendingTag (const juce::String& key, const juce::String& machine)
    {
        return juce::SHA256 ((salt() + "\npending\n" + key + "\n" + machine).toUTF8()).toHexString();
    }

    inline std::optional<int> pendingUses (const juce::File& folder, const juce::String& key, const juce::String& machine)
    {
        const auto t = juce::StringArray::fromTokens (pendingFile (folder).loadFileAsString(), " ", "");
        if (t.size() != 2 || t[0] != pendingTag (key, machine)) return std::nullopt;
        return t[1].getIntValue();
    }

    inline Outcome runActivation (const juce::String& key, const juce::String& machine, const juce::File& folder, const Post& post)
    {
        const auto usesIn = [] (const juce::var& reply) { return (int) reply.getProperty ("uses", 0); };

        // 1) look without counting, so a refused key never uses up an activation
        juce::String netErr;
        auto reply = post (false, netErr);
        if (netErr.isNotEmpty()) return { false, netErr, {} };
        const auto before = pendingUses (folder, key, machine);
        const bool alreadyCounted = before.has_value() && usesIn (reply) > *before;
        auto v = evaluate (reply, ! alreadyCounted);
        if (! v.ok) return { false, v.message, {} };

        // 2) count this computer - only once we know the folder can be written
        if (! alreadyCounted)
        {
            const int usesBefore = usesIn (reply);
            if (! folder.createDirectory().wasOk()
                || ! pendingFile (folder).replaceWithText (pendingTag (key, machine) + " " + juce::String (usesBefore)))
                return { false, saveError (folder) + " No activation was used.", {} };

            reply = post (true, netErr);
            if (netErr.isNotEmpty())
            {
                juce::String again;                                // did the count arrive even though the reply didn't?
                reply = post (false, again);
                if (again.isNotEmpty() || usesIn (reply) <= usesBefore) return { false, netErr, {} };
            }
            v = evaluate (reply, false);
            if (! v.ok) { pendingFile (folder).deleteFile(); return { false, v.message, {} }; }
        }

        // 3) save the license; the note stays until that has worked
        Record r;
        r.key = key; r.email = v.email; r.uses = v.uses;
        r.activatedOn = juce::Time::getCurrentTime().formatted ("%Y-%m-%d");
        r.sig = signature (r, machine);
        if (! folder.getChildFile (licenseFileName).replaceWithText (toXml (r, machine)))
            return { false, saveError (folder) + " Please try again - it won't use another activation.", {} };
        pendingFile (folder).deleteFile();
        return { true, "Activated. Thank you for supporting PARTIKL!", r };
    }

    // ---- pirate notice: is this build still doing its job? (never used to lock anything) ----
    // True only for a record that was really signed for this computer.
    inline bool proves (const Record& r, const juce::String& machine)
    {
        return looksLikeKey (r.key) && r.sig.length() == 64 && r.sig == signature (r, machine);
    }

    // Shows the checks a few things they must refuse. An untouched build always passes, whatever the user's licence,
    // files or internet connection are like - so this can't misfire on a real copy.
    inline bool selfCheck()
    {
        Record fake;
        fake.key = "00000000-00000000-00000000-00000000"; fake.email = "nobody"; fake.activatedOn = "2026-01-01";
        const auto wrongComputer = toXml (fake, "a");
        const auto wrongSignature = wrongComputer.replace (signature (fake, "a"), juce::String::repeatedString ("0", 64));
        return ! fromXml (wrongComputer, "b").has_value()
            && ! fromXml (wrongSignature, "a").has_value()
            && ! evaluate (juce::JSON::parse (R"({"success":false,"message":"no"})"), true).ok
            && ! looksLikeKey ("not a key");
    }
}
