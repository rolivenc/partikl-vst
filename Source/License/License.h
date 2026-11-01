// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <juce_core/juce_core.h>
#include "LicenseCore.h"

// Process-wide licence state shared by every PARTIKL instance.
namespace License
{
    // Reads the licence file once per process (cheap afterwards). Call from the message thread.
    void load();

    // Real-time safe: a single atomic load. False until load() has found a valid licence.
    bool isActivated() noexcept;

    // Who the licence belongs to (empty when not activated). Message thread.
    LicenseCore::Record current();

    // One online activation. BLOCKING (network): run it on a background thread.
    // On success the licence file is written and isActivated() becomes true for every instance.
    // shouldStop lets the caller abort; the stream pointer lets the caller cancel a blocked read.
    struct Outcome { bool ok = false; juce::String message; };
    Outcome activate (const juce::String& key, std::function<bool()> shouldStop,
                      std::function<void (juce::WebInputStream*)> setActiveStream);

    // Removes the licence from this computer only (Gumroad's activation count is not changed).
    void removeFromThisComputer();
}
