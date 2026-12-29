#include "sj_config.h"

#include "../common/hotkey_chord.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace nax::sj {

namespace {

std::string trim(std::string s) {
    auto not_space = [](unsigned char c) { return !std::isspace(c); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), not_space));
    s.erase(std::find_if(s.rbegin(), s.rend(), not_space).base(), s.end());
    return s;
}

std::string to_lower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string strip_utf8_bom(std::string s) {
    if (s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB &&
        static_cast<unsigned char>(s[2]) == 0xBF) {
        s.erase(0, 3);
    }
    return s;
}

bool parse_bool(const std::string& val, bool fallback) noexcept {
    const std::string v = to_lower(trim(val));
    if (v == "1" || v == "true" || v == "yes" || v == "on") {
        return true;
    }
    if (v == "0" || v == "false" || v == "no" || v == "off") {
        return false;
    }
    return fallback;
}

uint32_t parse_u32(const std::string& val, uint32_t fallback) noexcept {
    const std::string v = trim(val);
    if (v.empty() || !std::isdigit(static_cast<unsigned char>(v.front()))) {
        return fallback;
    }
    errno = 0;
    char* end = nullptr;
    const unsigned long long parsed = std::strtoull(v.c_str(), &end, 10);
    if (errno == ERANGE || end == v.c_str() || (end && *end != '\0') || parsed > 0xFFFFFFFFull) {
        return fallback;
    }
    return static_cast<uint32_t>(parsed);
}

float parse_f32(const std::string& val, float fallback) noexcept {
    const std::string v = trim(val);
    if (v.empty()) {
        return fallback;
    }
    errno = 0;
    char* end = nullptr;
    const float parsed = std::strtof(v.c_str(), &end);
    if (errno == ERANGE || end == v.c_str() || (end && *end != '\0') || !std::isfinite(parsed)) {
        return fallback;
    }
    return parsed;
}

std::string format_f32_2dp(float v) {
    if (!std::isfinite(v)) v = 0.0f;
    if (std::fabs(v) < 0.005f) v = 0.0f;
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(v));
    return std::string(buf);
}

bool parse_aura_layer_ini_key(
    const std::string& key_lower,
    const std::string& val,
    std::array<AuraSchoolProfile, kAuraSchoolCount>& profiles) noexcept {
    // Expected lowercase format: aura<school>l<1..3><field>
    // e.g. aurapowerl1key, aurawisdoml2offsety, auragoodnessl3anchor, auramodestyl1scale.
    if (key_lower.size() < 12u || key_lower.rfind("aura", 0u) != 0u) {
        return false;
    }
    static constexpr const char* kSchoolTags[kAuraSchoolCount] = {"power", "wisdom", "goodness", "modesty"};
    int sidx = -1;
    size_t pos = 4u;
    for (int s = 0; s < static_cast<int>(kAuraSchoolCount); ++s) {
        const std::string_view tag(kSchoolTags[s]);
        if (key_lower.compare(pos, tag.size(), tag.data(), tag.size()) == 0) {
            sidx = s;
            pos += tag.size();
            break;
        }
    }
    if (sidx < 0 || pos + 2u >= key_lower.size() || key_lower[pos] != 'l') {
        return false;
    }
    const char lch = key_lower[pos + 1u];
    if (lch < '1' || lch > '3') {
        return false;
    }
    const size_t lidx = static_cast<size_t>(lch - '1');
    const std::string_view field = std::string_view(key_lower).substr(pos + 2u);
    AuraLayerConfig& layer = profiles[static_cast<size_t>(sidx)].layers[lidx];
    if (field == "key") {
        layer.effect_key = parse_u32(val, layer.effect_key);
        return true;
    }
    if (field == "anchor" || field == "bone" || field == "socket") {
        layer.anchor = parse_aura_anchor(val, layer.anchor);
        return true;
    }
    if (field == "offsetx" || field == "x") {
        layer.offset_x = parse_f32(val, layer.offset_x);
        return true;
    }
    if (field == "offsety" || field == "y") {
        layer.offset_y = parse_f32(val, layer.offset_y);
        return true;
    }
    if (field == "offsetz" || field == "z") {
        layer.offset_z = parse_f32(val, layer.offset_z);
        return true;
    }
    if (field == "scale" || field == "scalepct" || field == "scalepercent") {
        layer.scale_pct = parse_u32(val, layer.scale_pct);
        return true;
    }
    if (field == "tint" || field == "color" || field == "rgb" || field == "tintrgb") {
        layer.tint_rgb = parse_aura_tint_hex(val, layer.tint_rgb);
        return true;
    }
    return false;
}

bool write_file_atomic(const std::wstring& path, const std::string& content) {
    const std::wstring tmp_path = path + L".tmp";
    {
        std::ofstream out(tmp_path.c_str(), std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return false;
        }
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
        if (!out.good()) {
            out.close();
            DeleteFileW(tmp_path.c_str());
            return false;
        }
    }
    if (!MoveFileExW(tmp_path.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp_path.c_str());
        return false;
    }
    return true;
}

bool read_file_text(const std::wstring& path, std::string& out_text) {
    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in.is_open()) {
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    if (in.bad()) {
        return false;
    }
    out_text = ss.str();
    return true;
}

} // namespace

bool is_supported_hotkey(uint32_t vk) noexcept {
    return nax::hk::is_safe_hotkey_chord(vk);
}

uint32_t parse_hotkey_value(const std::string& raw, uint32_t fallback) noexcept {
    uint32_t parsed = 0;
    if (!nax::hk::parse_hotkey_chord(raw, parsed)) {
        return fallback;
    }
    return is_supported_hotkey(parsed) ? parsed : fallback;
}

std::string hotkey_name(uint32_t chord) {
    const uint32_t vk = nax::hk::chord_vk(chord);
    if (vk >= '0' && vk <= '9') {
        return nax::hk::format_modifier_prefix(nax::hk::chord_mods(chord)) + "D" + std::string(1, static_cast<char>(vk));
    }
    return nax::hk::format_hotkey_chord(chord);
}

bool is_valid_language_code(const std::string& code) noexcept {
    if (code.empty() || code.size() > 16u) {
        return false;
    }
    for (unsigned char c : code) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (!ok) {
            return false;
        }
    }
    if (code.front() == '-' || code.front() == '_' || code.back() == '-' || code.back() == '_') {
        return false;
    }
    return true;
}

std::string normalize_language_code(const std::string& raw) {
    std::string v = to_lower(trim(raw));
    for (char& c : v) {
        if (c == '_') c = '-';
    }
    if (v == "eng" || v == "english" || v == "0") return "en";
    if (v == "deu" || v == "ger" || v == "german" || v == "deutsch" || v == "1") return "de";
    if (!is_valid_language_code(v)) {
        return {};
    }
    return v;
}

std::wstring language_code_display_label(const std::string& code) {
    const std::string norm = normalize_language_code(code);
    if (norm == "de") return L"Deutsch (de)";
    if (norm == "en" || norm.empty()) return L"English (en)";
    std::wstring out;
    out.reserve(norm.size());
    for (char c : norm) {
        out.push_back(static_cast<wchar_t>(std::toupper(static_cast<unsigned char>(c))));
    }
    return out;
}

const char* witch_school_override_name(WitchSchoolOverride s) noexcept {
    switch (s) {
        case WitchSchoolOverride::Power: return "Power";
        case WitchSchoolOverride::Wisdom: return "Wisdom";
        case WitchSchoolOverride::Goodness: return "Goodness";
        case WitchSchoolOverride::Modesty: return "Modesty";
        case WitchSchoolOverride::Auto: break;
    }
    return "Auto";
}

const wchar_t* witch_school_override_label(WitchSchoolOverride s) noexcept {
    switch (s) {
        case WitchSchoolOverride::Power: return L"Power (Fire)";
        case WitchSchoolOverride::Wisdom: return L"Wisdom (Frost)";
        case WitchSchoolOverride::Goodness: return L"Goodness (Wind)";
        case WitchSchoolOverride::Modesty: return L"Modesty (Abyss)";
        case WitchSchoolOverride::Auto: break;
    }
    return L"Auto";
}

