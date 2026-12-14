#include "AppSettings.h"

#include <nlohmann/json.hpp>

#include "common/PlatformPaths.h"
#include "common/Utf8.h"

AppSettings& AppSettings::instance() {
    static AppSettings s;
    return s;
}

AppSettings::AppSettings() {
    loadLocked();
}

std::string AppSettings::settingsFilePath() const {
    return ds::joinPath(ds::configDir(), "settings.json");
}

void AppSettings::reload() {
    std::lock_guard lock(m_mutex);
    loadLocked();
}

void AppSettings::loadLocked() {
    std::string raw;
    if (!ds::readFileText(settingsFilePath(), raw)) return;

    const auto doc = nlohmann::json::parse(raw, nullptr, false);
    if (!doc.is_object()) return;

    if (doc.contains("audio") && doc["audio"].is_object()) {
        const auto& a = doc["audio"];
        m_audioDeviceId = a.value("deviceId", std::string{});
        m_sampleRate = a.value("sampleRate", 44100);
        m_bufferSize = a.value("bufferSize", 0);
    }
    if (doc.contains("midi") && doc["midi"].is_object()) {
        m_midiPortIndex = doc["midi"].value("portIndex", 0);
    }
    if (doc.contains("appearance") && doc["appearance"].is_object()) {
        m_theme = ds::toLowerAscii(doc["appearance"].value("theme", std::string("dark")));
        m_language = doc["appearance"].value("language", std::string("system"));
    }
    if (doc.contains("updates") && doc["updates"].is_object()) {
        m_autoCheckUpdates = doc["updates"].value("autoCheck", true);
        m_skippedUpdateVersion = doc["updates"].value("skippedVersion", std::string{});
    }
}

void AppSettings::saveLocked() const {
    nlohmann::json doc = {
        {"audio", {
            {"deviceId", m_audioDeviceId},
            {"sampleRate", m_sampleRate},
            {"bufferSize", m_bufferSize}
        }},
        {"midi", {
            {"portIndex", m_midiPortIndex}
        }},
        {"appearance", {
            {"theme", m_theme},
            {"language", m_language}
        }},
        {"updates", {
            {"autoCheck", m_autoCheckUpdates},
            {"skippedVersion", m_skippedUpdateVersion}
        }}
    };
    ds::writeFileText(settingsFilePath(), doc.dump(2));
}

std::string AppSettings::audioDeviceId() const {
    std::lock_guard lock(m_mutex);
    return m_audioDeviceId;
}

void AppSettings::setAudioDeviceId(std::string_view id) {
    std::lock_guard lock(m_mutex);
    m_audioDeviceId = std::string(id);
    saveLocked();
}

int AppSettings::sampleRate() const {
    std::lock_guard lock(m_mutex);
    return m_sampleRate;
}

void AppSettings::setSampleRate(int rate) {
    std::lock_guard lock(m_mutex);
    m_sampleRate = rate;
    saveLocked();
}

int AppSettings::bufferSize() const {
    std::lock_guard lock(m_mutex);
    return m_bufferSize;
}

void AppSettings::setBufferSize(int size) {
    std::lock_guard lock(m_mutex);
    m_bufferSize = size;
    saveLocked();
}

int AppSettings::midiPortIndex() const {
    std::lock_guard lock(m_mutex);
    return m_midiPortIndex;
}

void AppSettings::setMidiPortIndex(int index) {
    std::lock_guard lock(m_mutex);
    m_midiPortIndex = index;
    saveLocked();
}

std::string AppSettings::theme() const {
    std::lock_guard lock(m_mutex);
    return m_theme;
}

void AppSettings::setTheme(std::string_view themeName) {
    std::lock_guard lock(m_mutex);
    m_theme = ds::toLowerAscii(themeName);
    saveLocked();
}

std::string AppSettings::language() const {
    std::lock_guard lock(m_mutex);
    return m_language;
}

void AppSettings::setLanguage(std::string_view lang) {
    std::lock_guard lock(m_mutex);
    m_language = std::string(lang);
    saveLocked();
}

bool AppSettings::autoCheckUpdates() const {
    std::lock_guard lock(m_mutex);
    return m_autoCheckUpdates;
}

void AppSettings::setAutoCheckUpdates(bool enabled) {
    std::lock_guard lock(m_mutex);
    m_autoCheckUpdates = enabled;
    saveLocked();
}

std::string AppSettings::skippedUpdateVersion() const {
    std::lock_guard lock(m_mutex);
    return m_skippedUpdateVersion;
}

void AppSettings::setSkippedUpdateVersion(std::string_view version) {
    std::lock_guard lock(m_mutex);
    m_skippedUpdateVersion = std::string(version);
    saveLocked();
}
