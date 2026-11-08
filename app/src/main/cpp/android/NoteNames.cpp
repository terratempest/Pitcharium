#include "NoteNames.h"

namespace pm {

const char* pitchClassName(int pitchClass) {
    static const char* kNames[12] = {"C",  "C#", "D",  "Eb", "E",  "F",
                                     "F#", "G",  "G#", "A",  "Bb", "B"};
    return kNames[((pitchClass % 12) + 12) % 12];
}

std::string noteNameWithOctave(int midiNote) {
    const int octave = midiNote / 12 - 1;
    return std::string(pitchClassName(midiNote % 12)) + std::to_string(octave);
}

}  // namespace pm