const char* witch_voice_profile_name(WitchVoiceProfile p) noexcept {
    switch (p) {
        case WitchVoiceProfile::Witch: return "Witch";
        case WitchVoiceProfile::Areciel: return "Areciel";
        case WitchVoiceProfile::Elowen: return "Elowen";
        case WitchVoiceProfile::Bari: return "Bari";
        case WitchVoiceProfile::Lyseleah: return "Lyseleah";
        case WitchVoiceProfile::Auto: break;
    }
    return "Auto";
}

const wchar_t* witch_voice_profile_label(WitchVoiceProfile p) noexcept {
    switch (p) {
        case WitchVoiceProfile::Witch: return L"Witch";
        case WitchVoiceProfile::Areciel: return L"Areciel";
        case WitchVoiceProfile::Elowen: return L"Elowen";
        case WitchVoiceProfile::Bari: return L"Bari";
        case WitchVoiceProfile::Lyseleah: return L"Lyseleah";
        case WitchVoiceProfile::Auto: break;
    }
    return L"Auto";
}

SpouseJobsConfig default_config() noexcept {
    return SpouseJobsConfig{};
}

SpouseJobsConfig clamp_config(SpouseJobsConfig cfg) noexcept {
    if (cfg.affection_buff_skill_key > 9999999u) {
        cfg.affection_buff_skill_key = 10030u;
    }
    if (cfg.affection_buff_cooldown_seconds < 1u) {
        cfg.affection_buff_cooldown_seconds = 1u;
    } else if (cfg.affection_buff_cooldown_seconds > 600u) {
        cfg.affection_buff_cooldown_seconds = 600u;
    }
    if (cfg.banter_cooldown_seconds < 3u) {
        cfg.banter_cooldown_seconds = 3u;
    } else if (cfg.banter_cooldown_seconds > 600u) {
        cfg.banter_cooldown_seconds = 600u;
    }
    if (cfg.custom_voice_volume_percent > 100u) {
        cfg.custom_voice_volume_percent = 100u;
    }
    if (static_cast<uint8_t>(cfg.witch_voice_profile) > static_cast<uint8_t>(WitchVoiceProfile::Lyseleah)) {
        cfg.witch_voice_profile = WitchVoiceProfile::Auto;
    }
    if (static_cast<uint8_t>(cfg.witch_school_override) > static_cast<uint8_t>(WitchSchoolOverride::Modesty)) {
        cfg.witch_school_override = WitchSchoolOverride::Auto;
    }
    if (cfg.idle_banter_interval_seconds < 15u) {
        cfg.idle_banter_interval_seconds = 15u;
    } else if (cfg.idle_banter_interval_seconds > 1800u) {
        cfg.idle_banter_interval_seconds = 1800u;
    }
    if (cfg.banter_subtitle_duration_seconds < 2u) {
        cfg.banter_subtitle_duration_seconds = 2u;
    } else if (cfg.banter_subtitle_duration_seconds > 15u) {
        cfg.banter_subtitle_duration_seconds = 15u;
    }
    if (cfg.banter_subtitle_opacity < 80u) {
        cfg.banter_subtitle_opacity = 80u;
    } else if (cfg.banter_subtitle_opacity > 255u) {
        cfg.banter_subtitle_opacity = 255u;
    }
    if (cfg.banter_subtitle_bottom_offset_px < 20u) {
        cfg.banter_subtitle_bottom_offset_px = 20u;
    } else if (cfg.banter_subtitle_bottom_offset_px > 400u) {
        cfg.banter_subtitle_bottom_offset_px = 400u;
    }
    if (cfg.spouse_combat_mode != SpouseCombatMode::Fight && cfg.spouse_combat_mode != SpouseCombatMode::Passive) {
        cfg.spouse_combat_mode = SpouseCombatMode::Fight;
    }
    if (cfg.spouse_weapon_item_key > 99999999u) {
        cfg.spouse_weapon_item_key = 0u;
    }
    if (cfg.spouse_offhand_item_key > 99999999u) {
        cfg.spouse_offhand_item_key = 0u;
    }
    if (cfg.spouse_armor_item_key > 99999999u) {
        cfg.spouse_armor_item_key = 0u;
    }
    if (cfg.spouse_accessory_item_key > 99999999u) {
        cfg.spouse_accessory_item_key = 0u;
    }
    if (cfg.witch_magic_cooldown_seconds < 3u) {
        cfg.witch_magic_cooldown_seconds = 3u;
    } else if (cfg.witch_magic_cooldown_seconds > 120u) {
        cfg.witch_magic_cooldown_seconds = 120u;
    }
    if (cfg.witch_divine_power_percent < 100u) {
        cfg.witch_divine_power_percent = 100u;
    } else if (cfg.witch_divine_power_percent > 250u) {
        cfg.witch_divine_power_percent = 250u;
    }
    if (cfg.witch_power_spell_key > 99999999u) cfg.witch_power_spell_key = 0u;
    if (cfg.witch_wisdom_spell_key > 99999999u) cfg.witch_wisdom_spell_key = 0u;
    if (cfg.witch_goodness_spell_key > 99999999u) cfg.witch_goodness_spell_key = 0u;
    if (cfg.witch_modesty_spell_key > 99999999u) cfg.witch_modesty_spell_key = 0u;
    if (cfg.witch_ambient_aura_key > 99999999u) cfg.witch_ambient_aura_key = 0u;
    cfg.witch_ambient_aura_scale = std::clamp(cfg.witch_ambient_aura_scale, 10u, 100u);
    if (static_cast<uint8_t>(cfg.aura_mode) > static_cast<uint8_t>(AuraMode::CombatOnly)) {
        cfg.aura_mode = AuraMode::CombatOnly;
    }
    cfg.witch_ambient_aura_idle = (cfg.aura_mode == AuraMode::AlwaysOn);
    cfg.aura_scale_percent = std::clamp(cfg.aura_scale_percent, 25u, 200u);
    cfg.aura_hand_pulse_ms = std::clamp(cfg.aura_hand_pulse_ms, 350u, 3000u);
    for (auto& prof : cfg.aura_profiles) {
        for (auto& layer : prof.layers) {
            layer = clamp_aura_layer_config(layer);
        }
    }
    {
        std::vector<uint32_t> cleaned;
        cleaned.reserve(cfg.aura_blacklisted_keys.size());
        for (uint32_t k : cfg.aura_blacklisted_keys) {
            if (k > 0u && k <= 99999999u) {
                add_unique_aura_blacklist_key(cleaned, k);
            }
        }
        cfg.aura_blacklisted_keys = std::move(cleaned);
    }
    if (cfg.kiss_duration_seconds < 3u) {
        cfg.kiss_duration_seconds = 3u;
    } else if (cfg.kiss_duration_seconds > 10u) {
        cfg.kiss_duration_seconds = 10u;
    }
    if (cfg.kiss_head_tilt_degrees > 25u) {
        cfg.kiss_head_tilt_degrees = 25u;
    }
    if (cfg.mind_autonomy_cooldown_seconds < 5u) {
        cfg.mind_autonomy_cooldown_seconds = 5u;
    } else if (cfg.mind_autonomy_cooldown_seconds > 300u) {
        cfg.mind_autonomy_cooldown_seconds = 300u;
    }
    if (cfg.mind_expression_intensity_percent > 150u) {
        cfg.mind_expression_intensity_percent = 150u;
    }
    const std::string norm_lang = normalize_language_code(cfg.language_code);
    cfg.language_code = norm_lang.empty() ? "en" : norm_lang;
    if (cfg.ui_scale_percent != 0u) {
        cfg.ui_scale_percent = std::clamp(cfg.ui_scale_percent, 75u, 200u);
    }
    if (cfg.witch_jealousy_radius_m < 2u) {
        cfg.witch_jealousy_radius_m = 2u;
    } else if (cfg.witch_jealousy_radius_m > 10u) {
        cfg.witch_jealousy_radius_m = 10u;
    }
    if (cfg.witch_jealousy_cooldown_seconds < 10u) {
        cfg.witch_jealousy_cooldown_seconds = 10u;
    } else if (cfg.witch_jealousy_cooldown_seconds > 300u) {
        cfg.witch_jealousy_cooldown_seconds = 300u;
    }
    // Keep ToggleMenu always safely bindable so the user can never lock themselves out of the in-game Hub.
    constexpr uint32_t kDefaultMenuHotkey = nax::hk::make_chord(VK_F2, nax::hk::kModCtrl);
    if (cfg.hotkey_menu == 0u || !is_supported_hotkey(cfg.hotkey_menu)) {
        cfg.hotkey_menu = kDefaultMenuHotkey;
    }

    uint32_t* const hotkeys[] = {
        &cfg.hotkey_menu,
        &cfg.hotkey_toggle,
        &cfg.hotkey_dump,
        &cfg.hotkey_summon,
        &cfg.hotkey_toggle_follow,
        &cfg.hotkey_banter,
        &cfg.hotkey_toggle_combat_mode,
        &cfg.hotkey_equip_weapon,
        &cfg.hotkey_toggle_ride,
        &cfg.hotkey_wardrobe,
        &cfg.hotkey_open_shop,
        &cfg.hotkey_kiss,
    };
    for (size_t i = 0; i < std::size(hotkeys); ++i) {
        uint32_t& hk = *hotkeys[i];
        if (!is_supported_hotkey(hk)) {
            hk = 0;
            continue;
        }
        if (hk == 0) {
            continue;
        }
        for (size_t j = 0; j < i; ++j) {
            if (*hotkeys[j] == hk) {
                hk = 0;
                break;
            }
        }
    }
    return cfg;
}

