#pragma once

#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace ds {

#if defined(_WIN32)
std::wstring toWide(std::string_view utf8);
std::string fromWide(std::wstring_view wide);
#endif

std::filesystem::path pathFromUtf8(std::string_view utf8);
std::string pathToUtf8(const std::filesystem::path& path, bool native = false);

std::string toNativeSeparators(std::string_view path);
std::string fromNativeSeparators(std::string_view path);
std::string cleanPath(std::string_view path);
std::string absolutePath(std::string_view path);
std::string relativePath(std::string_view path, std::string_view baseDir);

std::string fileNameOf(std::string_view path);
std::string completeBaseNameOf(std::string_view path);
std::string extensionLowerOf(std::string_view path);
std::string parentDirOf(std::string_view path);
std::string joinPath(std::string_view dir, std::string_view child);

bool fileExists(std::string_view path);
bool isDirectory(std::string_view path);
bool isRegularFile(std::string_view path);
int64_t fileSize(std::string_view path);
bool removeFile(std::string_view path);
bool copyFile(std::string_view src, std::string_view dst, bool overwrite = false);
bool createDirectories(std::string_view dir);

bool readFileText(std::string_view path, std::string& out);
bool writeFileText(std::string_view path, std::string_view content);
bool readFileBytes(std::string_view path, std::vector<uint8_t>& out);
bool writeFileBytes(std::string_view path, const uint8_t* data, size_t size);

std::string trim(std::string_view s);
std::string toLowerAscii(std::string_view s);
std::string toUpperAscii(std::string_view s);
std::string toLowerUtf8(std::string_view s);

bool equalsIgnoreCase(std::string_view a, std::string_view b);
bool startsWithIgnoreCase(std::string_view s, std::string_view prefix);
bool endsWithIgnoreCase(std::string_view s, std::string_view suffix);
bool containsIgnoreCase(std::string_view haystack, std::string_view needle);

std::vector<std::string> split(std::string_view s, char delim, bool skipEmpty = false);
std::vector<std::string> splitStr(std::string_view s, std::string_view delim, bool skipEmpty = false);
std::string join(const std::vector<std::string>& parts, std::string_view sep);

std::string replaceAll(std::string_view input, std::string_view from, std::string_view to);
std::string replaceAllIgnoreCase(std::string_view input, std::string_view from, std::string_view to);
std::string xmlEscape(std::string_view input);

std::string formatDouble(double value, int decimals);
std::string formatNumberCompact(double value, int maxDecimals = 4);
double parseDouble(std::string_view s, bool* ok = nullptr);
int parseInt(std::string_view s, bool* ok = nullptr);
int64_t parseInt64(std::string_view s, bool* ok = nullptr);

std::string formatArgs(std::string_view tmpl, std::initializer_list<std::string_view> args);
inline std::string arg1(std::string_view tmpl, std::string_view a1) { return formatArgs(tmpl, {a1}); }
inline std::string arg2(std::string_view tmpl, std::string_view a1, std::string_view a2) { return formatArgs(tmpl, {a1, a2}); }

} // namespace ds
