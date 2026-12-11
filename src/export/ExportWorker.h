#pragma once

#include <string>
#include <thread>

#include "common/Signal.h"
#include "common/UiDispatcher.h"
#include "core/ProjectManager.h"
#include "../transpilers/TranspilersLibExport.h"

class TRANSPILERSLIB_EXPORT ExportWorker {
public:
    enum class ExportType {
        DecentSampler,
        DecentSamplerPreset,
        SFZ
    };

    ExportWorker(ExportType type, const ProjectManager* pm, std::string outputPath,
                 ds::IUiDispatcher* dispatcher = nullptr);
    ~ExportWorker();

    ExportWorker(const ExportWorker&) = delete;
    ExportWorker& operator=(const ExportWorker&) = delete;

    void startAsync();
    void runSync();

    ds::Signal<bool, std::string> onFinished;

private:
    ExportType m_type;
    const ProjectManager* m_pm;
    std::string m_outputPath;
    ds::IUiDispatcher* m_dispatcher{nullptr};
    std::thread m_worker;
};
