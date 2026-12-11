#include "common/PlatformPaths.h"
#include "common/Utf8.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>

#if defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <shlobj.h>
#elif defined(__APPLE__)
#  include <mach-o/dyld.h>
#  include <unistd.h>
#else
#  include <unistd.h>
#endif

namespace ds {

namespace {
std::mutex g_overrideMutex;
std::string g_appDataOverride;
constexpr const char* kLegacyAppName = "Decent Sampler & SFZ IDE";
} // namespace

void setAppDataDirOverride(std::string dir) {
    std::lock_guard lock(g_overrideMutex);
    g_appDataOverride = std::move(dir);
}

std::string appDataDirOverride() {
    std::lock_guard lock(g_overrideMutex);
    return g_appDataOverride;
}

std::string executablePath() {
#if defined(_WIN32)
    std::wstring buf(32768, L'\0');
    const DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    if (len == 0) return {};
    buf.resize(len);
    return cleanPath(fromWide(buf));
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buf(size, '\0');
    if (_NSGetExecutablePath(buf.data(), &size) != 0) return {};
    buf.resize(std::strlen(buf.c_str()));
    return cleanPath(buf);
#else
    char buf[4096];
    const ssize_t len = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (len <= 0) return {};
    buf[len] = '\0';
    return cleanPath(buf);
#endif
}

std::string executableDir() {
    return parentDirOf(executablePath());
}

std::string appDataDir() {
    {
        std::lock_guard lock(g_overrideMutex);
        if (!g_appDataOverride.empty()) {
            createDirectories(g_appDataOverride);
            return g_appDataOverride;
        }
    }

    std::string base;
#if defined(_WIN32)
    // Match Qt's QStandardPaths::AppDataLocation (FOLDERID_RoamingAppData/<AppName>)
    PWSTR folder = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &folder)) && folder) {
        base = cleanPath(fromWide(folder));
        CoTaskMemFree(folder);
    }
    if (base.empty()) {
        if (const char* env = std::getenv("APPDATA")) base = cleanPath(env);
    }
    const std::string dir = joinPath(base, kLegacyAppName);
#elif defined(__APPLE__)
    if (const char* home = std::getenv("HOME")) {
        base = joinPath(home, "Library/Application Support");
    }
    const std::string dir = joinPath(base, kLegacyAppName);
#else
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
        base = cleanPath(xdg);
    } else if (const char* home = std::getenv("HOME")) {
        base = joinPath(home, ".local/share");
    }
    const std::string dir = joinPath(base, kLegacyAppName);
#endif
    createDirectories(dir);
    return dir;
}

std::string configDir() {
    return appDataDir();
}

std::string tempDir() {
    std::error_code ec;
    const auto p = std::filesystem::temp_directory_path(ec);
    if (ec) return ".";
    return cleanPath(pathToUtf8(p, false));
}

std::string systemLanguageCode() {
#if defined(_WIN32)
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
    if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) > 0) {
        const std::string loc = fromWide(name);
        if (startsWithIgnoreCase(loc, "pt")) return "pt-BR";
    }
    return "en-US";
#else
    for (const char* var : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        if (const char* val = std::getenv(var); val && *val) {
            if (startsWithIgnoreCase(val, "pt")) return "pt-BR";
            break;
        }
    }
    return "en-US";
#endif
}

bool systemPrefersDark() {
#if defined(_WIN32)
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD val = 0;
        DWORD size = sizeof(val);
        const LONG res = RegQueryValueExW(
            hKey, L"AppsUseLightTheme", nullptr, nullptr,
            reinterpret_cast<LPBYTE>(&val), &size);
        RegCloseKey(hKey);
        if (res == ERROR_SUCCESS) {
            return val == 0;
        }
    }
    return true;
#else
    return true;
#endif
}

} // namespace ds