bool apply_hub_toggle_field(SpouseJobsConfig& cfg, int toggle_id) noexcept {
    switch (toggle_id) {
        case 0: cfg.enabled = !cfg.enabled; break;
        case 1: cfg.preserve_witches = !cfg.preserve_witches; break;
        case 2: cfg.preserve_all_job_npcs = !cfg.preserve_all_job_npcs; break;
        case 3: cfg.live_dynamic_guard = !cfg.live_dynamic_guard; break;
        case 4: cfg.enable_romance_interactions = !cfg.enable_romance_interactions; break;
        case 5: cfg.enable_companion_orders = !cfg.enable_companion_orders; break;
        case 6: cfg.auto_follow_on_summon = !cfg.auto_follow_on_summon; break;
        case 7: cfg.enable_affection_buff = !cfg.enable_affection_buff; break;
        case 8: cfg.fix_npc_pronouns = !cfg.fix_npc_pronouns; break;
        case 9: cfg.enable_banter = !cfg.enable_banter; break;
        case 10: cfg.enable_native_voice_barks = !cfg.enable_native_voice_barks; break;
        case 11: cfg.enable_custom_banter = !cfg.enable_custom_banter; break;
        case 12: cfg.enable_spouse_combat = !cfg.enable_spouse_combat; break;
        case 13: cfg.sync_player_aggro_in_fight_mode = !cfg.sync_player_aggro_in_fight_mode; break;
        case 14: cfg.auto_equip_weapon = !cfg.auto_equip_weapon; break;
        case 15: cfg.enable_ride_together = !cfg.enable_ride_together; break;
        case 16: cfg.auto_ride_with_player = !cfg.auto_ride_with_player; break;
        case 17: cfg.enable_spouse_wardrobe = !cfg.enable_spouse_wardrobe; break;
        case 18: cfg.auto_apply_saved_outfit = !cfg.auto_apply_saved_outfit; break;
        case 19: cfg.audio_feedback = !cfg.audio_feedback; break;
        case 20: cfg.enable_witch_combat_magic = !cfg.enable_witch_combat_magic; break;
        case 21: cfg.witch_magic_blessing_player = !cfg.witch_magic_blessing_player; break;
        case 22: cfg.enable_real_lip_kiss = !cfg.enable_real_lip_kiss; break;
        case 23: cfg.relabel_cheek_kiss_prompt = !cfg.relabel_cheek_kiss_prompt; break;
        case 24: cfg.enable_custom_voice_packs = !cfg.enable_custom_voice_packs; break;
        case 25: cfg.enable_companion_mind = !cfg.enable_companion_mind; break;
        case 26: cfg.enable_mind_expressions = !cfg.enable_mind_expressions; break;
        case 27: cfg.enable_mind_reactions = !cfg.enable_mind_reactions; break;
        case 28: cfg.enable_mind_autonomy = !cfg.enable_mind_autonomy; break;
        case 29: cfg.mind_allow_autonomous_combat = !cfg.mind_allow_autonomous_combat; break;
        case 30: cfg.mind_allow_autonomous_affection = !cfg.mind_allow_autonomous_affection; break;
        case 31:
            cfg.witch_ambient_aura_idle = !cfg.witch_ambient_aura_idle;
            cfg.aura_mode = cfg.witch_ambient_aura_idle ? AuraMode::AlwaysOn : AuraMode::CombatOnly;
            break;
        default: return false;
    }
    cfg = clamp_config(cfg);
    return true;
}

bool apply_hub_step_field(SpouseJobsConfig& cfg, int stepper_id, int delta) noexcept {
    if (delta == 0) {
        return false;
    }
    const int sign = (delta > 0) ? 1 : -1;
    auto adjust_u32 = [](uint32_t cur, int step, uint32_t lo, uint32_t hi) -> uint32_t {
        const int v = std::clamp(static_cast<int>(cur) + step, static_cast<int>(lo), static_cast<int>(hi));
        return static_cast<uint32_t>(v);
    };
    switch (stepper_id) {
        case 0:
            cfg.banter_cooldown_seconds = adjust_u32(cfg.banter_cooldown_seconds, sign * 5, 3u, 600u);
            break;
        case 1:
            cfg.idle_banter_interval_seconds = adjust_u32(cfg.idle_banter_interval_seconds, sign * 15, 15u, 1800u);
            break;
        case 2:
            cfg.affection_buff_cooldown_seconds = adjust_u32(cfg.affection_buff_cooldown_seconds, sign * 5, 1u, 600u);
            break;
        case 3:
            cfg.witch_magic_cooldown_seconds = adjust_u32(cfg.witch_magic_cooldown_seconds, sign * 2, 3u, 120u);
            break;
        case 4:
            cfg.kiss_duration_seconds = adjust_u32(cfg.kiss_duration_seconds, sign * 1, 3u, 10u);
            break;
        case 5:
            cfg.kiss_head_tilt_degrees = adjust_u32(cfg.kiss_head_tilt_degrees, sign * 2, 0u, 25u);
            break;
        case 6:
            cfg.custom_voice_volume_percent = adjust_u32(cfg.custom_voice_volume_percent, sign * 10, 0u, 100u);
            break;
        case 7:
            cfg.mind_autonomy_cooldown_seconds = adjust_u32(cfg.mind_autonomy_cooldown_seconds, sign * 5, 5u, 300u);
            break;
        case 8:
            cfg.mind_expression_intensity_percent = adjust_u32(cfg.mind_expression_intensity_percent, sign * 10, 0u, 150u);
            break;
        case 9: {
            constexpr int kCount = 5;
            const int cur = static_cast<int>(cfg.witch_school_override);
            const int next = (cur + sign + kCount) % kCount;
            cfg.witch_school_override = static_cast<WitchSchoolOverride>(next);
            break;
        }
        case 10: {
            constexpr int kCount = 6;
            const int cur = static_cast<int>(cfg.witch_voice_profile);
            const int next = (cur + sign + kCount) % kCount;
            cfg.witch_voice_profile = static_cast<WitchVoiceProfile>(next);
            break;
        }
        case 11: {
            constexpr int kCount = 3;
            const int cur = static_cast<int>(cfg.aura_mode);
            const int next = (cur + sign + kCount) % kCount;
            cfg.aura_mode = static_cast<AuraMode>(next);
            cfg.witch_ambient_aura_idle = (cfg.aura_mode == AuraMode::AlwaysOn);
            break;
        }
        case 12:
            cfg.aura_scale_percent = adjust_u32(cfg.aura_scale_percent, sign * 5, 25u, 200u);
            break;
        case 13:
            cfg.aura_hand_pulse_ms = adjust_u32(cfg.aura_hand_pulse_ms, sign * 100, 350u, 3000u);
            break;
        case 14: {
            static constexpr uint32_t kScaleStops[] = {0u, 75u, 85u, 100u, 115u, 125u, 140u, 150u, 165u, 175u, 200u};
            constexpr int kStopCount = static_cast<int>(std::size(kScaleStops));
            int best_idx = 0;
            const std::string norm_lang = normalize_language_code(cfg.language_code);
    cfg.language_code = norm_lang.empty() ? "en" : norm_lang;
    if (cfg.ui_scale_percent != 0u) {
                uint32_t best_diff = 0xFFFFFFFFu;
                for (int i = 1; i < kStopCount; ++i) {
                    const uint32_t d = (cfg.ui_scale_percent >= kScaleStops[i])
                        ? (cfg.ui_scale_percent - kScaleStops[i])
                        : (kScaleStops[i] - cfg.ui_scale_percent);
                    if (d < best_diff) {
                        best_diff = d;
                        best_idx = i;
                    }
                }
            }
            const int next_idx = (best_idx + sign + kStopCount) % kStopCount;
            cfg.ui_scale_percent = kScaleStops[next_idx];
            break;
        }
        default:
            return false;
    }
    cfg = clamp_config(cfg);
    return true;
}

