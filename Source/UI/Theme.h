// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <BinaryData.h>

// PARTIKL theme: carbon-black / graphite, Poppins type, tight corner radii.
namespace Theme
{
    using juce::Colour;

    const Colour carbon   { 0xff08080a };
    const Colour panelTop { 0xff212328 };
    const Colour panelBot { 0xff131417 };
    const Colour recess   { 0xff0b0c0e };
    const Colour text     { 0xffe9ebef };
    const Colour dim      { 0xff8a8e98 };
    const Colour faint    { 0xff4a4d55 };
    const Colour warn     { 0xffffb454 };
    const Colour pointer  { 0xfff4f6fa };    // the one indicator colour shared by every knob

    // tight, consistent corner radii
    constexpr float rPanel = 8.0f;           // modules, popups
    constexpr float rCtl   = 5.0f;           // buttons, selectors, segmented controls
    constexpr float rSmall = 3.0f;           // grips, chips, list rows

    // spectral dot gradient (3 tones): low -> mid -> high frequencies
    const Colour specLow  { 0xffff4f87 };    // hot pink
    const Colour specMid  { 0xff8f6bff };    // violet
    const Colour specHigh { 0xff3fe3d0 };    // aqua

    // one colour per knob
    const Colour cDepth   { 0xffff4f87 };
    const Colour cRange   { 0xffffa94d };
    const Colour cFocus   { 0xffb5e35a };
    const Colour cSpread  { 0xff3fe3d0 };
    const Colour cEnv     { 0xff4aa8ff };
    const Colour cTone    { 0xff9b7bff };
    const Colour cRing    { 0xffe06bff };
    const Colour cShimmer { 0xffdff3ff };
    const Colour cSize    { 0xff7fe0ff };
    const Colour cDensity { 0xffffd36b };
    const Colour cMix     { 0xffe9ebef };
    const Colour cOut     { 0xffa7adb8 };

    inline Colour spectral (float t)
    {
        t = juce::jlimit (0.0f, 1.0f, t);
        return t < 0.5f ? specLow.interpolatedWith (specMid, t * 2.0f)
                        : specMid.interpolatedWith (specHigh, (t - 0.5f) * 2.0f);
    }

    // ---- shared assets ------------------------------------------------------------------------------------------
    // Typefaces, logo images and sprite caches. These used to be function-local statics. A static juce::Image or
    // Typeface lives until the plugin DLL is unloaded, and on Windows that happens AFTER JUCE and the graphics device
    // have shut down, so the host crashed while closing a project that contained PARTIKL. They now live in a
    // SharedResourcePointer held by the editor: built with the first editor, released on the message thread when the
    // last editor closes. (EditorContent keeps one alive for as long as any PARTIKL window exists.)

    // Pre-baked dot sprites (core + diffused glow): 24 spectral colour bins + 1 grey, 3 size classes.
    // Drawing one sprite per dot is much cheaper than gradients/ellipses per dot every frame.
    struct DotSprites
    {
        static constexpr int numColours = 25, numSizes = 3;
        static constexpr int sizePx[numSizes] = { 14, 24, 36 };
        juce::Image img[numColours][numSizes];

        DotSprites()
        {
            const float coreR[numSizes] = { 0.9f, 1.5f, 2.2f };
            for (int c = 0; c < numColours; ++c)
                for (int z = 0; z < numSizes; ++z)
                {
                    const int S = sizePx[z];
                    const Colour col = c == numColours - 1 ? Colour (0xff767a84) : spectral ((float) c / (float) (numColours - 2));
                    juce::Image im (juce::Image::ARGB, S, S, true);
                    const float mid = ((float) S - 1.0f) * 0.5f;
                    for (int y = 0; y < S; ++y)
                        for (int x = 0; x < S; ++x)
                        {
                            const float dist = std::sqrt (((float) x - mid) * ((float) x - mid) + ((float) y - mid) * ((float) y - mid));
                            const float d = dist / (mid + 0.5f);
                            const float glow = d >= 1.0f ? 0.0f : 0.40f * std::pow (1.0f - d, 2.4f);
                            const float core = juce::jlimit (0.0f, 1.0f, (coreR[z] + 0.6f - dist) / 1.2f) * 0.95f;
                            im.setPixelAt (x, y, col.withAlpha (juce::jmax (glow, core)));
                        }
                    img[c][z] = im;
                }
        }
    };

    struct Assets
    {
        struct Scaled { const void* key; int w, h; juce::Image img; };

        juce::Typeface::Ptr faces[4];
        juce::Image mark, logo, glow, carbon;      // header wordmark, about-panel logo, soft round glow (alpha only), carbon twill tile
        DotSprites dots;
        std::vector<Scaled> scaled;                // smoothScaled() cache

