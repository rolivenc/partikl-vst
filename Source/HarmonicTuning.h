// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#pragma once
#include <array>
#include <cmath>
#include <algorithm>
#include <cstdint>

// Shared, dependency-free tuning maths. Used by the DSP engine AND by the
// editor's spectrum view, so what you see is what the DSP does.
namespace ht
{
    constexpr uint16_t bits() { return 0; }
    template <typename... R>
    constexpr uint16_t bits (int a, R... r) { return (uint16_t) ((1u << a) | bits (r...)); }

    struct ChordDef { const char* group; const char* name; uint16_t mask; bool scale = false; };

    // Saved sessions store the chord by INDEX; PartiklAudioProcessor migrates older sessions by name
    // (see legacyChordNames). If you reorder this table again, bump the processor's stateVer and add a migration.
    inline constexpr ChordDef chordTable[] =
    {
        { "Chromatic", "Chromatic",     0x0FFF },

        { "Major",  "Major",            bits (0, 4, 7) },
        { "Major",  "Major 6",          bits (0, 4, 7, 9) },
        { "Major",  "Maj7",             bits (0, 4, 7, 11) },
        { "Major",  "Dom7",             bits (0, 4, 7, 10) },
        { "Major",  "Add9",             bits (0, 2, 4, 7) },
        { "Major",  "Maj9",             bits (0, 2, 4, 7, 11) },
        { "Major",  "Dom9",             bits (0, 2, 4, 7, 10) },
        { "Major",  "Maj7#11",          bits (0, 4, 6, 7, 11) },
        { "Major",  "Dom7#9",           bits (0, 3, 4, 7, 10) },
        { "Major",  "Dom7b9",           bits (0, 1, 4, 7, 10) },
        { "Major",  "Major Scale",      bits (0, 2, 4, 5, 7, 9, 11), true },
        { "Major",  "Major Pent",       bits (0, 2, 4, 7, 9), true },
        { "Major",  "Lydian",           bits (0, 2, 4, 6, 7, 9, 11), true },
        { "Major",  "Mixolydian",       bits (0, 2, 4, 5, 7, 9, 10), true },

        { "Minor",  "Minor",            bits (0, 3, 7) },
        { "Minor",  "Minor 6",          bits (0, 3, 7, 9) },
        { "Minor",  "Min7",             bits (0, 3, 7, 10) },
        { "Minor",  "MinMaj7",          bits (0, 3, 7, 11) },
        { "Minor",  "Min add9",         bits (0, 2, 3, 7) },
        { "Minor",  "Min9",             bits (0, 2, 3, 7, 10) },
        { "Minor",  "Min11",            bits (0, 2, 3, 5, 7, 10) },
        { "Minor",  "Natural Minor",    bits (0, 2, 3, 5, 7, 8, 10), true },
        { "Minor",  "Minor Pent",       bits (0, 3, 5, 7, 10), true },
        { "Minor",  "Dorian",           bits (0, 2, 3, 5, 7, 9, 10), true },
        { "Minor",  "Phrygian",         bits (0, 1, 3, 5, 7, 8, 10), true },
        { "Minor",  "Harmonic Minor",   bits (0, 2, 3, 5, 7, 8, 11), true },

        { "Extra",  "Power (1-5)",      bits (0, 7) },
        { "Extra",  "Root Only",        bits (0) },
        { "Extra",  "Sus2",             bits (0, 2, 7) },
        { "Extra",  "Sus4",             bits (0, 5, 7) },
        { "Extra",  "7sus4",            bits (0, 5, 7, 10) },
        { "Extra",  "Diminished",       bits (0, 3, 6) },
        { "Extra",  "Dim7",             bits (0, 3, 6, 9) },
        { "Extra",  "Min7b5",           bits (0, 3, 6, 10) },
        { "Extra",  "Augmented",        bits (0, 4, 8) },
        { "Extra",  "Whole Tone",       bits (0, 2, 4, 6, 8, 10), true },
    };
    inline constexpr int numChords = (int) (sizeof (chordTable) / sizeof (chordTable[0]));

    constexpr bool strEq (const char* a, const char* b)
    {
        while (*a != 0 && *a == *b) { ++a; ++b; }
        return *a == *b;
    }
    constexpr int findChord (const char* name)
    {
        for (int i = 0; i < numChords; ++i) if (strEq (chordTable[i].name, name)) return i;
        return -1;
    }
    inline constexpr int chordChromatic = findChord ("Chromatic");
    inline constexpr int chordMajor     = findChord ("Major");
    inline constexpr int chordMinor     = findChord ("Minor");
    static_assert (chordChromatic == 0, "Chromatic must stay index 0 (default)");

