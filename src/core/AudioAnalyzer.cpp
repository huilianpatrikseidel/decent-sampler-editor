#include "AudioAnalyzer.h"

#include <algorithm>
#include <cmath>

#include "common/Utf8.h"
#include "thirdparty/miniaudio/miniaudio.h"

AudioAnalyzer::AudioAnalyzer(ds::IUiDispatcher* dispatcher) : m_dispatcher(dispatcher) {}

AudioAnalyzer::~AudioAnalyzer() {
    cancel();
}

void AudioAnalyzer::cancel() {
    m_cancelFlag.store(true, std::memory_order_release);
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }
}

void AudioAnalyzer::postOrRun(std::function<void()> fn) {
    if (m_dispatcher) m_dispatcher->post(std::move(fn));
    else if (fn) fn();
}

void AudioAnalyzer::detectPitchAsync(const std::string& filepath) {
    cancel();
    m_cancelFlag.store(false, std::memory_order_release);
    m_workerThread = std::thread(&AudioAnalyzer::detectPitchWorker, this, filepath);
}

void AudioAnalyzer::findBestLoopAsync(const std::string& filepath, double startPct, double endPct) {
    cancel();
    m_cancelFlag.store(false, std::memory_order_release);
    m_workerThread = std::thread(&AudioAnalyzer::findLoopWorker, this, filepath, startPct, endPct);
}

void AudioAnalyzer::detectPitchWorker(std::string filepath) {
    ma_decoder decoder{};
    ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 1, 0);

#if defined(_WIN32)
    const std::wstring wpath = ds::toWide(filepath);
    const ma_result result = ma_decoder_init_file_w(wpath.c_str(), &config, &decoder);
#else
    const ma_result result = ma_decoder_init_file(filepath.c_str(), &config, &decoder);
#endif

    if (result != MA_SUCCESS) {
        postOrRun([this, filepath]() { onPitchDetectionFailed.emit(filepath); });
        return;
    }

    ma_uint64 totalFrames = 0;
    ma_decoder_get_length_in_pcm_frames(&decoder, &totalFrames);
    const int sampleRate = static_cast<int>(decoder.outputSampleRate);

    if (totalFrames == 0) {
        ma_decoder_uninit(&decoder);
        postOrRun([this, filepath]() { onPitchDetectionFailed.emit(filepath); });
        return;
    }

    std::vector<float> buffer(static_cast<size_t>(totalFrames));
    ma_uint64 framesRead = 0;
    ma_decoder_read_pcm_frames(&decoder, buffer.data(), totalFrames, &framesRead);
    ma_decoder_uninit(&decoder);
    buffer.resize(static_cast<size_t>(framesRead));

    size_t peakIndex = 0;
    float maxAmp = 0.0f;
    for (size_t i = 0; i < buffer.size(); ++i) {
        const float amp = std::abs(buffer[i]);
        if (amp > maxAmp) {
            maxAmp = amp;
            peakIndex = i;
        }
    }

    constexpr size_t kWindowSize = 8192;
    size_t startIndex = (peakIndex > 512) ? (peakIndex - 512) : 0;
    const size_t copyCount = std::min(kWindowSize, buffer.size() - startIndex);
    if (copyCount < 1024) {
        postOrRun([this, filepath]() { onPitchDetectionFailed.emit(filepath); });
        return;
    }

    std::vector<float> analysisWindow(buffer.begin() + static_cast<std::ptrdiff_t>(startIndex),
                                      buffer.begin() + static_cast<std::ptrdiff_t>(startIndex + copyCount));

    const double freq = computeYin(analysisWindow, sampleRate, &m_cancelFlag);
    if (m_cancelFlag.load(std::memory_order_acquire)) return;

    if (freq > 0.0) {
        const int midiNote = static_cast<int>(std::round(69.0 + 12.0 * std::log2(freq / 440.0)));
        postOrRun([this, filepath, midiNote, freq]() {
            onPitchDetected.emit(filepath, midiNote, freq);
        });
    } else {
        postOrRun([this, filepath]() { onPitchDetectionFailed.emit(filepath); });
    }
}

double AudioAnalyzer::computeYin(const std::vector<float>& buffer, int sampleRate,
                                 const std::atomic<bool>* cancelFlag) {
    const int yinBufferLength = static_cast<int>(buffer.size() / 2);
    if (yinBufferLength < 4 || sampleRate <= 0) return -1.0;

    std::vector<double> yinBuffer(static_cast<size_t>(yinBufferLength), 0.0);

    for (int tau = 1; tau < yinBufferLength; ++tau) {
        if (cancelFlag && cancelFlag->load(std::memory_order_acquire)) return -1.0;
        double sum = 0.0;
        for (int i = 0; i < yinBufferLength; ++i) {
            const double delta = static_cast<double>(buffer[static_cast<size_t>(i)]) -
                                 static_cast<double>(buffer[static_cast<size_t>(i + tau)]);
            sum += delta * delta;
        }
        yinBuffer[static_cast<size_t>(tau)] = sum;
    }

    yinBuffer[0] = 1.0;
    double runningSum = 0.0;
    for (int tau = 1; tau < yinBufferLength; ++tau) {
        if (cancelFlag && cancelFlag->load(std::memory_order_acquire)) return -1.0;
        runningSum += yinBuffer[static_cast<size_t>(tau)];
        yinBuffer[static_cast<size_t>(tau)] = (runningSum > 1e-12)
            ? (yinBuffer[static_cast<size_t>(tau)] * tau / runningSum)
            : 1.0;
    }

    int tauEstimate = -1;
    constexpr double kThreshold = 0.15;
    for (int tau = 2; tau < yinBufferLength; ++tau) {
        if (yinBuffer[static_cast<size_t>(tau)] < kThreshold) {
            while (tau + 1 < yinBufferLength &&
                   yinBuffer[static_cast<size_t>(tau + 1)] < yinBuffer[static_cast<size_t>(tau)]) {
                ++tau;
            }
            tauEstimate = tau;
            break;
        }
    }

    if (tauEstimate == -1) {
        tauEstimate = 2;
        double minVal = yinBuffer[2];
        for (int tau = 3; tau < yinBufferLength; ++tau) {
            if (yinBuffer[static_cast<size_t>(tau)] < minVal) {
                minVal = yinBuffer[static_cast<size_t>(tau)];
                tauEstimate = tau;
            }
        }
        if (minVal > 0.5) return -1.0;
    }

    double betterTau = static_cast<double>(tauEstimate);
    if (tauEstimate > 0 && tauEstimate < yinBufferLength - 1) {
        const double s0 = yinBuffer[static_cast<size_t>(tauEstimate - 1)];
        const double s1 = yinBuffer[static_cast<size_t>(tauEstimate)];
        const double s2 = yinBuffer[static_cast<size_t>(tauEstimate + 1)];
        const double denom = 2.0 * (2.0 * s1 - s2 - s0);
        if (std::abs(denom) > 1e-12) {
            betterTau = tauEstimate + (s2 - s0) / denom;
        }
    }

    return (betterTau > 1e-6) ? (static_cast<double>(sampleRate) / betterTau) : -1.0;
}

