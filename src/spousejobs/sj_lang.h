#pragma once

#include "sj_config.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace nax::sj {

struct HubLanguageChoice {
    std::string code;          // Normalized lowercase code: "en", "de", or external stem (e.g. "zh-cn", "pt-br")
    std::wstring display_name; // Friendly label (e.g. "English", "Deutsch", "中文 (zh-cn)")
    std::wstring file_path;    // Empty for built-in "en"/"de"; full path for external NaxSpouseJobs_lang\<code>.ini
    bool is_builtin = false;
};

// User-translatable UTF-8 string table for the Nax-SpouseJobs Hub UI.
// English ("en") and German ("de") are built-in; any other language is loaded from
// NaxSpouseJobs_lang\<code>.ini (with NaxSpouseJobs_lang\en.ini.template auto-generated).
// Any missing or empty key automatically falls back to its built-in English string.
class HubLangTable {
public:
    HubLangTable() = default;

    // Loads built-in "en" (clears overrides) or "de".
    void load_builtin(const std::string& code);

    // Parses UTF-8 INI text (with or without UTF-8 BOM). Section headers are optional for lookup;
    // keys are matched case-insensitively. Empty values are ignored so built-in English fallback stays intact.
    void parse_utf8_text(const std::string& utf8_text);

    // Returns the translated wide string if present and non-empty; otherwise returns fallback.
    const wchar_t* tr(const char* key, const wchar_t* fallback) const noexcept;

    // Replaces "{0}" (and optionally "{1}") in a translated template string safely.
    std::wstring format1(const char* key, const wchar_t* fallback_tpl, const std::wstring& arg0) const;
    std::wstring format2(
        const char* key,
        const wchar_t* fallback_tpl,
        const std::wstring& arg0,
        const std::wstring& arg1) const;

    size_t entry_count() const noexcept { return entries_.size(); }
    void clear() noexcept { entries_.clear(); }

private:
    std::unordered_map<std::string, std::wstring> entries_;
};

// Generates the documented UTF-8 English translation template (NaxSpouseJobs_lang\en.ini.template).
std::string build_hub_lang_template_ini();
std::string builtin_german_lang_ini_text();
// Standalone Simplified Chinese INI content staged as NaxSpouseJobs_lang\zh-cn.ini (external file, not built-in).
std::string external_chinese_lang_ini_text();

// Derives <dir>\NaxSpouseJobs_lang from a sibling INI path such as <dir>\NaxSpouseOutfits.ini.
std::wstring derive_hub_lang_dir_from_ini_path(const std::wstring& ini_path);

// Ensures <lang_dir>\en.ini.template exists (up-to-date) and returns all available languages:
// built-in "en" and "de" followed by sorted external *.ini files discovered in <lang_dir>.
std::vector<HubLanguageChoice> scan_hub_languages(const std::wstring& lang_dir, bool ensure_template = true);

// Loads an external NaxSpouseJobs_lang\<code>.ini file into out_table.
bool load_hub_lang_file(const std::wstring& path, HubLangTable& out_table);

} // namespace nax::sj