        Assets()
        {
            faces[0] = juce::Typeface::createSystemTypefaceFor (BinaryData::PoppinsLight_ttf,   (size_t) BinaryData::PoppinsLight_ttfSize);
            faces[1] = juce::Typeface::createSystemTypefaceFor (BinaryData::PoppinsRegular_ttf, (size_t) BinaryData::PoppinsRegular_ttfSize);
            faces[2] = juce::Typeface::createSystemTypefaceFor (BinaryData::PoppinsMedium_ttf,  (size_t) BinaryData::PoppinsMedium_ttfSize);
            faces[3] = juce::Typeface::createSystemTypefaceFor (BinaryData::PoppinsBold_ttf,    (size_t) BinaryData::PoppinsBold_ttfSize);

            mark = juce::ImageCache::getFromMemory (BinaryData::partikl_mark_png, BinaryData::partikl_mark_pngSize);
            logo = juce::ImageCache::getFromMemory (BinaryData::partikl_logo_png, BinaryData::partikl_logo_pngSize);

            glow = juce::Image (juce::Image::ARGB, 64, 64, true);
            for (int y = 0; y < 64; ++y)
                for (int x = 0; x < 64; ++x)
                {
                    const float d = std::sqrt (((float) x - 31.5f) * ((float) x - 31.5f) + ((float) y - 31.5f) * ((float) y - 31.5f)) / 31.5f;
                    const float a = d >= 1.0f ? 0.0f : std::pow (1.0f - d, 2.4f);
                    glow.setPixelAt (x, y, juce::Colour::fromFloatRGBA (1.0f, 1.0f, 1.0f, a));
                }

            carbon = juce::Image (juce::Image::RGB, 8, 8, false);
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x)
                {
                    const bool lighter = (((x / 4) + (y / 4)) & 1) == 0;
                    int v = 9 + (lighter ? 5 : 0);
                    if (lighter  && (((x + y) & 3) == 1)) v += 3;
                    if (!lighter && (((x - y) & 3) == 1)) v += 2;
                    carbon.setPixelAt (x, y, juce::Colour::fromRGB ((juce::uint8) v, (juce::uint8) v, (juce::uint8) (v + 1)));
                }
        }
    };

    // Valid while an editor (EditorContent::themeAssets) is alive - every caller is editor paint / layout code.
    inline Assets& assets() { juce::SharedResourcePointer<Assets> a; return *a; }

    // Poppins is embedded, so the text looks identical on every machine.
    enum Weight { light = 0, regular = 1, medium = 2, bold = 3 };
    inline juce::Typeface::Ptr typeface (Weight w) { return assets().faces[(int) w]; }

    inline juce::Font font (float h, Weight w)  { return juce::Font (juce::FontOptions (typeface (w)).withHeight (h)); }
    inline juce::Font font (float h, bool emphasis = false) { return font (h, emphasis ? medium : regular); }

    // Downscale in 2x steps first: a single big downscale aliases badly and made the logo look crunchy.
    inline juce::Image smoothScaled (const juce::Image& src, int w, int h)
    {
        auto& cache = assets().scaled;
        for (auto& e : cache) if (e.key == src.getPixelData().get() && e.w == w && e.h == h) return e.img;
        juce::Image cur = src;
        while (cur.getWidth() > w * 2 && cur.getHeight() > h * 2)
            cur = cur.rescaled (cur.getWidth() / 2, cur.getHeight() / 2, juce::Graphics::mediumResamplingQuality);
        cur = cur.rescaled (w, h, juce::Graphics::highResamplingQuality);
        if (cache.size() > 8) cache.erase (cache.begin());
        cache.push_back ({ src.getPixelData().get(), w, h, cur });
        return cur;
    }

    inline const juce::Image& logoMark() { return assets().mark; }    // wordmark + particle wave (header)
    inline const juce::Image& logo()     { return assets().logo; }

    inline float textWidth (const juce::Font& f, const juce::String& s)
    {
        juce::GlyphArrangement ga;
        ga.addLineOfText (f, s, 0.0f, 0.0f);
        return ga.getBoundingBox (0, -1, true).getWidth();
    }

    // letter-spaced text (the Fusion-X look for captions)
    inline void drawSpaced (juce::Graphics& g, const juce::String& s, juce::Rectangle<float> r,
                            juce::Justification j, float spacing, const juce::Font& f)
    {
        g.setFont (f);
        float total = 0.0f;
        juce::Array<float> w;
        for (int i = 0; i < s.length(); ++i)
        {
            const float cw = textWidth (f, s.substring (i, i + 1)) + (s[i] == ' ' ? f.getHeight() * 0.18f : 0.0f);
            w.add (cw);
            total += cw + (i < s.length() - 1 ? spacing : 0.0f);
        }
        float x = j.testFlags (juce::Justification::horizontallyCentred) ? r.getCentreX() - total * 0.5f
                : j.testFlags (juce::Justification::right) ? r.getRight() - total : r.getX();
        for (int i = 0; i < s.length(); ++i)
        {
            g.drawText (s.substring (i, i + 1), juce::Rectangle<float> (x - 2.0f, r.getY(), w[i] + 4.0f, r.getHeight()),
                        juce::Justification::centred, false);
            x += w[i] + spacing;
        }
    }

    // soft round glow used for dots (white, alpha only) - tinted at draw time
    inline const juce::Image& glowSprite()  { return assets().glow; }

    // carbon-fibre twill tile
    inline const juce::Image& carbonTile()  { return assets().carbon; }

    inline float easeOut (float t) { t = juce::jlimit (0.0f, 1.0f, t); return 1.0f - std::pow (1.0f - t, 3.0f); }

    inline const DotSprites& dotSprites() { return assets().dots; }

    inline juce::String fmtHz (float hz)
    {
        return hz >= 1000.0f ? juce::String (hz / 1000.0f, 2) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
    }
}
