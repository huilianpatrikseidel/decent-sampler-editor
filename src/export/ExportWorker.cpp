#include "ExportWorker.h"

#include "BundleExporter.h"

ExportWorker::ExportWorker(ExportType type, const ProjectManager* pm, std::string outputPath,
                           ds::IUiDispatcher* dispatcher)
    : m_type(type), m_pm(pm), m_outputPath(std::move(outputPath)), m_dispatcher(dispatcher) {}

ExportWorker::~ExportWorker() {
    if (m_worker.joinable()) {
        m_worker.join();
    }
}

void ExportWorker::startAsync() {
    if (m_worker.joinable()) m_worker.join();
    m_worker = std::thread([this]() { runSync(); });
}

void ExportWorker::runSync() {
    bool success = false;
    std::string err;

    if (m_type == ExportType::DecentSampler) {
        success = BundleExporter::exportToDecentSampler(m_pm, m_outputPath, err);
    } else if (m_type == ExportType::DecentSamplerPreset) {
        success = BundleExporter::exportToDsPreset(m_pm, m_outputPath, err);
    } else if (m_type == ExportType::SFZ) {
        success = BundleExporter::exportToSfz(m_pm, m_outputPath, err);
    }

    if (m_dispatcher) {
        m_dispatcher->post([this, success, err]() { onFinished.emit(success, err); });
    } else {
        onFinished.emit(success, err);
    }
}
