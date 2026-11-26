#pragma once

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace mc {

class LanguageManager {
public:
    void init(const std::filesystem::path& mcAssetsDir, const std::string& lang = "es_es");
    void setLanguage(const std::string& lang);

    std::string translate(const std::string& key, const std::string& fallback = "") const;
    std::string ui(const std::string& key) const;
    std::string getRandomSplash() const;
    const std::string& currentLanguage() const { return currentLang_; }

    static std::string languageDisplayName(const std::string& langCode);
    static std::string nextLanguage(const std::string& langCode);

private:
    std::filesystem::path assetsDir_;
    std::string currentLang_ = "es_es";
    std::unordered_map<std::string, std::string> fallbackTable_; // en_us
    std::unordered_map<std::string, std::string> activeTable_;
    std::vector<std::string> splashes_;

    void loadLangFile(const std::string& langCode, std::unordered_map<std::string, std::string>& out);
};

} // namespace mc
