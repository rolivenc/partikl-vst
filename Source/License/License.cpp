// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#include "License.h"

#ifndef JucePlugin_VersionString
 #define JucePlugin_VersionString "dev"
#endif

using namespace juce;

namespace
{
    std::atomic<int> state { -1 };            // -1 = not read yet, 0 = not activated, 1 = activated
    CriticalSection lock;
    LicenseCore::Record record;               // guarded by lock

    var post (const String& key, bool increment, const std::function<bool()>& shouldStop,
              const std::function<void (WebInputStream*)>& setActiveStream, String& networkError)
    {
        const auto url = URL (LicenseConfig::verifyEndpoint)
                            .withParameter ("product_id", LicenseConfig::gumroadProductId)
                            .withParameter ("license_key", key)
                            .withParameter ("increment_uses_count", increment ? "true" : "false");

        WebInputStream stream (url, true);    // parameters go in the POST body
        stream.withConnectionTimeout (LicenseConfig::timeoutMs)
              .withExtraHeaders ("Accept: application/json\r\nUser-Agent: PARTIKL/" JucePlugin_VersionString);
        setActiveStream (&stream);
        const bool connected = ! shouldStop() && stream.connect (nullptr);
        const auto body = connected && ! shouldStop() ? stream.readEntireStreamAsString() : String();
        setActiveStream (nullptr);

        if (shouldStop()) { networkError = "Cancelled."; return {}; }
        if (! connected || body.isEmpty())
        {
            networkError = "Couldn't reach Gumroad. Check your internet connection and try again.";
            return {};
        }
        auto json = JSON::parse (body);
        if (! json.isObject()) networkError = "Unexpected reply from Gumroad (HTTP " + String (stream.getStatusCode()) + "). Please try again.";
        return json;
    }
}

void License::load()
{
    if (state.load() != -1) return;
    const ScopedLock sl (lock);
    if (state.load() != -1) return;
    const auto f = LicenseCore::licenseFile();
    const auto r = f.existsAsFile() ? LicenseCore::fromXml (f.loadFileAsString(), LicenseCore::machineHash()) : std::nullopt;
    if (r) record = *r;
    state.store (r ? 1 : 0);
}

bool License::isActivated() noexcept { return state.load (std::memory_order_relaxed) == 1; }

LicenseCore::Record License::current()
{
    const ScopedLock sl (lock);
    return isActivated() ? record : LicenseCore::Record {};
}

License::Outcome License::activate (const String& rawKey, std::function<bool()> shouldStop,
                                    std::function<void (WebInputStream*)> setActiveStream)
{
    const auto key = LicenseCore::normaliseKey (rawKey);
    if (String (LicenseConfig::gumroadProductId).isEmpty())
        return { false, "Activation isn't set up in this build yet (missing Gumroad product ID)." };
    if (! LicenseCore::looksLikeKey (key))
        return { false, "That doesn't look like a license key. Copy it from your Gumroad receipt." };

    // 1) check without counting, so a refused key never uses up an activation
    String netErr;
    auto json = post (key, false, shouldStop, setActiveStream, netErr);
    if (netErr.isNotEmpty()) return { false, netErr };
    auto v = LicenseCore::evaluate (json, true);
    if (! v.ok) return { false, v.message };

    // 2) count this computer
    json = post (key, true, shouldStop, setActiveStream, netErr);
    if (netErr.isNotEmpty()) return { false, netErr };
    v = LicenseCore::evaluate (json, false);
    if (! v.ok) return { false, v.message };

    LicenseCore::Record r;
    r.key = key;
    r.email = v.email;
    r.uses = v.uses;
    r.activatedOn = Time::getCurrentTime().formatted ("%Y-%m-%d");

    const auto f = LicenseCore::licenseFile();
    if (! f.getParentDirectory().createDirectory().wasOk()
        || ! f.replaceWithText (LicenseCore::toXml (r, LicenseCore::machineHash())))
        return { false, "Activated, but the license file couldn't be saved to " + f.getParentDirectory().getFullPathName() + "." };

    {
        const ScopedLock sl (lock);
        record = r;
        state.store (1);
    }
    return { true, "Activated. Thank you for supporting PARTIKL!" };
}

void License::removeFromThisComputer()
{
    const ScopedLock sl (lock);
    LicenseCore::licenseFile().deleteFile();
    record = {};
    state.store (0);
}
