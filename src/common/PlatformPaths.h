#pragma once

#include <string>

namespace ds {

/// Absolute UTF-8 path to the running executable.
std::string executablePath();

/// Directory containing the running executable (UTF-8, forward slashes).
std::string executableDir();

/// Persistent application data directory matching legacy Qt QStandardPaths::AppDataLocation
/// ("Decent Sampler & SFZ IDE"), preserving existing Databases/Libraries/libraries.db.
std::string appDataDir();

/// Persistent config directory (same root as appDataDir, holding settings.json).
std::string configDir();

/// Optional override used by automated tests so they never touch real user databases/settings.
void setAppDataDirOverride(std::string dir);
std::string appDataDirOverride();

/// OS temporary directory (UTF-8, forward slashes).
std::string tempDir();

/// Detects OS UI language ("pt-BR" or "en-US").
std::string systemLanguageCode();

/// Detects whether OS prefers dark mode.
bool systemPrefersDark();

} // namespace ds
