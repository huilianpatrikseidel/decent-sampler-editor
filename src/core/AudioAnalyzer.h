#pragma once

#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "common/Signal.h"
#include "common/UiDispatcher.h"
#include "CoreLibExport.h"

class CORELIB_EXPORT AudioAnalyzer {
public:
    explicit AudioAnalyzer(ds::IUiDispatcher* dispatcher = nullptr);
    ~AudioAnalyzer();

    AudioAnalyzer(const AudioAnalyzer&) = delete;
    AudioAnalyzer& operator=(const AudioAnalyzer&) = delete;

    void setDispatcher(ds::IUiDispatcher* dispatcher) noexcept { m_dispatcher = dispatcher; }

    void detectPitchAsync(const std::string& filepath);
    void findBestLoopAsync(const std::string& filepath, double searchStartPercent = 0.3, double searchEndPercent = 0.9);
    void cancel();

    /// Synchronous helpers (useful for tests & direct calls).
    [[nodiscard]] static double computeYin(const std::vector<float>& buffer, int sampleRate,
                                           const std::atomic<bool>* cancelFlag = nullptr);

    ds::Signal<std::string, int, double> onPitchDetected;
    ds::Signal<std::string> onPitchDetectionFailed;
    ds::Signal<std::string, double, double> onLoopDetected;
    ds::Signal<std::string> onLoopDetectionFailed;

private:
    void postOrRun(std::function<void()> fn);
    void detectPitchWorker(std::string filepath);
    void findLoopWorker(std::string filepath, double startPct, double endPct);

    ds::IUiDispatcher* m_dispatcher{nullptr};
    std::thread m_workerThread;
    std::atomic<bool> m_cancelFlag{false};
};
