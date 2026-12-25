// ixi audio — vertical pitch grid (Lauki dsp/PitchGrid.h; same design as Slicer: Off / Cents / Scale / Harmonic).
// SPDX-License-Identifier: GPL-3.0-or-later
// No JUCE: used by the DSP (audio thread, no allocation) and by the UI.
//
//  - Off:      pads move freely, pitch as positioned.
//  - Cents:    dragged pads stick to the cent tick marks (the old "Snap to Grid"); pitch as positioned.
//  - Scale:    dragged pads stick to the scale's notes, and every pad's sounding pitch is quantised to
//              the nearest scale note. Root = the sample's own pitch (0 st).
//  - Harmonic: same with the harmonic series (h1, h2, h3...) of the lowest pitch of the range.
// Quantised pitches always stay inside the Vertical Pitch Range.
#pragma once

#include <algorithm>
#include <cmath>

namespace ixi
{

enum class PitchGrid { Off = 0, Cents = 1, Scale = 2, Harmonic = 3 };
constexpr int kNumPitchGrids = 4;
inline constexpr const char* kPitchGridIds[kNumPitchGrids]   = { "off", "cents", "scale", "harmonic" };
inline constexpr const char* kPitchGridNames[kNumPitchGrids] = { "Off", "Cents", "Scale", "Harmonic" };

/** Same scales (ids, names, steps) in every app (SonicPen's "Free" is Grid Off). The index is the value of the host
    parameter: new ones go at the end, and the order and the ids never change. From Phrygian on: from ixiQuarks.
    Steps in semitones above the root, ascending, within the octave; they need not be whole (1.2 = 120 cents). */
struct ScaleDef { const char* id; const char* name; double steps[12]; int count; };
inline constexpr ScaleDef kScales[] = {
    { "chromatic", "Chromatic",        { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }, 12 },
    { "major",     "Major",            { 0, 2, 4, 5, 7, 9, 11 }, 7 },
    { "minor",     "Minor",            { 0, 2, 3, 5, 7, 8, 10 }, 7 },
    { "dorian",    "Dorian",           { 0, 2, 3, 5, 7, 9, 10 }, 7 },
    { "lydian",    "Lydian",           { 0, 2, 4, 6, 7, 9, 11 }, 7 },
    { "penta",     "Pentatonic",       { 0, 2, 4, 7, 9 }, 5 },
    { "minpenta",  "Minor pentatonic", { 0, 3, 5, 7, 10 }, 5 },
    { "hirajoshi", "Hirajoshi",        { 0, 2, 3, 7, 8 }, 5 },
    { "whole",     "Whole tone",       { 0, 2, 4, 6, 8, 10 }, 6 },
    { "phrygian",  "Phrygian",         { 0, 1, 3, 5, 7, 8, 10 }, 7 },
    { "spanish",   "Spanish",          { 0, 1, 4, 5, 7, 8, 10 }, 7 },
    { "harmminor", "Harmonic minor",   { 0, 2, 3, 5, 7, 8, 11 }, 7 },
    { "pelog",     "Pelog",            { 0, 1.2, 2.7, 6.7, 7.85 }, 5 },      // tones 1 2 3 5 6 of the average of 39 Javanese gamelans (Kunst, 1949)
    { "iwato",     "Iwato",            { 0, 1, 5, 6, 10 }, 5 },
    { "bhairav",   "Bhairav",          { 0, 1, 4, 5, 7, 8, 11 }, 7 },
    { "diminished", "Diminished",      { 0, 1, 3, 4, 6, 7, 9, 10 }, 8 },     // half - whole
};
constexpr int kNumScales    = (int) (sizeof (kScales) / sizeof (kScales[0]));
constexpr int kDefaultScale = 6;    // Minor pentatonic, as in Slicer and SonicPen
constexpr int kMaxHarmonic  = 64;   // 6 octaves above the lowest pitch: the widest range (-36..+36)

inline PitchGrid pitchGridFromIndex (int g) { return (PitchGrid) std::clamp (g, 0, kNumPitchGrids - 1); }
inline int clampScale (int s) { return std::clamp (s, 0, kNumScales - 1); }

/** Calls fn (double st, bool isRoot) for every note of the scale inside [lo, hi], from the lowest up; the root is the
    sample's own pitch (0 st) and its octaves. For the lines of the grid as well: the notes may lie between semitones,
    so do not go through whole semitones asking which ones belong to the scale. No allocation. */
template <typename Fn>
inline void forEachScaleNote (int scale, double lo, double hi, Fn&& fn)
{
    const auto& sc = kScales[clampScale (scale)];
    const int first = (int) std::floor (lo / 12.0), last = (int) std::floor (hi / 12.0 + 1e-9);
    for (int octave = first; octave <= last; ++octave)
        for (int k = 0; k < sc.count; ++k)
        {
            const double st = octave * 12.0 + sc.steps[k];
            if (st >= lo - 1e-9 && st <= hi + 1e-9) fn (st, k == 0);
        }
}

/** Nearest scale note inside [lo, hi] (on a tie, the upper one).
    If no scale note fits in the range, the nearest whole semitone. */
inline double snapToScale (double st, int scale, double lo, double hi)
{
    double best = 0.0; bool found = false;
    forEachScaleNote (scale, lo, hi, [&] (double note, bool)
    {
        if (! found || std::abs (note - st) <= std::abs (best - st)) { best = note; found = true; }
    });
    if (found) return best;
    const int lowest = (int) std::ceil (lo - 1e-9), highest = (int) std::floor (hi + 1e-9);
    return lowest <= highest ? std::clamp ((int) std::lround (st), lowest, highest) : std::clamp (st, lo, hi);
}

/** Semitones of harmonic h (1, 2, 3...) of the lowest pitch of the range. */
inline double harmonicSemitones (double lo, int h) { return lo + 12.0 * std::log2 ((double) h); }

/** Highest harmonic that fits in the range (72 st -> 64; the default 24 st -> 4). */
inline int harmonicCount (double lo, double hi)
{
    const int n = (int) std::floor (std::exp2 ((hi - lo) / 12.0) + 1e-9);
    return std::clamp (n, 1, kMaxHarmonic);
}

/** Nearest harmonic (in semitones) of the lowest pitch of the range. */
inline double snapToHarmonic (double st, double lo, double hi)
{
    const int n = harmonicCount (lo, hi);
    const double f = std::exp2 ((st - lo) / 12.0);                 // nearest in semitones is floor or ceil of f
    const int a = std::clamp ((int) std::floor (f), 1, n), b = std::clamp ((int) std::ceil (f), 1, n);
    const double sa = harmonicSemitones (lo, a), sb = harmonicSemitones (lo, b);
    return std::abs (sb - st) < std::abs (sa - st) ? sb : sa;
}

/** Step in cents (1200, 600, 300, 100, 50 or 10) between the numbered pitch references of the field: the widest one
    that leaves at least minLabels of them inside [lo + margin, hi - margin], so that some numbers are on screen
    whatever the Pitch Range (the octaves alone vanish when it is narrow). margin: semitones at each end where a
    label does not fit. References are the multiples of the step (0 st = the sample's own pitch).
    Only for a linear axis (lo at the bottom, hi at the top); otherwise count the numbers that fit in pixels through
    the app's own semitone -> y mapping (as Slicer). */
inline int pitchLabelStepCents (double lo, double hi, double margin = 0.0, int minLabels = 3)
{
    for (int step : { 1200, 600, 300, 100, 50 })
    {
        const int first = (int) std::ceil ((lo + margin) * 100.0 / step - 1e-6);
        const int last = (int) std::floor ((hi - margin) * 100.0 / step + 1e-6);
        if (last - first + 1 >= minLabels) return step;
    }
    return 10;
}

/** The pitch that sounds: Scale / Harmonic quantise it, Off / Cents leave it as positioned. */
inline double quantisePitch (PitchGrid grid, int scale, double st, double lo, double hi)
{
    if (grid == PitchGrid::Scale)    return snapToScale (st, scale, lo, hi);
    if (grid == PitchGrid::Harmonic) return snapToHarmonic (st, lo, hi);
    return st;
}

} // namespace ixi
