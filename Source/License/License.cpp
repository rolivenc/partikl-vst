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
    String machine;                           // guarded by lock: this computer's hash, as used for `record`
    std::atomic<bool> gateSkipped { false };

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

static void readLicenceFile()                 // call with the lock held
{
    const auto f = LicenseCore::licenseFile();
    machine = LicenseCore::machineHash();
    const auto r = f.existsAsFile() ? LicenseCore::fromXml (f.loadFileAsString(), machine) : std::nullopt;
    if (r) record = *r;
    state.store (r ? 1 : 0);
}

void License::load()
{
    if (state.load() != -1) return;
    const ScopedLock sl (lock);
    if (state.load() == -1) readLicenceFile();
}

bool License::recheck()
{
    if (isActivated()) return true;
    const ScopedLock sl (lock);
    if (! isActivated()) readLicenceFile();
    return isActivated();
}

bool License::isActivated() noexcept { return state.load (std::memory_order_relaxed) == 1; }

bool License::looksModified()
{
    if (gateSkipped.load()) return true;
    const bool claimsActivated = isActivated();       // read first: the record is complete before this can become true
    if (claimsActivated)
    {
        const ScopedLock sl (lock);
        if (! LicenseCore::proves (record, machine)) return true;
    }
    return ! LicenseCore::selfCheck();
}

void License::noteProcessing (int& blocksWithoutLicence) noexcept
{
    // unlicensed audio never gets this far in an untouched build; many blocks in a row = the gate was removed
    if (state.load (std::memory_order_relaxed) == 1) blocksWithoutLicence = 0;
    else if (++blocksWithoutLicence == 200) gateSkipped.store (true);
}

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

    const auto thisMachine = LicenseCore::machineHash();
    const auto out = LicenseCore::runActivation (key, thisMachine, LicenseCore::licenseFile().getParentDirectory(),
        [&] (bool increment, String& networkError) { return post (key, increment, shouldStop, setActiveStream, networkError); });

    if (out.ok)
    {
        const ScopedLock sl (lock);
        record = out.record;
        machine = thisMachine;
        state.store (1);
    }
    return { out.ok, out.message };
}

void License::removeFromThisComputer()
{
    const ScopedLock sl (lock);
    LicenseCore::licenseFile().deleteFile();
    record = {};
    state.store (0);
}
