#include "common/I18n.h"
#include "common/PlatformPaths.h"
#include "common/Utf8.h"
#include "dse_embedded_locales.hpp"

#include <nlohmann/json.hpp>

namespace ds {

I18n& I18n::instance() {
    static I18n s_inst;
    return s_inst;
}

I18n::I18n() {
    loadTableLocked("en-US");
}

void I18n::setLanguage(std::string_view langCode) {
    std::string resolved;
    if (langCode.empty() || equalsIgnoreCase(langCode, "system")) {
        resolved = systemLanguageCode();
    } else if (startsWithIgnoreCase(langCode, "pt")) {
        resolved = "pt-BR";
    } else {
        resolved = "en-US";
    }

    std::lock_guard lock(m_mutex);
    if (m_activeLang == resolved && !m_table.empty()) return;
    loadTableLocked(resolved);
}

std::string I18n::activeLanguage() const {
    std::lock_guard lock(m_mutex);
    return m_activeLang;
}

void I18n::loadTableLocked(std::string_view lang) {
    m_activeLang = std::string(lang);
    m_table.clear();

    const std::string_view raw = (lang == "pt-BR")
        ? embedded::localePtBrJson()
        : embedded::localeEnUsJson();

    const auto parsed = nlohmann::json::parse(raw.begin(), raw.end(), nullptr, false);
    if (!parsed.is_object()) return;
    for (auto it = parsed.begin(); it != parsed.end(); ++it) {
        if (it.value().is_string()) {
            m_table.emplace(it.key(), it.value().get<std::string>());
        }
    }
}

std::string I18n::translate(std::string_view context, std::string_view source) const {
    std::string key;
    key.reserve(context.size() + 1 + source.size());
    key.append(context);
    key.push_back('|');
    key.append(source);

    std::lock_guard lock(m_mutex);
    if (const auto it = m_table.find(key); it != m_table.end()) {
        return it->second;
    }
    return std::string(source);
}

} // namespace ds
