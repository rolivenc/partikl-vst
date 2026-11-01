// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once

// ---- Gumroad licensing setup --------------------------------------------------------------------------------------
// 1. On Gumroad: edit the PARTIKL product -> Content / Settings -> turn on "Generate a unique license key per sale".
// 2. In that same License key section Gumroad shows the product's ID - paste it into gumroadProductId below.
// 3. Put the public product page URL into storeUrl (shown as "Buy PARTIKL" on the activation screen).
// The product ID is not secret: Gumroad's verify endpoint only answers whether a key belongs to that product.
namespace LicenseConfig
{
    inline constexpr const char* gumroadProductId = "";                 // e.g. "SDGgCnivv6gTTHfVRfUBxQ=="
    inline constexpr const char* storeUrl         = "";                 // e.g. "https://soundkiller.gumroad.com/l/partikl"
    inline constexpr const char* libraryUrl       = "https://app.gumroad.com/library";   // where buyers find their key again
    inline constexpr const char* verifyEndpoint   = "https://api.gumroad.com/v2/licenses/verify";

    inline constexpr int maxComputers = 3;      // activations allowed per key (Gumroad counts them in "uses")
    inline constexpr int timeoutMs    = 15000;
}
