#include "FrameAnalyzer.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cmath>

namespace pm {
namespace {

// orig 0x18DE38: power-of-two block scaling so the positive peak lies in [0.5, 1).
// Values are in units where 1.0 = int16 full scale (32767). Matters where a later step
// compares against an absolute threshold (the harmonic mapper's amp > 3).
void blockFloat(std::vector<float>& v) {
    float peak = 0.0f;
    for (float x : v) peak = std::max(peak, x);
    if (!(peak > 0.0f)) return;
    int exponent = 0;
    std::frexp(peak, &exponent);  // peak = m * 2^exponent, m in [0.5, 1)
    const float scale = std::ldexp(1.0f, -exponent);
    for (float& x : v) x *= scale;
}

// orig 0x18C864: scale so the positive peak is 1 (all-nonpositive input becomes zeros).
void normalizePositivePeak(std::vector<float>& v) {
    float peak = 0.0f;
    for (float x : v) peak = std::max(peak, x);
    if (!(peak > 0.0f)) {
        std::fill(v.begin(), v.end(), 0.0f);
        return;
    }
    const float scale = 1.0f / peak;
    for (float& x : v) x *= scale;
}

// orig 0x18CB18: subtract a 256-bin moving mean, clamped at zero. The window is
// x[i-128 .. i+127]; the first and last 128 bins use the first / last full window.
void subtractBackground(const std::vector<float>& in, std::vector<float>& out) {
    const int length = static_cast<int>(in.size());
    const int window = kBackgroundWindowBins;
    const int half = window / 2;
    const float inverse = 1.0f / static_cast<float>(window);
    double sum = 0.0;
    for (int i = 0; i < window; ++i) sum += in[static_cast<size_t>(i)];
    const float firstMean = static_cast<float>(sum) * inverse;
    for (int i = 0; i < half; ++i) {
        out[static_cast<size_t>(i)] = std::max(0.0f, in[static_cast<size_t>(i)] - firstMean);
    }
    for (int i = half; i < length - half; ++i) {
        out[static_cast<size_t>(i)] =
            std::max(0.0f, in[static_cast<size_t>(i)] - static_cast<float>(sum) * inverse);
        sum -= in[static_cast<size_t>(i - half)];
        sum += in[static_cast<size_t>(i + half)];
    }
    // After the loop the window is x[length-256 .. length-1].
    const float lastMean = static_cast<float>(sum) * inverse;
    for (int i = length - half; i < length; ++i) {
        out[static_cast<size_t>(i)] = std::max(0.0f, in[static_cast<size_t>(i)] - lastMean);
    }
}

inline float interpolate(const float* x, int index, float fraction) {
    return x[index] + fraction * (x[index + 1] - x[index]);
}

}  // namespace

FrameAnalyzer::FrameAnalyzer(std::shared_ptr<const DetectorTables> tables)
    : tables_(std::move(tables)), spectrum_(tables_) {
    const size_t n = static_cast<size_t>(tables_->windowSamples);
    const size_t bins = static_cast<size_t>(tables_->spectrumBins);
    normalizedFrame_.assign(n, 0.0f);
    power_.assign(bins, 0.0f);
    frequencyBins_.assign(bins, 0.0f);
    pitchPosition_.assign(bins, -1.0f);
    weightedPower_.assign(bins, 0.0f);
    weightedMagnitude_.assign(bins, 0.0f);
    spreadWorkspace_.assign(kPitchBins + 32, 0.0f);
    magnitudeOnPitchAxis_.assign(kPitchBins, 0.0f);
    magnitudeAboveBackground_.assign(kPitchBins, 0.0f);
    harmonicMinimaSalience_.assign(kPitchBins, 0.0f);
    scratch_.assign(kPitchBins, 0.0f);
    harmonicRows_.assign(static_cast<size_t>(kHarmonicCount) * kPitchBins, 0.0f);
    laterRow_.assign(kPitchBins, 0.0f);
    minimaRow_.assign(kPitchBins, 0.0f);
}

void FrameAnalyzer::analyze(const float* frame, AnalysisResult& out) {
    const DetectorTables& t = *tables_;
    const int n = t.windowSamples;
    const int bins = t.spectrumBins;

    // 1. orig 0x18CAEC: normalize the frame to peak 1; input_scale restores the level later.
    float peak = 0.0f;
    for (int i = 0; i < n; ++i) peak = std::max(peak, std::fabs(frame[i]));
    float inputScale = 1.0f;
    if (peak > 0.0f) {
        inputScale = std::min(peak, 1.0f);
        const float gain = peak < 1.0f ? 1.0f / peak : 1.0f;
        for (int i = 0; i < n; ++i) normalizedFrame_[static_cast<size_t>(i)] = frame[i] * gain;
    } else {
        std::fill(normalizedFrame_.begin(), normalizedFrame_.end(), 0.0f);
    }

    // 2. Window, FFT and reassignment (orig 0x156068).
    spectrum_.compute(normalizedFrame_.data(), power_, frequencyBins_);

    // 3. Pitch-axis position of each bin (orig 0x156AD0). DC is never mapped.
    const double hzPerBin = static_cast<double>(t.metrics.sampleRateHz) / n;
    pitchPosition_[0] = -1.0f;
    for (int k = 1; k < bins; ++k) {
        const float f = frequencyBins_[static_cast<size_t>(k)];
        pitchPosition_[static_cast<size_t>(k)] =
            f > 0.0f ? t.pitchPositionOfHz(f * hzPerBin) : -1.0f;
    }

    // 4-5. stage14 = bf(power) * a[k]; energy from the weighted power at the original level.
    double weightedSum = 0.0;
    for (int k = 0; k < bins; ++k) {
        weightedSum += static_cast<double>(power_[static_cast<size_t>(k)]) *
                       t.binWeights[static_cast<size_t>(k)];
        weightedPower_[static_cast<size_t>(k)] = power_[static_cast<size_t>(k)];
    }
    blockFloat(weightedPower_);
    for (int k = 0; k < bins; ++k) weightedPower_[static_cast<size_t>(k)] *= t.binWeights[static_cast<size_t>(k)];
    out.energy = static_cast<float>(
        std::clamp(static_cast<double>(inputScale) * inputScale * weightedSum, 0.0, 1.0));

    // 6. stage20 = norm(bf(sqrt(power)) * sqrt(a[k])).
    for (int k = 0; k < bins; ++k) {
        weightedMagnitude_[static_cast<size_t>(k)] = std::sqrt(power_[static_cast<size_t>(k)]);
    }
    blockFloat(weightedMagnitude_);
    for (int k = 0; k < bins; ++k) {
        weightedMagnitude_[static_cast<size_t>(k)] *= t.sqrtBinWeights[static_cast<size_t>(k)];
    }
    normalizePositivePeak(weightedMagnitude_);

    // 7. stage2c: power spread onto the pitch axis (orig 0x15A2B8), block-float.
    spreadOntoPitchAxis(weightedPower_, out.powerOnPitchAxis);
    blockFloat(out.powerOnPitchAxis);

    // 8. stage38: plain harmonic sum (orig 0x14DF8C), block-float, not normalized.
    positiveHarmonicSum(out.powerOnPitchAxis, out.harmonicSumOfPower);
    blockFloat(out.harmonicSumOfPower);

    // 9. stage44: magnitude spread onto the pitch axis.
    spreadOntoPitchAxis(weightedMagnitude_, magnitudeOnPitchAxis_);
    blockFloat(magnitudeOnPitchAxis_);

    // 10. stage50 = norm(background-subtracted stage44).
    subtractBackground(magnitudeOnPitchAxis_, magnitudeAboveBackground_);
    normalizePositivePeak(magnitudeAboveBackground_);

    // 11. Confidence (orig 0x18B4D4): 30 dB gate on the frame level.
    {
        const double level = std::min(std::sqrt(static_cast<double>(out.energy)) * 100.0, 1.0);
        double confidence = 0.0;
        if (level > 0.0) {
            const double db = 20.0 * std::log10(level);
            confidence = std::max(0.0, (db + kConfidenceRangeDb) / kConfidenceRangeDb);
        }
        out.confidence = static_cast<float>(confidence);
    }

    // 12. stage5c = bf(stage50 + 64 * minima(stage50)) * compensation (orig 0x14E004).
    harmonicMinima(magnitudeAboveBackground_, harmonicMinimaSalience_);
    blockFloat(harmonicMinimaSalience_);
    for (int j = 0; j < kPitchBins; ++j) {
        harmonicMinimaSalience_[static_cast<size_t>(j)] *= t.compensation[static_cast<size_t>(j)];
    }

    // 13. stage68 = norm(background-subtracted stage5c): the main salience curve.
    subtractBackground(harmonicMinimaSalience_, out.salience);
    normalizePositivePeak(out.salience);

    // 14-15. stage74 / stage80: subharmonic suppression (orig 0x14E1F0, shift 4 and 1).
    subtractSubharmonics(out.salience, 16.0f, out.salienceMinusSubharmonicsStrong);
    normalizePositivePeak(out.salienceMinusSubharmonicsStrong);
    subtractSubharmonics(out.salience, 2.0f, out.salienceMinusSubharmonics);
    normalizePositivePeak(out.salienceMinusSubharmonics);

    // 16-18. Octave fold of stage80 into one octave (orig 0x14FAA8 fold).
    std::fill(out.pitchClassProfile.begin(), out.pitchClassProfile.end(), 0.0f);
    for (int octave = 0; octave < kOctaveCount; ++octave) {
        const float* source = out.salienceMinusSubharmonics.data() + octave * kPitchClassBins;
        for (int i = 0; i < kPitchClassBins; ++i) {
            out.pitchClassProfile[static_cast<size_t>(i)] =
                std::max(out.pitchClassProfile[static_cast<size_t>(i)], source[i]);
        }
    }
    normalizePositivePeak(out.pitchClassProfile);
    for (int i = 0; i < kPitchClassBins; ++i) {
        out.pitchClassProfileDimmed[static_cast<size_t>(i)] =
            out.pitchClassProfile[static_cast<size_t>(i)] * out.confidence;
    }
    // stage8c (stage80 x confidence) has no known consumer and is not computed.

    // 19. Note salience (orig 0x14D814), 96 notes, normalized.
    noteSalience(out.salience, out.noteSalience);
    normalizePositivePeak(out.noteSalience);

    // 20. Chroma: sum of note salience over octaves, normalized.
    std::fill(out.chroma.begin(), out.chroma.end(), 0.0f);
    for (int k = 0; k < kNoteCount; ++k) {
        out.chroma[static_cast<size_t>(k % 12)] += out.noteSalience[static_cast<size_t>(k)];
    }
    normalizePositivePeak(out.chroma);
}

void FrameAnalyzer::spreadOntoPitchAxis(const std::vector<float>& amplitudes,
                                        std::vector<float>& out) {
    // orig 0x15A08C: each FFT bin with a valid position and amplitude above 3 (int16 units)
    // adds amp/4 times a 16-tap Gaussian kernel centred on its position. The position is
    // quantized to 1/4096 bin (round half up).
    const DetectorTables& t = *tables_;
    std::fill(spreadWorkspace_.begin(), spreadWorkspace_.end(), 0.0f);
    constexpr float kThreshold = 3.0f / 32767.0f;
    constexpr int kWorkspaceOffset = 16;  // workspace index of pitch bin 0
    const int bins = t.spectrumBins;
    for (int k = 0; k < bins; ++k) {
        const float position = pitchPosition_[static_cast<size_t>(k)];
        const float amplitude = amplitudes[static_cast<size_t>(k)];
        if (position < 0.0f || amplitude <= kThreshold) continue;
        const long long q = static_cast<long long>(std::floor(position * 4096.0f + 0.5f));
        const int whole = static_cast<int>(q >> 12);
        const int phase = static_cast<int>(q & 4095);
        const float coefficient = amplitude * 0.25f;
        const float* kernel = t.spreadKernel.data() + static_cast<size_t>(phase) * DetectorTables::kSpreadTaps;
        float* target = spreadWorkspace_.data() + kWorkspaceOffset + whole - 7;
        for (int tap = 0; tap < DetectorTables::kSpreadTaps; ++tap) {
            const int index = kWorkspaceOffset + whole - 7 + tap;
            if (index >= 0 && index < static_cast<int>(spreadWorkspace_.size())) {
                target[tap] += coefficient * kernel[tap];
            }
        }
    }
    std::copy(spreadWorkspace_.begin() + kWorkspaceOffset,
              spreadWorkspace_.begin() + kWorkspaceOffset + kPitchBins, out.begin());
}

void FrameAnalyzer::positiveHarmonicSum(const std::vector<float>& in,
                                        std::vector<float>& out) const {
    // orig 0x14DF8C: sum of the input at the first Nf[i] harmonic positions (unweighted).
    // Harmonic k applies to bin i exactly when i + floor(off_k) < P - 1 (the offsets grow with
    // k, so that is the same as k < Nf[i]). Looping harmonic by harmonic over contiguous bins
    // keeps the per-bin summation order (k ascending) and lets the compiler vectorize.
    const DetectorTables& t = *tables_;
    const float* x = in.data();
    float* sum = out.data();
    std::fill(out.begin(), out.end(), 0.0f);
    for (int k = 0; k < kHarmonicCount; ++k) {
        const int index = t.harmonicOffsetIndex[static_cast<size_t>(k)];
        const float frac = t.harmonicOffsetFrac[static_cast<size_t>(k)];
        const int limit = kPitchBins - 1 - index;
        const float* base = x + index;
        for (int i = 0; i < limit; ++i) sum[i] += base[i] + frac * (base[i + 1] - base[i]);
    }
}

void FrameAnalyzer::harmonicMinima(const std::vector<float>& in, std::vector<float>& out) {
    // orig 0x14E004 / WeightedMinima: w_k = c_k * x(i + off_k);
    // M(i) = sum_{r < N-1} min(w_r, sum_{j > r, gcd(r+1, j+1) = 1, j < N} w_j);
    // out = x + 64 * M.
    //
    // Computed harmonic by harmonic: row k holds w_k for every bin (0 where harmonic k does
    // not apply, i.e. k >= Nf[i]). Because the input is non-negative, rows that do not apply
    // contribute min(0, .) = 0 and the r = N-1 term is min(w, 0) = 0, so running every r over
    // every bin gives exactly the original's sum.
    //
    // Most of a frame is empty above the background, so each row also records which blocks of
    // bins can be non-zero. Skipped work only ever adds zero or takes min(0, .), and the
    // summation order per bin is unchanged, so the result is bit-for-bit the same.
    constexpr int kBlockBins = 64;
    constexpr int kBlocks = kPitchBins / kBlockBins;
    const DetectorTables& t = *tables_;
    const float* x = in.data();

    uint64_t inputBlocks = 0;
    for (int b = 0; b < kBlocks; ++b) {
        const float* block = x + b * kBlockBins;
        float total = 0.0f;
        for (int i = 0; i < kBlockBins; ++i) total += block[i];
        if (total > 0.0f) inputBlocks |= uint64_t{1} << b;
    }

    std::array<uint64_t, kHarmonicCount> rowBlocks{};
    for (int k = 0; k < kHarmonicCount; ++k) {
        float* row = harmonicRows_.data() + static_cast<size_t>(k) * kPitchBins;
        const int index = t.harmonicOffsetIndex[static_cast<size_t>(k)];
        const float frac = t.harmonicOffsetFrac[static_cast<size_t>(k)];
        const float weight = t.harmonicWeights[static_cast<size_t>(k)];
        const int limit = kPitchBins - 1 - index;
        const float* base = x + index;
        for (int i = 0; i < limit; ++i) row[i] = weight * (base[i] + frac * (base[i + 1] - base[i]));
        for (int i = std::max(limit, 0); i < kPitchBins; ++i) row[i] = 0.0f;
        // A block of this row reads input bins that span at most two input blocks.
        const int shift = index / kBlockBins;
        rowBlocks[static_cast<size_t>(k)] = (inputBlocks >> shift) | (inputBlocks >> (shift + 1));
    }

    float* minima = minimaRow_.data();
    float* later = laterRow_.data();
    std::fill(minimaRow_.begin(), minimaRow_.end(), 0.0f);
    for (int r = 0; r + 1 < kHarmonicCount; ++r) {
        const auto& partners = t.coprimeLater[static_cast<size_t>(r)];
        if (partners.empty()) continue;
        const float* own = harmonicRows_.data() + static_cast<size_t>(r) * kPitchBins;
        for (uint64_t pending = rowBlocks[static_cast<size_t>(r)]; pending != 0;
             pending &= pending - 1) {
            const int first = std::countr_zero(pending) * kBlockBins;
            const uint64_t bit = pending & (~pending + 1);
            std::fill(later + first, later + first + kBlockBins, 0.0f);
            bool any = false;
            for (int j : partners) {
                if ((rowBlocks[static_cast<size_t>(j)] & bit) == 0) continue;
                any = true;
                const float* row = harmonicRows_.data() + static_cast<size_t>(j) * kPitchBins;
                for (int i = first; i < first + kBlockBins; ++i) later[i] += row[i];
            }
            if (!any) continue;
            for (int i = first; i < first + kBlockBins; ++i) {
                minima[i] += std::min(own[i], later[i]);
            }
        }
    }
    for (int i = 0; i < kPitchBins; ++i) out[static_cast<size_t>(i)] = x[i] + 64.0f * minima[i];
}

void FrameAnalyzer::subtractSubharmonics(const std::vector<float>& in, float gain,
                                         std::vector<float>& out) {
    // orig 0x14E1F0 / NegativeWeightedSum: y = max(0, x - gain * sum_{h=2..Nb} c_h x(i - off_h)).
    // Subharmonic k applies to bin i exactly when i >= ceil(off_k) (same as k < Nb[i]).
    const DetectorTables& t = *tables_;
    const float* x = in.data();
    float* sum = laterRow_.data();
    std::fill(laterRow_.begin(), laterRow_.end(), 0.0f);
    for (int k = 1; k < kHarmonicCount; ++k) {
        const int ceilOffset = t.harmonicOffsetCeil[static_cast<size_t>(k)];
        const float frac = t.harmonicOffsetFrac[static_cast<size_t>(k)];
        const float weight = t.harmonicWeights[static_cast<size_t>(k)];
        if (ceilOffset >= kPitchBins) continue;
        const float* base = x - ceilOffset;  // base[i] = x[i - ceil(off)]
        if (frac == 0.0f) {
            for (int i = ceilOffset; i < kPitchBins; ++i) sum[i] += weight * base[i];
        } else {
            // i - off = (i - ceil) + (1 - frac)
            const float f = 1.0f - frac;
            for (int i = ceilOffset; i < kPitchBins; ++i) {
                sum[i] += weight * (base[i] + f * (base[i + 1] - base[i]));
            }
        }
    }
    for (int i = 0; i < kPitchBins; ++i) {
        out[static_cast<size_t>(i)] = std::max(0.0f, x[i] - gain * sum[i]);
    }
}

void FrameAnalyzer::noteSalience(const std::vector<float>& in, std::vector<float>& out) const {
    // orig 0x14D814: for each 32-bin note block, an edge-weighted mean is subtracted and the
    // excess is weighted by a triangle centred on the note.
    const DetectorTables& t = *tables_;
    for (int note = 0; note < kNoteCount; ++note) {
        const float* block = in.data() + note * kBinsPerSemitone;
        float mean = 0.0f;
        for (int j = 0; j < kBinsPerSemitone; ++j) mean += block[j] * t.noteEdges[static_cast<size_t>(j)];
        float value = 0.0f;
        for (int j = 0; j < kBinsPerSemitone; ++j) {
            value += std::max(block[j] - mean, 0.0f) * t.noteTriangle[static_cast<size_t>(j)];
        }
        out[static_cast<size_t>(note)] = value;
    }
}

}  // namespace pm
