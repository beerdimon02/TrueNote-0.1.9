#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

namespace tn
{
struct Range { const char* name; float lo, hi; };
inline const Range ranges[] = {
    { "Soprano (C4-C6)", 250.f, 1100.f }, { "Mezzo-Soprano (A3-A5)", 210.f, 920.f },
    { "Alto (F3-F5)", 165.f, 740.f },     { "Countertenor (E3-E5)", 155.f, 700.f },
    { "Tenor (C3-C5)", 123.f, 560.f },    { "Baritone (A2-A4)", 104.f, 470.f },
    { "Bass (E2-E4)", 75.f, 350.f },      { "All voices", 65.f, 1100.f } };

struct Scale { const char* name; int mask; };
constexpr int m (std::initializer_list<int> l) { int r = 0; for (int i : l) r |= 1 << i; return r; }
inline const Scale scales[] = {
    { "Major", m({0,2,4,5,7,9,11}) },            { "Natural Minor", m({0,2,3,5,7,8,10}) },
    { "Chromatic", 0xfff },                      { "Harmonic Minor", m({0,2,3,5,7,8,11}) },
    { "Melodic Minor", m({0,2,3,5,7,9,11}) },    { "Dorian", m({0,2,3,5,7,9,10}) },
    { "Phrygian", m({0,1,3,5,7,8,10}) },         { "Lydian", m({0,2,4,6,7,9,11}) },
    { "Mixolydian", m({0,2,4,5,7,9,10}) },       { "Locrian", m({0,1,3,5,6,8,10}) },
    { "Major Pentatonic", m({0,2,4,7,9}) },      { "Minor Pentatonic", m({0,3,5,7,10}) },
    { "Blues", m({0,3,5,6,7,10}) },              { "Major Blues", m({0,2,3,4,7,9}) },
    { "Harmonic Major", m({0,2,4,5,7,8,11}) },   { "Double Harmonic", m({0,1,4,5,7,8,11}) },
    { "Phrygian Dominant", m({0,1,4,5,7,8,10}) },{ "Lydian Dominant", m({0,2,4,6,7,9,10}) },
    { "Hungarian Minor", m({0,2,3,6,7,8,11}) },  { "Altered", m({0,1,3,4,6,8,10}) },
    { "Whole Tone", m({0,2,4,6,8,10}) },         { "Diminished (H-W)", m({0,1,3,4,6,7,9,10}) },
    { "Diminished (W-H)", m({0,2,3,5,6,8,9,11}) },{ "Augmented", m({0,3,4,7,8,11}) },
    { "Bebop Major", m({0,2,4,5,7,8,9,11}) },    { "Bebop Dominant", m({0,2,4,5,7,9,10,11}) } };

inline bool inScale (int note, int key, int mask) { return (mask >> ((note - key + 1200) % 12)) & 1; }

inline int nearestNote (float midi, int key, int mask)
{
    int best = juce::roundToInt (midi); float bd = 1.0e9f;
    for (int n = (int) midi - 6; n <= (int) midi + 7; ++n)
        if (inScale (n, key, mask) && std::abs (n - midi) < bd) { bd = std::abs (n - midi); best = n; }
    return best;
}

// Semitones for a harmony interval. degree: 1 = unison ... 8 = octave.
inline int harmonyOffset (int note, int key, int mask, int degree, bool above)
{
    if (degree == 1) return 0;
    if (degree == 8) return above ? 12 : -12;
    int count = 0; for (int i = 0; i < 12; ++i) count += (mask >> i) & 1;
    if (count != 7 || ! inScale (note, key, mask))   // non 7-note scales: major-scale distances
    {
        static const int up[] = { 0,0,2,4,5,7,9,11 }, down[] = { 0,0,1,3,5,7,8,10 };
        return above ? up[degree] : -down[degree];
    }
    int n = note, steps = degree - 1;
    while (steps > 0) { n += above ? 1 : -1; if (inScale (n, key, mask)) --steps; }
    return n - note;
}
}
