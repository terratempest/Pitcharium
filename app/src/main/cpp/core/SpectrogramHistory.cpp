#include "SpectrogramHistory.h"

#include <algorithm>

namespace pm {

SpectrogramHistory::SpectrogramHistory()
    : pixels_(static_cast<size_t>(kColumns) * kRows, 0) {}

void SpectrogramHistory::pushColumn(const float* profile) {
    // orig 0xD42B4 shades rgb = colour * sample >> 15 with no clamp. Here the intensity is
    // stored and the colour is applied when drawing (see docs deviations D3).
    for (int row = 0; row < kRows; ++row) {
        const float value = std::clamp(profile[row], 0.0f, 1.0f);
        pixels_[static_cast<size_t>(row) * kColumns + nextColumn_] =
            static_cast<uint8_t>(value * 255.0f + 0.5f);
    }
    if (dirtyCount_ == 0) dirtyFirst_ = nextColumn_;
    ++dirtyCount_;
    nextColumn_ = (nextColumn_ + 1) % kColumns;
}

void SpectrogramHistory::clear() {
    std::fill(pixels_.begin(), pixels_.end(), 0);
    nextColumn_ = 0;
    dirtyFirst_ = 0;
    dirtyCount_ = kColumns + 1;
}

int SpectrogramHistory::takeDirtyColumns(int& firstColumn) {
    firstColumn = dirtyFirst_;
    const int count = dirtyCount_;
    dirtyCount_ = 0;
    return count;
}

}  // namespace pm
