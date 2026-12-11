#pragma once

#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

namespace ds {

class I18n {
public:
    static I18n& instance();

    void setLanguage(std::string_view langCode);
    [[nodiscard]] std::string activeLanguage() const;

    [[nodiscard]] std::string translate(std::string_view context, std::string_view source) const;

private:
    I18n();
    void loadTableLocked(std::string_view lang);

    mutable std::mutex m_mutex;
    std::string m_activeLang{"en-US"};
    std::unordered_map<std::string, std::string> m_table;
};

[[nodiscard]] inline std::string tr(std::string_view context, std::string_view source) {
    return I18n::instance().translate(context, source);
}

} // namespace ds
