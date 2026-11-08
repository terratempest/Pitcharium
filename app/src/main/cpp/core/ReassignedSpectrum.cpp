#include "ReassignedSpectrum.h"

#include "pffft.h"

namespace pm {
namespace {

float* allocateAligned(int count) {
    return static_cast<float*>(pffft_aligned_malloc(static_cast<size_t>(count) * sizeof(float)));
}

// Unpacks PFFFT's ordered real output (r0, r_{N/2}, re1, im1, ...) into N/2+1 complex bins,
// scaled by 1/N.
void unpack(const float* ordered, int n, float scale, std::vector<float>& re,
            std::vector<float>& im) {
    const int half = n / 2;
    re[0] = ordered[0] * scale;
    im[0] = 0.0f;
    re[static_cast<size_t>(half)] = ordered[1] * scale;
    im[static_cast<size_t>(half)] = 0.0f;
    for (int k = 1; k < half; ++k) {
        re[static_cast<size_t>(k)] = ordered[2 * k] * scale;
        im[static_cast<size_t>(k)] = ordered[2 * k + 1] * scale;
    }
}

}  // namespace

ReassignedSpectrum::ReassignedSpectrum(std::shared_ptr<const DetectorTables> tables)
    : tables_(std::move(tables)) {
    const int n = tables_->windowSamples;
    input_ = allocateAligned(n);
    spectrum_ = allocateAligned(n);
    derivative_ = allocateAligned(n + 4);  // Hann path stores N/2+1 complex values
    work_ = allocateAligned(n);
    const size_t bins = static_cast<size_t>(tables_->spectrumBins);
    xRe_.assign(bins, 0.0f);
    xIm_.assign(bins, 0.0f);
    dRe_.assign(bins, 0.0f);
    dIm_.assign(bins, 0.0f);
}

ReassignedSpectrum::~ReassignedSpectrum() {
    pffft_aligned_free(input_);
    pffft_aligned_free(spectrum_);
    pffft_aligned_free(derivative_);
    pffft_aligned_free(work_);
}

void ReassignedSpectrum::computeGaussian(const float* frame) {
    // orig 0x14CD64: X = FFT(x * g), D = FFT(x * dg).
    const int n = tables_->windowSamples;
    const float scale = 1.0f / static_cast<float>(n);
    const float* g = tables_->gaussianWindow.data();
    const float* dg = tables_->gaussianDerivativeWindow.data();

    for (int i = 0; i < n; ++i) input_[i] = frame[i] * g[i];
    pffft_transform_ordered(tables_->fftSetup(), input_, spectrum_, work_, PFFFT_FORWARD);
    unpack(spectrum_, n, scale, xRe_, xIm_);

    for (int i = 0; i < n; ++i) input_[i] = frame[i] * dg[i];
    pffft_transform_ordered(tables_->fftSetup(), input_, derivative_, work_, PFFFT_FORWARD);
    unpack(derivative_, n, scale, dRe_, dIm_);
}

void ReassignedSpectrum::computeHann(const float* frame) {
    // orig 0x14AF1C: S = FFT(x); X[k] = (S[k-1] + 2 S[k] + S[k+1]) / 4 (plus signs because
    // the frame is half-rotated); D[k] = C S[k-1] + A S[k+1].
    // Outside 0..N/2, S[-1] = conj S[1] and S[N/2+1] = conj S[N/2-1].
    const int n = tables_->windowSamples;
    const int half = n / 2;
    const float scale = 1.0f / static_cast<float>(n);

    for (int i = 0; i < n; ++i) input_[i] = frame[i];
    pffft_transform_ordered(tables_->fftSetup(), input_, spectrum_, work_, PFFFT_FORWARD);
    // Raw S into dRe_/dIm_ temporarily.
    std::vector<float>& sRe = dRe_;
    std::vector<float>& sIm = dIm_;
    unpack(spectrum_, n, scale, sRe, sIm);

    const float aRe = tables_->hannNextCoefficient.real();
    const float aIm = tables_->hannNextCoefficient.imag();
    const float cRe = tables_->hannPreviousCoefficient.real();
    const float cIm = tables_->hannPreviousCoefficient.imag();

    // Neighbour access with the conjugate rule at the edges.
    auto previous = [&](int k, float& re, float& im) {
        if (k == 0) {
            re = sRe[1];
            im = -sIm[1];
        } else {
            re = sRe[static_cast<size_t>(k - 1)];
            im = sIm[static_cast<size_t>(k - 1)];
        }
    };
    auto next = [&](int k, float& re, float& im) {
        if (k == half) {
            re = sRe[static_cast<size_t>(half - 1)];
            im = -sIm[static_cast<size_t>(half - 1)];
        } else {
            re = sRe[static_cast<size_t>(k + 1)];
            im = sIm[static_cast<size_t>(k + 1)];
        }
    };

    for (int k = 0; k <= half; ++k) {
        float pRe, pIm, nRe, nIm;
        previous(k, pRe, pIm);
        next(k, nRe, nIm);
        const float kRe = sRe[static_cast<size_t>(k)];
        const float kIm = sIm[static_cast<size_t>(k)];
        if (k == 0) {
            xRe_[0] = (kRe + sRe[1]) * 0.5f;
            xIm_[0] = 0.0f;
        } else if (k == half) {
            xRe_[static_cast<size_t>(half)] = (sRe[static_cast<size_t>(half - 1)] + kRe) * 0.5f;
            xIm_[static_cast<size_t>(half)] = 0.0f;
        } else {
            xRe_[static_cast<size_t>(k)] = (pRe + 2.0f * kRe + nRe) * 0.25f;
            xIm_[static_cast<size_t>(k)] = (pIm + 2.0f * kIm + nIm) * 0.25f;
        }
        // D[k] = C * S[k-1] + A * S[k+1]. S lives in dRe_/dIm_, so D goes to scratch first.
        derivative_[2 * k] = cRe * pRe - cIm * pIm + aRe * nRe - aIm * nIm;
        derivative_[2 * k + 1] = cRe * pIm + cIm * pRe + aRe * nIm + aIm * nRe;
    }
    for (int k = 0; k <= half; ++k) {
        dRe_[static_cast<size_t>(k)] = derivative_[2 * k];
        dIm_[static_cast<size_t>(k)] = derivative_[2 * k + 1];
    }
}

void ReassignedSpectrum::compute(const float* frame, std::vector<float>& power,
                                 std::vector<float>& frequencyBins) {
    if (tables_->settings.windowType == WindowType::Gaussian) {
        computeGaussian(frame);
    } else {
        computeHann(frame);
    }
    const int bins = tables_->spectrumBins;
    const float n = static_cast<float>(tables_->windowSamples);
    for (int k = 0; k < bins; ++k) {
        const float re = xRe_[static_cast<size_t>(k)];
        const float im = xIm_[static_cast<size_t>(k)];
        const float p = re * re + im * im;
        power[static_cast<size_t>(k)] = p;
        if (p > 0.0f) {
            // orig 0x156068: cross = im*dre - re*dim = Im(X conj D)
            const float cross = im * dRe_[static_cast<size_t>(k)] - re * dIm_[static_cast<size_t>(k)];
            frequencyBins[static_cast<size_t>(k)] = static_cast<float>(k) + n * cross / p;
        } else {
            frequencyBins[static_cast<size_t>(k)] = 0.0f;
        }
    }
}

}  // namespace pm
