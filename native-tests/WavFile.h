// 16-bit PCM mono WAV read/write, for saving test signals (oracle input) and loading recordings.
#pragma once

#include <string>
#include <vector>

namespace testsig {

bool writeWav16(const std::string& path, const std::vector<float>& samples, int sampleRate);

// Reads a PCM16 WAV (mono, or the first channel). Returns false on unsupported formats.
bool readWav16(const std::string& path, std::vector<float>& samples, int& sampleRate);

}  // namespace testsig