bool assign_hub_hotkey_slot(SpouseJobsConfig& cfg, int slot, uint32_t chord) noexcept {
    uint32_t* slots[kHubHotkeySlotCount] = {
        &cfg.hotkey_menu,
        &cfg.hotkey_wardrobe,
        &cfg.hotkey_summon,
        &cfg.hotkey_kiss,
        &cfg.hotkey_open_shop,
        &cfg.hotkey_toggle_follow,
        &cfg.hotkey_toggle_combat_mode,
        &cfg.hotkey_toggle_ride,
        &cfg.hotkey_banter,
        &cfg.hotkey_equip_weapon,
        &cfg.hotkey_toggle,
        &cfg.hotkey_dump,
    };
    if (slot < 0 || slot >= kHubHotkeySlotCount) {
        return false;
    }
    if (chord != 0u && !is_supported_hotkey(chord)) {
        return false;
    }
    // Never allow an optional slot to steal ToggleMenu's active chord (which would force ToggleMenu back to Ctrl+F2
    // and wipe either this slot or an unrelated slot holding Ctrl+F2).
    if (slot != 0 && chord != 0u && chord == cfg.hotkey_menu) {
        return false;
    }
    if (chord != 0u) {
        for (int i = 0; i < kHubHotkeySlotCount; ++i) {
            if (i != slot && *slots[i] == chord) {
                *slots[i] = 0u;
            }
        }
    }
    *slots[slot] = chord;
    cfg = clamp_config(cfg);
    return true;
}

