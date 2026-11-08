#include "WavFile.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>

namespace testsig {
namespace {

void put32(std::ofstream& out, uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); }
void put16(std::ofstream& out, uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); }

}  // namespace

bool writeWav16(const std::string& path, const std::vector<float>& samples, int sampleRate) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    const uint32_t dataBytes = static_cast<uint32_t>(samples.size() * 2);
    out.write("RIFF", 4);
    put32(out, 36 + dataBytes);
    out.write("WAVEfmt ", 8);
    put32(out, 16);
    put16(out, 1);  // PCM
    put16(out, 1);  // mono
    put32(out, static_cast<uint32_t>(sampleRate));
    put32(out, static_cast<uint32_t>(sampleRate * 2));
    put16(out, 2);
    put16(out, 16);
    out.write("data", 4);
    put32(out, dataBytes);
    for (float s : samples) {
        const long v = std::lround(std::clamp(s, -1.0f, 32767.0f / 32768.0f) * 32768.0f);
        put16(out, static_cast<uint16_t>(static_cast<int16_t>(v)));
    }
    return static_cast<bool>(out);
}

bool readWav16(const std::string& path, std::vector<float>& samples, int& sampleRate) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    char riff[12];
    if (!in.read(riff, 12) || std::memcmp(riff, "RIFF", 4) || std::memcmp(riff + 8, "WAVE", 4)) {
        return false;
    }
    uint16_t channels = 0;
    uint16_t bits = 0;
    uint16_t format = 0;
    for (;;) {
        char id[4];
        uint32_t size = 0;
        if (!in.read(id, 4) || !in.read(reinterpret_cast<char*>(&size), 4)) return false;
        if (!std::memcmp(id, "fmt ", 4)) {
            std::vector<char> fmt(size);
            in.read(fmt.data(), size);
            std::memcpy(&format, fmt.data(), 2);
            std::memcpy(&channels, fmt.data() + 2, 2);
            uint32_t rate = 0;
            std::memcpy(&rate, fmt.data() + 4, 4);
            sampleRate = static_cast<int>(rate);
            std::memcpy(&bits, fmt.data() + 14, 2);
        } else if (!std::memcmp(id, "data", 4)) {
            if (format != 1 || bits != 16 || channels == 0) return false;
            std::vector<int16_t> raw(size / 2);
            in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(size));
            samples.resize(raw.size() / channels);
            for (size_t i = 0; i < samples.size(); ++i) {
                samples[i] = static_cast<float>(raw[i * channels]) / 32768.0f;
            }
            return true;
        } else {
            in.seekg(size + (size & 1), std::ios::cur);
        }
    }
}

}  // namespace testsig
