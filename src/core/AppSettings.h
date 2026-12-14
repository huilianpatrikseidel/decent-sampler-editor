#pragma once

#include <mutex>
#include <string>
#include <string_view>

#include "CoreLibExport.h"

class CORELIB_EXPORT AppSettings {
public:
    static AppSettings& instance();

    void reload();

    // Audio
    [[nodiscard]] std::string audioDeviceId() const;
    void setAudioDeviceId(std::string_view id);

    [[nodiscard]] int sampleRate() const;
    void setSampleRate(int rate);

    [[nodiscard]] int bufferSize() const;
    void setBufferSize(int size);

    // MIDI
    [[nodiscard]] int midiPortIndex() const;
    void setMidiPortIndex(int index);

    // Theme ("dark", "light", "system")
    [[nodiscard]] std::string theme() const;
    void setTheme(std::string_view themeName);

    // Language ("system", "en-US", "pt-BR")
    [[nodiscard]] std::string language() const;
    void setLanguage(std::string_view lang);

    // Updates
    [[nodiscard]] bool autoCheckUpdates() const;
    void setAutoCheckUpdates(bool enabled);

    [[nodiscard]] std::string skippedUpdateVersion() const;
    void setSkippedUpdateVersion(std::string_view version);

private:
    AppSettings();
    AppSettings(const AppSettings&) = delete;
    AppSettings& operator=(const AppSettings&) = delete;

    void loadLocked();
    void saveLocked() const;
    [[nodiscard]] std::string settingsFilePath() const;

    mutable std::mutex m_mutex;
    std::string m_audioDeviceId;
    int m_sampleRate = 44100;
    int m_bufferSize = 0;
    int m_midiPortIndex = 0;
    std::string m_theme = "dark";
    std::string m_language = "system";
    bool m_autoCheckUpdates = true;
    std::string m_skippedUpdateVersion;
};
