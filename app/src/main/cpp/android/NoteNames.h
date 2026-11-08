// Note naming. Default spelling "3#/2b": C C# D Eb E F F# G G# A Bb B
// (one of the original's two noteNamesV2 options).
#pragma once

#include <string>

namespace pm {

// Pitch class name for 0..11 (0 = C).
const char* pitchClassName(int pitchClass);

// "A4", "C#3", ... for a MIDI note number (69 = A4).
std::string noteNameWithOctave(int midiNote);

}  // namespace pm