void AudioAnalyzer::findLoopWorker(std::string filepath, double startPct, double endPct) {
    ma_decoder decoder{};
    ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 1, 44100);

#if defined(_WIN32)
    const std::wstring wpath = ds::toWide(filepath);
    const ma_result result = ma_decoder_init_file_w(wpath.c_str(), &config, &decoder);
#else
    const ma_result result = ma_decoder_init_file(filepath.c_str(), &config, &decoder);
#endif

    if (result != MA_SUCCESS) {
        postOrRun([this, filepath]() { onLoopDetectionFailed.emit(filepath); });
        return;
    }

    ma_uint64 totalFrames = 0;
    ma_decoder_get_length_in_pcm_frames(&decoder, &totalFrames);
    std::vector<float> buffer(static_cast<size_t>(totalFrames));
    ma_uint64 framesRead = 0;
    ma_decoder_read_pcm_frames(&decoder, buffer.data(), totalFrames, &framesRead);
    ma_decoder_uninit(&decoder);

    if (framesRead < 44100) {
        postOrRun([this, filepath]() { onLoopDetectionFailed.emit(filepath); });
        return;
    }

    const size_t total = static_cast<size_t>(framesRead);
    const size_t searchStart = std::max<size_t>(1, static_cast<size_t>(total * startPct));
    const size_t searchEnd = std::min<size_t>(total - 1, static_cast<size_t>(total * endPct));
    if (searchEnd <= searchStart + 1024) {
        postOrRun([this, filepath]() { onLoopDetectionFailed.emit(filepath); });
        return;
    }
    const size_t midPoint = searchStart + (searchEnd - searchStart) / 2;

    std::vector<size_t> zcStarts;
    std::vector<size_t> zcEnds;
    for (size_t i = searchStart; i < midPoint; ++i) {
        if (buffer[i - 1] <= 0.0f && buffer[i] > 0.0f) zcStarts.push_back(i);
    }
    for (size_t i = midPoint; i < searchEnd; ++i) {
        if (buffer[i - 1] <= 0.0f && buffer[i] > 0.0f) zcEnds.push_back(i);
    }

    if (zcStarts.empty() || zcEnds.empty()) {
        postOrRun([this, filepath]() { onLoopDetectionFailed.emit(filepath); });
        return;
    }

    constexpr size_t kMaxCandidates = 100;
    auto subsample = [](std::vector<size_t>& vec) {
        if (vec.size() <= kMaxCandidates) return;
        std::vector<size_t> sub;
        sub.reserve(kMaxCandidates);
        const size_t step = std::max<size_t>(1, vec.size() / kMaxCandidates);
        for (size_t i = 0; i < vec.size(); i += step) sub.push_back(vec[i]);
        vec = std::move(sub);
    };
    subsample(zcStarts);
    subsample(zcEnds);

    size_t bestStart = 0;
    size_t bestEnd = 0;
    double minSad = 1e18;
    constexpr size_t kWindow = 512;

    for (size_t startCand : zcStarts) {
        if (m_cancelFlag.load(std::memory_order_acquire)) return;
        if (startCand + kWindow >= buffer.size()) continue;

        for (size_t endCand : zcEnds) {
            if (endCand + kWindow >= buffer.size() || endCand <= startCand) continue;
            double sad = 0.0;
            for (size_t w = 0; w < kWindow; ++w) {
                sad += std::abs(static_cast<double>(buffer[startCand + w]) -
                                static_cast<double>(buffer[endCand + w]));
            }
            const double length = static_cast<double>(endCand - startCand);
            const double score = sad / (length * 0.01);
            if (score < minSad) {
                minSad = score;
                bestStart = startCand;
                bestEnd = endCand;
            }
        }
    }

    if (bestStart > 0 && bestEnd > bestStart) {
        const double loopStartPct = static_cast<double>(bestStart) / static_cast<double>(total);
        const double loopEndPct = static_cast<double>(bestEnd) / static_cast<double>(total);
        postOrRun([this, filepath, loopStartPct, loopEndPct]() {
            onLoopDetected.emit(filepath, loopStartPct, loopEndPct);
        });
    } else {
        postOrRun([this, filepath]() { onLoopDetectionFailed.emit(filepath); });
    }
}