    // chord order of PARTIKL builds before the Major / Minor / Extra regroup (stateVer < 2)
    inline const char* const legacyChordNames[] =
    {
        "Major", "Minor", "Sus2", "Sus4", "Diminished", "Augmented", "Power (1-5)", "Root Only",
        "Maj7", "Min7", "Dom7", "MinMaj7", "Min7b5", "Dim7", "7sus4", "Major 6", "Minor 6",
        "Add9", "Min add9", "Maj9", "Min9", "Dom9", "Maj7#11", "Min11", "Dom7#9", "Dom7b9",
        "Major Pent", "Minor Pent", "Dorian", "Phrygian", "Lydian", "Harmonic Minor", "Whole Tone"
    };
    inline constexpr int numLegacyChords = (int) (sizeof (legacyChordNames) / sizeof (legacyChordNames[0]));

    inline const char* const noteNames[12] = { "C", "C#", "D", "D#", "E", "F",
                                               "F#", "G", "G#", "A", "A#", "B" };

    inline float hzToMidi (float hz) noexcept   { return 69.0f + 12.0f * std::log2 (hz * (1.0f / 440.0f)); }
    inline float midiToHz (float midi) noexcept { return 440.0f * std::exp2 ((midi - 69.0f) * (1.0f / 12.0f)); }

    struct TuningSettings
    {
        int root  = 0;               // 0 = C ... 11 = B
        int chord = 0;               // index into chordTable
        bool custom = false;         // custom chord overrides the table
        uint16_t customMask = bits (0, 4, 7);   // ABSOLUTE pitch classes (bit 0 = C), independent of root
        uint16_t mask = chordTable[0].mask;     // relative to root (bit 0 = root)

        void rebuild() noexcept
        {
            chord = std::clamp (chord, 0, numChords - 1);
            root  = std::clamp (root, 0, 11);
            if (custom)
            {
                const uint16_t abs = (customMask & 0x0FFF) != 0 ? (uint16_t) (customMask & 0x0FFF) : (uint16_t) 0x0FFF;
                uint16_t rel = 0;
                for (int j = 0; j < 12; ++j)
                    if ((abs >> ((j + root) % 12)) & 1) rel = (uint16_t) (rel | (1u << j));
                mask = rel;
            }
            else
                mask = chordTable[chord].mask;
        }
        bool isChordNote (int midiNote) const noexcept
        {
            return (mask >> (((midiNote - root) % 12 + 12) % 12)) & 1;
        }
        bool isChordPitchClass (int pc) const noexcept { return isChordNote (pc); }
    };

    // Same answer as nearestChordMidi() below, from a 12-entry table built once per settings change instead of
    // a 24-step search per call (the DSP asks this for every FFT bin of every frame).
    struct NearestChord
    {
        int root = 0;
        int8_t down[12] {}, up[12] {};          // distance to the chord tone at/below and above, by (note - root) mod 12

        void build (const TuningSettings& s) noexcept
        {
            root = s.root;
            for (int pc = 0; pc < 12; ++pc)
            {
                int dn = 12, upv = 13;           // same fallbacks as nearestChordMidi
                for (int c = 0;  c <= 12; ++c) if (s.isChordNote (root + pc - c)) { dn = c; break; }
                for (int c = 1;  c <= 12; ++c) if (s.isChordNote (root + pc + c)) { upv = c; break; }
                down[pc] = (int8_t) dn;
                up[pc]   = (int8_t) upv;
            }
        }
        int nearest (float midi) const noexcept
        {
            const int base = (int) std::floor (midi);
            const int pc = ((base - root) % 12 + 12) % 12;
            const int d = base - down[pc], u = base + up[pc];
            return (midi - (float) d <= (float) u - midi) ? d : u;
        }
    };

    // Nearest chord tone (integer MIDI note, any octave) to a fractional MIDI pitch.
    inline float nearestChordMidi (float midi, const TuningSettings& s) noexcept
    {
        const int base = (int) std::floor (midi);
        int down = base - 12, up = base + 13;
        for (int c = base; c >= base - 12; --c) if (s.isChordNote (c)) { down = c; break; }
        for (int c = base + 1; c <= base + 12; ++c) if (s.isChordNote (c)) { up = c; break; }
        return (midi - (float) down <= (float) up - midi) ? (float) down : (float) up;
    }
}
