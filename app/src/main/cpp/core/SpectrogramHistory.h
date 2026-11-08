// Ring of pitch-class columns shown by the Pitch Spectrogram (orig texture adapter 0xD481C).
// 256 columns x 384 rows; one column per analysis result; the newest column is written at
// `nextColumn() - 1`. Intensities are 8-bit (the original's output was RGBA8).
#pragma once

#include <cstdint>
#include <vector>

#include "PitchConstants.h"

namespace pm {

class SpectrogramHistory {
public:
    static constexpr int kColumns = kSpectrogramColumns;  // 256
    static constexpr int kRows = kPitchClassBins;         // 384: row r = pitch class r/32 - 0.5

    SpectrogramHistory();

    // orig 0xD42B4: write one column, then advance the ring index.
    void pushColumn(const float* profile);  // kRows values in 0..1

    void clear();

    int nextColumn() const { return nextColumn_; }
    // Row-major bytes: row r occupies [r*kColumns, (r+1)*kColumns).
    const uint8_t* pixels() const { return pixels_.data(); }

    // Columns written since the last call, oldest first (for incremental GPU upload).
    // Returns the count and the first column index; counts above kColumns mean "all".
    int takeDirtyColumns(int& firstColumn);

private:
    std::vector<uint8_t> pixels_;
    int nextColumn_ = 0;
    int dirtyCount_ = 0;
    int dirtyFirst_ = 0;
};

}  // namespace pm