SpouseJobsConfig parse_config_text(const std::string& text) {
    SpouseJobsConfig cfg = default_config();
    bool saw_explicit_aura_mode = false;
    bool saw_legacy_aura_idle = false;
    std::istringstream iss(strip_utf8_bom(text));
    std::string line;
    std::string section;

    while (std::getline(iss, line)) {
        const size_t hash_pos = line.find('#');
        const size_t semi_pos = line.find(';');
        const size_t cut = std::min(hash_pos, semi_pos);
        if (cut != std::string::npos) {
            line.erase(cut);
        }
        line = trim(line);
        if (line.empty()) {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            section = to_lower(trim(line.substr(1, line.size() - 2)));
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = to_lower(trim(line.substr(0, eq)));
        const std::string val = trim(line.substr(eq + 1));

        if (section.empty() || section == "general") {
            if (key == "enabled") cfg.enabled = parse_bool(val, cfg.enabled);
            else if (key == "preservewitches") cfg.preserve_witches = parse_bool(val, cfg.preserve_witches);
            else if (key == "preservealljobnpcs") cfg.preserve_all_job_npcs = parse_bool(val, cfg.preserve_all_job_npcs);
            else if (key == "livedynamicguard") cfg.live_dynamic_guard = parse_bool(val, cfg.live_dynamic_guard);
            else if (key == "audiofeedback") cfg.audio_feedback = parse_bool(val, cfg.audio_feedback);
            else if (key == "language" || key == "uilanguage" || key == "lang") {
                const std::string norm = normalize_language_code(val);
                if (!norm.empty()) {
                    cfg.language_code = norm;
                }
            }
            else if (key == "uiscalepercent" || key == "uiscale") {
                const std::string v = to_lower(trim(val));
                if (v == "auto" || v == "0") {
                    cfg.ui_scale_percent = 0u;
                } else {
                    cfg.ui_scale_percent = parse_u32(val, cfg.ui_scale_percent);
                }
            }
            else if (key == "enableromanceinteractions") cfg.enable_romance_interactions = parse_bool(val, cfg.enable_romance_interactions);
            else if (key == "enablecompanionorders") cfg.enable_companion_orders = parse_bool(val, cfg.enable_companion_orders);
            else if (key == "fixnpcpronouns") cfg.fix_npc_pronouns = parse_bool(val, cfg.fix_npc_pronouns);
            else if (key == "autofollowonsummon") cfg.auto_follow_on_summon = parse_bool(val, cfg.auto_follow_on_summon);
            else if (key == "enableaffectionbuff") cfg.enable_affection_buff = parse_bool(val, cfg.enable_affection_buff);
            else if (key == "affectionbuffskillkey") cfg.affection_buff_skill_key = parse_u32(val, cfg.affection_buff_skill_key);
            else if (key == "affectionbuffcooldownseconds") cfg.affection_buff_cooldown_seconds = parse_u32(val, cfg.affection_buff_cooldown_seconds);
            else if (key == "enablereallipkiss") cfg.enable_real_lip_kiss = parse_bool(val, cfg.enable_real_lip_kiss);
            else if (key == "relabelcheekkiprompt" || key == "relabelcheekkissprompt") cfg.relabel_cheek_kiss_prompt = parse_bool(val, cfg.relabel_cheek_kiss_prompt);
            else if (key == "kissdurationseconds") cfg.kiss_duration_seconds = parse_u32(val, cfg.kiss_duration_seconds);
            else if (key == "kissheadtiltdegrees") cfg.kiss_head_tilt_degrees = parse_u32(val, cfg.kiss_head_tilt_degrees);
            else if (key == "extraspouseinteractions") cfg.extra_spouse_interactions = trim(val);
        } else if (section == "romance" || section == "companion") {
            if (key == "enableromanceinteractions") cfg.enable_romance_interactions = parse_bool(val, cfg.enable_romance_interactions);
            else if (key == "enablecompanionorders") cfg.enable_companion_orders = parse_bool(val, cfg.enable_companion_orders);
            else if (key == "fixnpcpronouns") cfg.fix_npc_pronouns = parse_bool(val, cfg.fix_npc_pronouns);
            else if (key == "autofollowonsummon") cfg.auto_follow_on_summon = parse_bool(val, cfg.auto_follow_on_summon);
            else if (key == "enableaffectionbuff") cfg.enable_affection_buff = parse_bool(val, cfg.enable_affection_buff);
            else if (key == "affectionbuffskillkey") cfg.affection_buff_skill_key = parse_u32(val, cfg.affection_buff_skill_key);
            else if (key == "affectionbuffcooldownseconds") cfg.affection_buff_cooldown_seconds = parse_u32(val, cfg.affection_buff_cooldown_seconds);
            else if (key == "enablereallipkiss") cfg.enable_real_lip_kiss = parse_bool(val, cfg.enable_real_lip_kiss);
            else if (key == "relabelcheekkissprompt") cfg.relabel_cheek_kiss_prompt = parse_bool(val, cfg.relabel_cheek_kiss_prompt);
            else if (key == "kissdurationseconds") cfg.kiss_duration_seconds = parse_u32(val, cfg.kiss_duration_seconds);
            else if (key == "kissheadtiltdegrees") cfg.kiss_head_tilt_degrees = parse_u32(val, cfg.kiss_head_tilt_degrees);
            else if (key == "extraspouseinteractions") cfg.extra_spouse_interactions = trim(val);
        } else if (section == "banter") {
            if (key == "enablebanter") cfg.enable_banter = parse_bool(val, cfg.enable_banter);
            else if (key == "enablenativevoicebarks") cfg.enable_native_voice_barks = parse_bool(val, cfg.enable_native_voice_barks);
            else if (key == "enablecustombanter") cfg.enable_custom_banter = parse_bool(val, cfg.enable_custom_banter);
            else if (key == "enablecustomvoicepacks") cfg.enable_custom_voice_packs = parse_bool(val, cfg.enable_custom_voice_packs);
            else if (key == "witchvoiceprofile" || key == "voiceprofile" || key == "witchbantervoice") {
                const std::string v = to_lower(trim(val));
                if (v == "auto" || v == "none" || v == "default" || v == "0") cfg.witch_voice_profile = WitchVoiceProfile::Auto;
                else if (v == "witch" || v == "generic" || v == "1") cfg.witch_voice_profile = WitchVoiceProfile::Witch;
                else if (v == "areciel" || v == "power" || v == "2") cfg.witch_voice_profile = WitchVoiceProfile::Areciel;
                else if (v == "elowen" || v == "wisdom" || v == "3") cfg.witch_voice_profile = WitchVoiceProfile::Elowen;
                else if (v == "bari" || v == "goodness" || v == "4") cfg.witch_voice_profile = WitchVoiceProfile::Bari;
                else if (v == "lyseleah" || v == "modesty" || v == "5") cfg.witch_voice_profile = WitchVoiceProfile::Lyseleah;
            }
            else if (key == "customvoicevolumepercent") cfg.custom_voice_volume_percent = parse_u32(val, cfg.custom_voice_volume_percent);
            else if (key == "bantercooldownseconds") cfg.banter_cooldown_seconds = parse_u32(val, cfg.banter_cooldown_seconds);
            else if (key == "idlebanterintervalseconds") cfg.idle_banter_interval_seconds = parse_u32(val, cfg.idle_banter_interval_seconds);
            else if (key == "bantersubtitledurationseconds") cfg.banter_subtitle_duration_seconds = parse_u32(val, cfg.banter_subtitle_duration_seconds);
            else if (key == "bantersubtitleopacity") cfg.banter_subtitle_opacity = parse_u32(val, cfg.banter_subtitle_opacity);
            else if (key == "bantersubtitlebottomoffsetpx") cfg.banter_subtitle_bottom_offset_px = parse_u32(val, cfg.banter_subtitle_bottom_offset_px);
        } else if (section == "combat") {
            if (key == "enablespousecombat") cfg.enable_spouse_combat = parse_bool(val, cfg.enable_spouse_combat);
            else if (key == "spousecombatmode") {
                const std::string m = to_lower(trim(val));
                if (m == "passive" || m == "stayout" || m == "stay_out" || m == "noncombat" || m == "0") {
                    cfg.spouse_combat_mode = SpouseCombatMode::Passive;
                } else if (m == "fight" || m == "combat" || m == "assist" || m == "aggressive" || m == "1") {
                    cfg.spouse_combat_mode = SpouseCombatMode::Fight;
                }
            }
            else if (key == "autoequipweapon") cfg.auto_equip_weapon = parse_bool(val, cfg.auto_equip_weapon);
            else if (key == "spouseweaponitemkey") cfg.spouse_weapon_item_key = parse_u32(val, cfg.spouse_weapon_item_key);
            else if (key == "spouseoffhanditemkey") cfg.spouse_offhand_item_key = parse_u32(val, cfg.spouse_offhand_item_key);
            else if (key == "spousearmoritemkey") cfg.spouse_armor_item_key = parse_u32(val, cfg.spouse_armor_item_key);
            else if (key == "spouseaccessoryitemkey") cfg.spouse_accessory_item_key = parse_u32(val, cfg.spouse_accessory_item_key);
            else if (key == "syncplayeraggroinfightmode") cfg.sync_player_aggro_in_fight_mode = parse_bool(val, cfg.sync_player_aggro_in_fight_mode);
            else if (key == "enablewitchcombatmagic") cfg.enable_witch_combat_magic = parse_bool(val, cfg.enable_witch_combat_magic);
            else if (key == "witchschooloverride" || key == "nonwitchschool" || key == "witchpowersschool") {
                const std::string v = to_lower(trim(val));
                if (v == "auto" || v == "none" || v == "off" || v == "0") cfg.witch_school_override = WitchSchoolOverride::Auto;
                else if (v == "power" || v == "fire" || v == "1") cfg.witch_school_override = WitchSchoolOverride::Power;
                else if (v == "wisdom" || v == "frost" || v == "ice" || v == "lightning" || v == "2") cfg.witch_school_override = WitchSchoolOverride::Wisdom;
                else if (v == "goodness" || v == "wind" || v == "storm" || v == "3") cfg.witch_school_override = WitchSchoolOverride::Goodness;
                else if (v == "modesty" || v == "abyss" || v == "void" || v == "4") cfg.witch_school_override = WitchSchoolOverride::Modesty;
            }
            else if (key == "witchmagicblessingplayer") cfg.witch_magic_blessing_player = parse_bool(val, cfg.witch_magic_blessing_player);
            else if (key == "witchambientauraidle") {
                cfg.witch_ambient_aura_idle = parse_bool(val, cfg.witch_ambient_aura_idle);
                saw_legacy_aura_idle = true;
            }
            else if (key == "witchambientaurakey") cfg.witch_ambient_aura_key = parse_u32(val, cfg.witch_ambient_aura_key);
            else if (key == "witchambientaurascale") cfg.witch_ambient_aura_scale = std::clamp(parse_u32(val, cfg.witch_ambient_aura_scale), 10u, 100u);
            else if (key == "auramode") {
                cfg.aura_mode = parse_aura_mode(val, cfg.aura_mode);
                saw_explicit_aura_mode = true;
            }
            else if (key == "aurascalepercent" || key == "aurascale") cfg.aura_scale_percent = parse_u32(val, cfg.aura_scale_percent);
            else if (key == "aurahandpulsems") cfg.aura_hand_pulse_ms = parse_u32(val, cfg.aura_hand_pulse_ms);
            else if (key == "aurablacklistedkeys") cfg.aura_blacklisted_keys = parse_u32_csv(val);
            else if (parse_aura_layer_ini_key(key, val, cfg.aura_profiles)) {}
            else if (key == "witchmagiccooldownseconds") cfg.witch_magic_cooldown_seconds = parse_u32(val, cfg.witch_magic_cooldown_seconds);
            else if (key == "witchdivinepowerpercent" || key == "divinepowerpercent") cfg.witch_divine_power_percent = parse_u32(val, cfg.witch_divine_power_percent);
            else if (key == "witchpowerspellkey") cfg.witch_power_spell_key = parse_u32(val, cfg.witch_power_spell_key);
            else if (key == "witchwisdomspellkey") cfg.witch_wisdom_spell_key = parse_u32(val, cfg.witch_wisdom_spell_key);
            else if (key == "witchgoodnessspellkey") cfg.witch_goodness_spell_key = parse_u32(val, cfg.witch_goodness_spell_key);
            else if (key == "witchmodestyspellkey") cfg.witch_modesty_spell_key = parse_u32(val, cfg.witch_modesty_spell_key);
        } else if (section == "aura" || section == "auras" || section == "vfx") {
            if (key == "auramode" || key == "mode") {
                cfg.aura_mode = parse_aura_mode(val, cfg.aura_mode);
                saw_explicit_aura_mode = true;
            }
            else if (key == "aurascalepercent" || key == "aurascale" || key == "scalepercent") cfg.aura_scale_percent = parse_u32(val, cfg.aura_scale_percent);
            else if (key == "aurahandpulsems" || key == "handpulsems") cfg.aura_hand_pulse_ms = parse_u32(val, cfg.aura_hand_pulse_ms);
            else if (key == "aurablacklistedkeys" || key == "blacklistedkeys") cfg.aura_blacklisted_keys = parse_u32_csv(val);
            else parse_aura_layer_ini_key(key, val, cfg.aura_profiles);
        } else if (section == "mount" || section == "riding") {
            if (key == "enableridetogether") cfg.enable_ride_together = parse_bool(val, cfg.enable_ride_together);
            else if (key == "autoridewithplayer") cfg.auto_ride_with_player = parse_bool(val, cfg.auto_ride_with_player);
        } else if (section == "wardrobe" || section == "outfit" || section == "outfits") {
            if (key == "enablespousewardrobe") cfg.enable_spouse_wardrobe = parse_bool(val, cfg.enable_spouse_wardrobe);
            else if (key == "autoapplysavedoutfit") cfg.auto_apply_saved_outfit = parse_bool(val, cfg.auto_apply_saved_outfit);
        } else if (section == "mind" || section == "emotions" || section == "autonomy") {
            if (key == "enablecompanionmind") cfg.enable_companion_mind = parse_bool(val, cfg.enable_companion_mind);
            else if (key == "enablemindexpressions") cfg.enable_mind_expressions = parse_bool(val, cfg.enable_mind_expressions);
            else if (key == "enablemindreactions") cfg.enable_mind_reactions = parse_bool(val, cfg.enable_mind_reactions);
            else if (key == "enablemindautonomy") cfg.enable_mind_autonomy = parse_bool(val, cfg.enable_mind_autonomy);
            else if (key == "mindallowautonomouscombat") cfg.mind_allow_autonomous_combat = parse_bool(val, cfg.mind_allow_autonomous_combat);
            else if (key == "mindallowautonomousaffection") cfg.mind_allow_autonomous_affection = parse_bool(val, cfg.mind_allow_autonomous_affection);
            else if (key == "mindautonomycooldownseconds") cfg.mind_autonomy_cooldown_seconds = parse_u32(val, cfg.mind_autonomy_cooldown_seconds);
            else if (key == "mindexpressionintensitypercent") cfg.mind_expression_intensity_percent = parse_u32(val, cfg.mind_expression_intensity_percent);
            else if (key == "enablewitchjealousy" || key == "enablejealousy") cfg.enable_witch_jealousy = parse_bool(val, cfg.enable_witch_jealousy);
            else if (key == "witchjealousyradiusmeters" || key == "jealousyradiusmeters") cfg.witch_jealousy_radius_m = parse_u32(val, cfg.witch_jealousy_radius_m);
            else if (key == "witchjealousycooldownseconds" || key == "jealousycooldownseconds") cfg.witch_jealousy_cooldown_seconds = parse_u32(val, cfg.witch_jealousy_cooldown_seconds);
            else if (key == "enablekisswhispers" || key == "kisswhispers") cfg.enable_kiss_whispers = parse_bool(val, cfg.enable_kiss_whispers);
        } else if (section == "hotkeys") {
            if (key == "togglemenu" || key == "openmenu" || key == "hotkeymenu") cfg.hotkey_menu = parse_hotkey_value(val, cfg.hotkey_menu);
            else if (key == "toggleenabled") cfg.hotkey_toggle = parse_hotkey_value(val, cfg.hotkey_toggle);
            else if (key == "dumpspousestatus") cfg.hotkey_dump = parse_hotkey_value(val, cfg.hotkey_dump);
            else if (key == "summonspouse") cfg.hotkey_summon = parse_hotkey_value(val, cfg.hotkey_summon);
            else if (key == "togglespousefollow") cfg.hotkey_toggle_follow = parse_hotkey_value(val, cfg.hotkey_toggle_follow);
            else if (key == "triggerspousebanter") cfg.hotkey_banter = parse_hotkey_value(val, cfg.hotkey_banter);
            else if (key == "togglespousecombatmode") cfg.hotkey_toggle_combat_mode = parse_hotkey_value(val, cfg.hotkey_toggle_combat_mode);
            else if (key == "equipspouseweapon") cfg.hotkey_equip_weapon = parse_hotkey_value(val, cfg.hotkey_equip_weapon);
            else if (key == "togglespouseride") cfg.hotkey_toggle_ride = parse_hotkey_value(val, cfg.hotkey_toggle_ride);
            else if (key == "togglespousewardrobe") cfg.hotkey_wardrobe = parse_hotkey_value(val, cfg.hotkey_wardrobe);
            else if (key == "openspouseshop" || key == "openspouseworkshop") cfg.hotkey_open_shop = parse_hotkey_value(val, cfg.hotkey_open_shop);
            else if (key == "kissspouse") cfg.hotkey_kiss = parse_hotkey_value(val, cfg.hotkey_kiss);
        }
    }

    if (!saw_explicit_aura_mode && saw_legacy_aura_idle) {
        cfg.aura_mode = cfg.witch_ambient_aura_idle ? AuraMode::AlwaysOn : AuraMode::CombatOnly;
    }
    // Automatically replace permanently blacklisted legacy/flare/bug keys in loaded profiles with
    // their verified flare-free default EffectInfo key while preserving user-tuned anchors, offsets, and scales.
    for (size_t s = 0; s < kAuraSchoolCount; ++s) {
        const WitchSchool ws = aura_index_to_witch_school(static_cast<int>(s));
        for (size_t l = 0; l < kAuraLayerCount; ++l) {
            auto& layer = cfg.aura_profiles[s].layers[l];
            if (layer.effect_key != 0u && is_builtin_blacklisted_aura_key(layer.effect_key)) {
                layer.effect_key = default_aura_layer_config(ws, l).effect_key;
            }
        }
    }
    return clamp_config(cfg);
}

std::string serialize_config(const SpouseJobsConfig& raw_cfg) {
    const SpouseJobsConfig cfg = clamp_config(raw_cfg);
    std::ostringstream out;
    out << "; Nax-SpouseJobs configuration (Crimson Desert)\n";
    out << "; Preserves Witch stores, merchant shops, blacksmiths, stables, and other NpcInfo services on married spouses.\n\n";
    out << "[General]\n";
    out << "Enabled=" << (cfg.enabled ? 1 : 0) << "\n";
    out << "PreserveWitches=" << (cfg.preserve_witches ? 1 : 0) << "\n";
    out << "PreserveAllJobNpcs=" << (cfg.preserve_all_job_npcs ? 1 : 0) << "\n";
    out << "LiveDynamicGuard=" << (cfg.live_dynamic_guard ? 1 : 0) << "\n";
    out << "AudioFeedback=" << (cfg.audio_feedback ? 1 : 0) << "\n";
    out << "; Hub UI language (en = English, de = Deutsch, or any NaxSpouseJobs_lang\\<code>.ini file such as zh-cn or pt-br).\n";
    out << "Language=" << cfg.language_code << "\n";
    out << "; Hub and subtitle UI scale percentage (0 = Auto for 1440p/4K/DLDSR, or 75-200 manual).\n";
    out << "UiScalePercent=" << cfg.ui_scale_percent << "\n\n";
    out << "[Romance]\n";
    out << "; Expose vanilla spouse affection interactions (hug, kiss if present, pet, lift, scenery, sit together) on married spouses.\n";
    out << "EnableRomanceInteractions=" << (cfg.enable_romance_interactions ? 1 : 0) << "\n";
    out << "; Expose vanilla companion order interactions (Npc_Order_Follow, Npc_Order_Follow_Defensive) on your married spouse's radial menu.\n";
    out << "EnableCompanionOrders=" << (cfg.enable_companion_orders ? 1 : 0) << "\n";
    out << "; Dynamically replace singular gender-neutral NPC chat prompts (such as 'Get to know them') with 'her'/'him' matching the nearby NPC's gender.\n";
    out << "FixNpcPronouns=" << (cfg.fix_npc_pronouns ? 1 : 0) << "\n";
    out << "; Automatically join your summoned married spouse into your native Party (follow + combat assist) when using SummonSpouse.\n";
    out << "AutoFollowOnSummon=" << (cfg.auto_follow_on_summon ? 1 : 0) << "\n";
    out << "; Apply a timed stamina/recovery buff when showing affection to your married spouse.\n";
    out << "EnableAffectionBuff=" << (cfg.enable_affection_buff ? 1 : 0) << "\n";
    out << "; Vanilla SkillInfo key used for the affection buff (default 10030; 0 disables).\n";
    out << "AffectionBuffSkillKey=" << cfg.affection_buff_skill_key << "\n";
    out << "AffectionBuffCooldownSeconds=" << cfg.affection_buff_cooldown_seconds << "\n";
    out << "; Transform the vanilla Cheek Kiss into a real lip-to-lip embrace kiss (and enable direct Kiss Spouse from Hub/hotkey).\n";
    out << "EnableRealLipKiss=" << (cfg.enable_real_lip_kiss ? 1 : 0) << "\n";
    out << "; Relabel 'Kiss on the cheek' / 'Cheek Kiss' radial prompts to 'Kiss' when near your married spouse.\n";
    out << "RelabelCheekKissPrompt=" << (cfg.relabel_cheek_kiss_prompt ? 1 : 0) << "\n";
    out << "; Duration in seconds for direct Kiss Spouse embrace (3-10; radial Cheek Kiss tracks its full 7.4s animation).\n";
    out << "KissDurationSeconds=" << cfg.kiss_duration_seconds << "\n";
    out << "; Complementary head tilt angle in degrees during the lip-to-lip kiss (0-25, prevents nose clipping).\n";
    out << "KissHeadTiltDegrees=" << cfg.kiss_head_tilt_degrees << "\n";
    out << "; Optional comma-separated InteractionInfo names or numeric keys to add to married spouses.\n";
    out << "ExtraSpouseInteractions=" << cfg.extra_spouse_interactions << "\n\n";
    out << "[Banter]\n";
    out << "; Master toggle for married spouse situational banter (native vanilla voice barks + custom subtitle lines).\n";
    out << "EnableBanter=" << (cfg.enable_banter ? 1 : 0) << "\n";
    out << "; Play your spouse's real recorded vanilla voice lines via Crimson Desert's native ClientAIDialogPlayer.\n";
    out << "EnableNativeVoiceBarks=" << (cfg.enable_native_voice_barks ? 1 : 0) << "\n";
    out << "; Display customizable Panam-style situational banter lines from NaxSpouseBanter.ini in a dark click-through subtitle bar.\n";
    out << "EnableCustomBanter=" << (cfg.enable_custom_banter ? 1 : 0) << "\n";
    out << "; Play optional local .wav voice clips from NaxSpouseVoices\\ alongside custom banter lines with real-time lip-sync.\n";
    out << "EnableCustomVoicePacks=" << (cfg.enable_custom_voice_packs ? 1 : 0) << "\n";
    out << "; Optional Witch banter and voice pack override for any spouse (Auto, Witch, Areciel, Elowen, Bari, Lyseleah).\n";
    out << "WitchVoiceProfile=" << witch_voice_profile_name(cfg.witch_voice_profile) << "\n";
    out << "; Playback volume percentage for custom banter .wav voice packs (0-100).\n";
    out << "CustomVoiceVolumePercent=" << cfg.custom_voice_volume_percent << "\n";
    out << "BanterCooldownSeconds=" << cfg.banter_cooldown_seconds << "\n";
    out << "IdleBanterIntervalSeconds=" << cfg.idle_banter_interval_seconds << "\n";
    out << "BanterSubtitleDurationSeconds=" << cfg.banter_subtitle_duration_seconds << "\n";
    out << "BanterSubtitleOpacity=" << cfg.banter_subtitle_opacity << "\n";
    out << "BanterSubtitleBottomOffsetPx=" << cfg.banter_subtitle_bottom_offset_px << "\n\n";
    out << "[Combat]\n";
    out << "; Master toggle for married spouse combat mode (Fight Together / Stay Out of Fights) and INI weapon equipping.\n";
    out << "EnableSpouseCombat=" << (cfg.enable_spouse_combat ? 1 : 0) << "\n";
    out << "; Combat behavior while your spouse follows you: Fight (assist in combat) or Passive (stay out of fights).\n";
    out << "SpouseCombatMode=" << (cfg.spouse_combat_mode == SpouseCombatMode::Passive ? "Passive" : "Fight") << "\n";
    out << "; Automatically equip SpouseWeaponItemKey onto your married spouse when spawned in Fight mode.\n";
    out << "AutoEquipWeapon=" << (cfg.auto_equip_weapon ? 1 : 0) << "\n";
    out << "; Optional vanilla ItemInfo key to equip onto your married spouse (0 = keep NPC's native weapon/skills).\n";
    out << "SpouseWeaponItemKey=" << cfg.spouse_weapon_item_key << "\n";
    out << "SpouseOffhandItemKey=" << cfg.spouse_offhand_item_key << "\n";
    out << "SpouseArmorItemKey=" << cfg.spouse_armor_item_key << "\n";
    out << "SpouseAccessoryItemKey=" << cfg.spouse_accessory_item_key << "\n";
    out << "; Mirror your combat aggro onto your following spouse in Fight mode so civilian/witch spouses actively engage.\n";
    out << "SyncPlayerAggroInFightMode=" << (cfg.sync_player_aggro_in_fight_mode ? 1 : 0) << "\n";
    out << "; Allow married Witch spouses (Power, Wisdom, Goodness, Modesty) to cast elemental magic at engaged enemies in Fight mode.\n";
    out << "EnableWitchCombatMagic=" << (cfg.enable_witch_combat_magic ? 1 : 0) << "\n";
    out << "; Grant Witch combat spells, auras, and Loadout bonuses to a non-Witch spouse (Auto, Power, Wisdom, Goodness, Modesty).\n";
    out << "WitchSchoolOverride=" << witch_school_override_name(cfg.witch_school_override) << "\n";
    out << "; Grant the Witch's elemental combat blessing to the player when she casts combat magic.\n";
    out << "WitchMagicBlessingPlayer=" << (cfg.witch_magic_blessing_player ? 1 : 0) << "\n";
    out << "; Legacy ambient aura compatibility keys (superseded by the [Aura] section below; preserved on load without overwriting 3-layer keys).\n";
    out << "WitchAmbientAuraIdle=" << (cfg.witch_ambient_aura_idle ? 1 : 0) << "\n";
    out << "WitchAmbientAuraKey=" << cfg.witch_ambient_aura_key << "\n";
    out << "WitchAmbientAuraScale=" << cfg.witch_ambient_aura_scale << "\n";
    out << "WitchMagicCooldownSeconds=" << cfg.witch_magic_cooldown_seconds << "\n";
    out << "; Witch spell power, cast speed, AoE, and bonus pulse scaling percentage (100-250).\n";
    out << "WitchDivinePowerPercent=" << cfg.witch_divine_power_percent << "\n";
    out << "; Optional SkillInfo key overrides per Witch school (0 = auto-discover elemental spell from SkillInfo).\n";
    out << "WitchPowerSpellKey=" << cfg.witch_power_spell_key << "\n";
    out << "WitchWisdomSpellKey=" << cfg.witch_wisdom_spell_key << "\n";
    out << "WitchGoodnessSpellKey=" << cfg.witch_goodness_spell_key << "\n";
    out << "WitchModestySpellKey=" << cfg.witch_modesty_spell_key << "\n\n";
    out << "[Aura]\n";
    out << "; Per-element 3-layer native visual aura mode: Off, AlwaysOn, or CombatOnly.\n";
    out << "AuraMode=" << aura_mode_name(cfg.aura_mode) << "\n";
    out << "; Global scale multiplier percentage (25-200) applied across all 3 aura layers.\n";
    out << "AuraScalePercent=" << cfg.aura_scale_percent << "\n";
    out << "; Minimum pulse interval in milliseconds (350-3000) for optional LeftHand/RightHand accents.\n";
    out << "AuraHandPulseMs=" << cfg.aura_hand_pulse_ms << "\n";
    out << "; Comma-separated EffectInfo keys blacklisted from the Aura Tuner and runtime aura controller.\n";
    out << "AuraBlacklistedKeys=" << format_u32_csv(cfg.aura_blacklisted_keys) << "\n";
    for (int s = 0; s < static_cast<int>(kAuraSchoolCount); ++s) {
        const char* sp = aura_school_ini_prefix(s);
        for (size_t l = 0; l < kAuraLayerCount; ++l) {
            const auto& lc = cfg.aura_profiles[static_cast<size_t>(s)].layers[l];
            const size_t lnum = l + 1u;
            out << "Aura" << sp << "L" << lnum << "Key=" << lc.effect_key << "\n";
            out << "Aura" << sp << "L" << lnum << "Anchor=" << aura_anchor_name(lc.anchor) << "\n";
            out << "Aura" << sp << "L" << lnum << "OffsetX=" << format_f32_2dp(lc.offset_x) << "\n";
            out << "Aura" << sp << "L" << lnum << "OffsetY=" << format_f32_2dp(lc.offset_y) << "\n";
            out << "Aura" << sp << "L" << lnum << "OffsetZ=" << format_f32_2dp(lc.offset_z) << "\n";
            out << "Aura" << sp << "L" << lnum << "Scale=" << lc.scale_pct << "\n";
            out << "Aura" << sp << "L" << lnum << "Tint=" << format_aura_tint_hex(lc.tint_rgb) << "\n";
        }
    }
    out << "\n";
    out << "[Mount]\n";
    out << "; Master toggle for Horse and Wyvern co-riding (dynamically adds a passenger seat to single-seat mounts in RAM).\n";
    out << "EnableRideTogether=" << (cfg.enable_ride_together ? 1 : 0) << "\n";
    out << "; Automatically mount your following married spouse onto seat 1 when you mount a Horse or Wyvern, and dismount her when you dismount.\n";
    out << "AutoRideWithPlayer=" << (cfg.auto_ride_with_player ? 1 : 0) << "\n\n";
    out << "[Wardrobe]\n";
    out << "; Master toggle for live Spouse Wardrobe outfit customization (zero code patches, browses live engine PartPrefabs).\n";
    out << "EnableSpouseWardrobe=" << (cfg.enable_spouse_wardrobe ? 1 : 0) << "\n";
    out << "; Automatically re-apply your spouse's saved outfit from NaxSpouseOutfits.ini whenever she spawns or reloads.\n";
    out << "AutoApplySavedOutfit=" << (cfg.auto_apply_saved_outfit ? 1 : 0) << "\n\n";
    out << "[Mind]\n";
    out << "; Master toggle for Companion Mind (persistent mood, memory, procedural facial expressions, world reactions, and autonomous decisions).\n";
    out << "EnableCompanionMind=" << (cfg.enable_companion_mind ? 1 : 0) << "\n";
    out << "; Drive subtle continuous facial expressions (brows, cheeks, eyelids, lip corners) from your spouse's live emotion.\n";
    out << "EnableMindExpressions=" << (cfg.enable_mind_expressions ? 1 : 0) << "\n";
    out << "; React dynamically to combat, low HP, harsh weather, nightfall, wardrobe swaps, and shop-only visits.\n";
    out << "EnableMindReactions=" << (cfg.enable_mind_reactions ? 1 : 0) << "\n";
    out << "; Allow your spouse's Utility AI to make autonomous combat and social decisions based on mood and personality.\n";
    out << "EnableMindAutonomy=" << (cfg.enable_mind_autonomy ? 1 : 0) << "\n";
    out << "; Allow autonomous combat decisions (protective Witch blessings, pressing aggro, tactical pullback, auto weapon draw).\n";
    out << "MindAllowAutonomousCombat=" << (cfg.mind_allow_autonomous_combat ? 1 : 0) << "\n";
    out << "; Allow warm, affectionate spouses to spontaneously initiate an embrace/kiss when calm and out of combat.\n";
    out << "MindAllowAutonomousAffection=" << (cfg.mind_allow_autonomous_affection ? 1 : 0) << "\n";
    out << "; Minimum seconds between autonomous Utility AI actions (5-300).\n";
    out << "MindAutonomyCooldownSeconds=" << cfg.mind_autonomy_cooldown_seconds << "\n";
    out << "; Strength percentage for procedural mood facial expressions (0-150).\n";
    out << "MindExpressionIntensityPercent=" << cfg.mind_expression_intensity_percent << "\n";
    out << "; Trigger jealous glares and possessive warnings when you linger near other female NPCs with a Witch spouse.\n";
    out << "EnableWitchJealousy=" << (cfg.enable_witch_jealousy ? 1 : 0) << "\n";
    out << "WitchJealousyRadiusMeters=" << cfg.witch_jealousy_radius_m << "\n";
    out << "WitchJealousyCooldownSeconds=" << cfg.witch_jealousy_cooldown_seconds << "\n";
    out << "; Play breathless mid-kiss whispers during Beat 3 of lip-to-lip embraces.\n";
    out << "EnableKissWhispers=" << (cfg.enable_kiss_whispers ? 1 : 0) << "\n\n";
    out << "[Hotkeys]\n";
    out << "; Press ToggleMenu (default Ctrl+F2) in-game to open the Dark-Mode SpouseJobs Hub (Wardrobe, Actions, Toggles, and Click-to-Rebind Hotkeys).\n";
    out << "; All other hotkeys default to None so they never collide with sibling plugins; rebind any key live inside the Hub UI.\n";
    out << "ToggleMenu=" << hotkey_name(cfg.hotkey_menu) << "\n";
    out << "ToggleEnabled=" << hotkey_name(cfg.hotkey_toggle) << "\n";
    out << "DumpSpouseStatus=" << hotkey_name(cfg.hotkey_dump) << "\n";
    out << "SummonSpouse=" << hotkey_name(cfg.hotkey_summon) << "\n";
    out << "ToggleSpouseFollow=" << hotkey_name(cfg.hotkey_toggle_follow) << "\n";
    out << "TriggerSpouseBanter=" << hotkey_name(cfg.hotkey_banter) << "\n";
    out << "ToggleSpouseCombatMode=" << hotkey_name(cfg.hotkey_toggle_combat_mode) << "\n";
    out << "EquipSpouseWeapon=" << hotkey_name(cfg.hotkey_equip_weapon) << "\n";
    out << "ToggleSpouseRide=" << hotkey_name(cfg.hotkey_toggle_ride) << "\n";
    out << "ToggleSpouseWardrobe=" << hotkey_name(cfg.hotkey_wardrobe) << "\n";
    out << "OpenSpouseShop=" << hotkey_name(cfg.hotkey_open_shop) << "\n";
    out << "KissSpouse=" << hotkey_name(cfg.hotkey_kiss) << "\n";
    return out.str();
}

ConfigLoadStatus load_or_create_config_file(const std::wstring& path, SpouseJobsConfig& out_cfg) {
    std::string text;
    if (read_file_text(path, text)) {
        out_cfg = parse_config_text(text);
        return ConfigLoadStatus::Loaded;
    }
    out_cfg = default_config();
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND) {
        return ConfigLoadStatus::FailedToWriteDefault;
    }
    const std::string content = serialize_config(out_cfg);
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return ConfigLoadStatus::FailedToWriteDefault;
    }
    DWORD written = 0;
    const BOOL ok = WriteFile(h, content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
    CloseHandle(h);
    if (!ok || written != static_cast<DWORD>(content.size())) {
        DeleteFileW(path.c_str());
        return ConfigLoadStatus::FailedToWriteDefault;
    }
    return ConfigLoadStatus::Created;
}

bool reload_config_file(const std::wstring& path, SpouseJobsConfig& out_cfg) {
    std::string text;
    if (!read_file_text(path, text) || text.empty()) {
        return false;
    }
    out_cfg = parse_config_text(text);
    return true;
}

bool save_config_file(const std::wstring& path, const SpouseJobsConfig& cfg) {
    return write_file_atomic(path, serialize_config(cfg));
}

} // namespace nax::sj
