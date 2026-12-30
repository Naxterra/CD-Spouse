#include "sj_model.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace nax::sj {

namespace {

bool contains_ci(const std::string& haystack, const char* needle) noexcept {
    if (!needle || *needle == '\0') {
        return false;
    }
    const size_t nlen = std::char_traits<char>::length(needle);
    if (haystack.size() < nlen) {
        return false;
    }
    for (size_t i = 0; i + nlen <= haystack.size(); ++i) {
        bool match = true;
        for (size_t j = 0; j < nlen; ++j) {
            if (std::tolower(static_cast<unsigned char>(haystack[i + j])) !=
                std::tolower(static_cast<unsigned char>(needle[j]))) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

} // namespace

bool is_witch_store_character(const std::string& char_name, const std::string& store_name) noexcept {
    if (contains_ci(char_name, "witch_store")) {
        return true;
    }
    if (contains_ci(store_name, "_witch") && contains_ci(store_name, "store_")) {
        return true;
    }
    return false;
}

WitchSchool classify_witch_school(const std::string& char_name, const std::string& store_name) noexcept {
    if (!is_witch_store_character(char_name, store_name) && !contains_ci(char_name, "witch")) {
        return WitchSchool::None;
    }
    if (contains_ci(char_name, "power") || contains_ci(store_name, "crim")) {
        return WitchSchool::Power;
    }
    if (contains_ci(char_name, "wisdom") || contains_ci(store_name, "her")) {
        return WitchSchool::Wisdom;
    }
    if (contains_ci(char_name, "goodness") || contains_ci(store_name, "pai")) {
        return WitchSchool::Goodness;
    }
    if (contains_ci(char_name, "modesty") || contains_ci(store_name, "dem")) {
        return WitchSchool::Modesty;
    }
    return is_witch_store_character(char_name, store_name) ? WitchSchool::Power : WitchSchool::None;
}

const char* witch_school_name(WitchSchool school) noexcept {
    switch (school) {
        case WitchSchool::Power: return "Power (Fire)";
        case WitchSchool::Wisdom: return "Wisdom (Frost/Lightning)";
        case WitchSchool::Goodness: return "Goodness (Wind/Restoration)";
        case WitchSchool::Modesty: return "Modesty (Abyss/Protection)";
        case WitchSchool::None: break;
    }
    return "None";
}

const char* witch_spell_kind_name(WitchSpellKind kind) noexcept {
    switch (kind) {
        case WitchSpellKind::SingleTarget: return "SingleTarget";
        case WitchSpellKind::AoE: return "AoE";
        case WitchSpellKind::Heal: return "Heal";
        case WitchSpellKind::Buff: return "Buff";
        case WitchSpellKind::None: break;
    }
    return "None";
}

WitchSchool resolve_effective_witch_school(WitchSchool native_school, WitchSchoolOverride school_override) noexcept {
    if (native_school != WitchSchool::None) {
        return native_school;
    }
    switch (school_override) {
        case WitchSchoolOverride::Power: return WitchSchool::Power;
        case WitchSchoolOverride::Wisdom: return WitchSchool::Wisdom;
        case WitchSchoolOverride::Goodness: return WitchSchool::Goodness;
        case WitchSchoolOverride::Modesty: return WitchSchool::Modesty;
        case WitchSchoolOverride::Auto: break;
    }
    return WitchSchool::None;
}

bool effective_witch_banter_enabled(bool is_native_witch, WitchVoiceProfile voice_profile) noexcept {
    return is_native_witch || (voice_profile != WitchVoiceProfile::Auto);
}

const wchar_t* witch_voice_profile_folder(WitchVoiceProfile profile) noexcept {
    switch (profile) {
        case WitchVoiceProfile::Witch: return L"Witch";
        case WitchVoiceProfile::Areciel: return L"Character_Areciel";
        case WitchVoiceProfile::Elowen: return L"Character_Elowen";
        case WitchVoiceProfile::Bari: return L"Character_Bari";
        case WitchVoiceProfile::Lyseleah: return L"Character_Lyseleah";
        case WitchVoiceProfile::Auto: break;
    }
    return nullptr;
}

bool is_safe_witch_combat_skill_name(std::string_view skill_name) noexcept {
    if (skill_name.size() < 4u || skill_name.size() > 96u) {
        return false;
    }
    const std::string s(skill_name);
    if (contains_ci(s, "instantdeath") || contains_ci(s, "oneshot") || contains_ci(s, "_kill_") ||
        contains_ci(s, "instantkill") || contains_ci(s, "immune") || contains_ci(s, "resist") ||
        contains_ci(s, "test") || contains_ci(s, "debug") || contains_ci(s, "cutscene") ||
        contains_ci(s, "seq_") || contains_ci(s, "quest") || contains_ci(s, "dummy") ||
        contains_ci(s, "trap") || contains_ci(s, "decrease_mp") || contains_ci(s, "passive") ||
        contains_ci(s, "_gm_") || contains_ci(s, "_die_") || contains_ci(s, "suicide") ||
        contains_ci(s, "bossphase") || contains_ci(s, "check_") || contains_ci(s, "_ship") ||
        contains_ci(s, "kliff_mp") || contains_ci(s, "_mp") || contains_ci(s, "mpfire") ||
        contains_ci(s, "mpice") || contains_ci(s, "mplightning") || contains_ci(s, "mpwind") ||
        contains_ci(s, "falling") || contains_ci(s, "materialskill") || contains_ci(s, "_nodead") ||
        contains_ci(s, "ignorefatal") || contains_ci(s, "damage_collision") || contains_ci(s, "damage_min") ||
        contains_ci(s, "repeat_increase") || contains_ci(s, "removefire") || contains_ci(s, "warmachine") ||
        contains_ci(s, "gimmick") || contains_ci(s, "rotationbash") || contains_ci(s, "drowning") ||
        contains_ci(s, "climb") || contains_ci(s, "clearfire") || contains_ci(s, "clearice") ||
        contains_ci(s, "burnend") || contains_ci(s, "unfreeze") || contains_ci(s, "nolimit") ||
        contains_ci(s, "jijeongta_lightning")) {
        return false;
    }
    return true;
}

int score_witch_offense_skill(WitchSchool school, std::string_view skill_name) noexcept {
    if (school == WitchSchool::None || !is_safe_witch_combat_skill_name(skill_name)) {
        return 0;
    }
    const std::string s(skill_name);
    if (contains_ci(s, "buff") || contains_ci(s, "heal") || contains_ci(s, "recovery") ||
        contains_ci(s, "shield") || contains_ci(s, "imbue")) {
        return 0;
    }
    switch (school) {
        case WitchSchool::Power:
            if (contains_ci(s, "jijeongta_fire")) return 108;
            if (s == "Damage_Fire") return 104;
            if (contains_ci(s, "firepillar")) return 100;
            if (contains_ci(s, "tristar_attack_fire")) return 96;
            if (contains_ci(s, "repeat_firedamage")) return 94;
            if (contains_ci(s, "firefist")) return 90;
            if (contains_ci(s, "firearrow")) return 85;
            if (contains_ci(s, "flamethrower")) return 80;
            if (contains_ci(s, "tristar_breath_fire")) return 78;
            if (contains_ci(s, "fire") || contains_ci(s, "flame")) return 60;
            return 0;
        case WitchSchool::Wisdom:
            if (contains_ci(s, "jijeongta_ice")) return 106;
            if (s == "Damage_Lightning") return 104;
            if (s == "Damage_Ice") return 102;
            if (contains_ci(s, "icetornado")) return 100;
            if (contains_ci(s, "icearea")) return 95;
            if (contains_ci(s, "tristar_attack_lightning") || contains_ci(s, "tristar_attack_ice")) return 94;
            if (contains_ci(s, "repeat_lightningdamage") || contains_ci(s, "repeat_icedamage")) return 92;
            if (contains_ci(s, "lightning")) return 90;
            if (contains_ci(s, "icethrower")) return 88;
            if (contains_ci(s, "hugeice")) return 80;
            if (contains_ci(s, "ice") || contains_ci(s, "frost") || contains_ci(s, "shock")) return 60;
            return 0;
        case WitchSchool::Goodness:
            if (contains_ci(s, "wind") && !contains_ci(s, "window")) return 95;
            if (s == "Damage_Lightning") return 92;
            if (contains_ci(s, "tristar_attack_lightning")) return 90;
            if (contains_ci(s, "repeat_lightningdamage")) return 88;
            if (contains_ci(s, "lightning")) return 85;
            if (contains_ci(s, "icetornado")) return 75;
            if (contains_ci(s, "storm") || contains_ci(s, "shock")) return 65;
            if (contains_ci(s, "poison")) return 55;
            return 0;
        case WitchSchool::Modesty:
            if (contains_ci(s, "jijeongta_ice")) return 104;
            if (contains_ci(s, "abyss") && !contains_ci(s, "abyssgear") && !contains_ci(s, "abysshp")) return 95;
            if (contains_ci(s, "repeat_empdamage")) return 92;
            if (contains_ci(s, "tristar_attack_lightning") || contains_ci(s, "tristar_attack_ice")) return 88;
            if (contains_ci(s, "repeat_lightningdamage") || contains_ci(s, "repeat_icedamage")) return 86;
            if (contains_ci(s, "lightning")) return 85;
            if (contains_ci(s, "icearea")) return 80;
            if (contains_ci(s, "shadow") || contains_ci(s, "dark") || contains_ci(s, "curse") || contains_ci(s, "poison")) return 70;
            return 0;
        case WitchSchool::None:
            break;
    }
    return 0;
}

int score_witch_aoe_skill(WitchSchool school, std::string_view skill_name) noexcept {
    if (school == WitchSchool::None || !is_safe_witch_combat_skill_name(skill_name)) {
        return 0;
    }
    const std::string s(skill_name);
    if (contains_ci(s, "buff") || contains_ci(s, "heal") || contains_ci(s, "recovery") ||
        contains_ci(s, "shield") || contains_ci(s, "imbue")) {
        return 0;
    }
    const bool has_area_hint =
        contains_ci(s, "area") || contains_ci(s, "tornado") || contains_ci(s, "pillar") ||
        contains_ci(s, "storm") || contains_ci(s, "wave") || contains_ci(s, "nova") ||
        contains_ci(s, "explosion") || contains_ci(s, "flamethrower") || contains_ci(s, "thrower") ||
        contains_ci(s, "blast") || contains_ci(s, "rain") || contains_ci(s, "aoe") ||
        contains_ci(s, "meteor") || contains_ci(s, "blizzard") || contains_ci(s, "tempest") ||
        contains_ci(s, "vortex") || contains_ci(s, "quake") || contains_ci(s, "wide") ||
        contains_ci(s, "field");

    int score = 0;
    switch (school) {
        case WitchSchool::Power:
            if (contains_ci(s, "firepillar")) score = 110;
            else if (contains_ci(s, "tristar_breath_fire")) score = 106;
            else if (contains_ci(s, "flamethrower")) score = 105;
            else if (contains_ci(s, "repeat_firedamage")) score = 98;
            else if ((contains_ci(s, "fire") || contains_ci(s, "flame")) && has_area_hint) score = 95;
            else if (contains_ci(s, "fire") || contains_ci(s, "flame")) score = 55;
            break;
        case WitchSchool::Wisdom:
            if (contains_ci(s, "icetornado")) score = 110;
            else if (contains_ci(s, "icearea")) score = 105;
            else if (contains_ci(s, "jijeongta_ice")) score = 104;
            else if (contains_ci(s, "repeat_lightningdamage") || contains_ci(s, "repeat_icedamage")) score = 102;
            else if (contains_ci(s, "tristar_breath_ice") || contains_ci(s, "tristar_breath_lightning")) score = 100;
            else if (contains_ci(s, "icethrower") || contains_ci(s, "hugeice")) score = 95;
            else if ((contains_ci(s, "ice") || contains_ci(s, "frost") || contains_ci(s, "lightning")) && has_area_hint) score = 90;
            else if (contains_ci(s, "lightning") || contains_ci(s, "ice") || contains_ci(s, "frost")) score = 55;
            break;
        case WitchSchool::Goodness:
            if (contains_ci(s, "storm") || contains_ci(s, "tornado") || contains_ci(s, "tempest") || contains_ci(s, "cyclone")) score = 105;
            else if (contains_ci(s, "tristar_breath_lightning")) score = 100;
            else if (contains_ci(s, "wind") && !contains_ci(s, "window") && has_area_hint) score = 95;
            else if (contains_ci(s, "repeat_lightningdamage")) score = 92;
            else if (contains_ci(s, "wind") && !contains_ci(s, "window")) score = 75;
            else if (contains_ci(s, "lightning")) score = 60;
            else if (contains_ci(s, "poison")) score = 55;
            break;
        case WitchSchool::Modesty:
            if (contains_ci(s, "abyss") && !contains_ci(s, "abyssgear") && !contains_ci(s, "abysshp") && has_area_hint) score = 110;
            else if (contains_ci(s, "repeat_empdamage")) score = 102;
            else if (contains_ci(s, "tristar_breath_ice") || contains_ci(s, "tristar_breath_lightning")) score = 98;
            else if (contains_ci(s, "icearea") || contains_ci(s, "icetornado")) score = 95;
            else if (contains_ci(s, "repeat_icedamage") || contains_ci(s, "repeat_lightningdamage")) score = 92;
            else if ((contains_ci(s, "shadow") || contains_ci(s, "dark") || contains_ci(s, "curse")) && has_area_hint) score = 90;
            else if (contains_ci(s, "abyss") && !contains_ci(s, "abyssgear") && !contains_ci(s, "abysshp")) score = 75;
            else if (contains_ci(s, "lightning")) score = 60;
            else if (contains_ci(s, "poison")) score = 55;
            break;
        case WitchSchool::None:
            break;
    }
    if (score > 0 && (contains_ci(s, "gimmick") || contains_ci(s, "_effect"))) {
        score = (score > 25) ? (score - 25) : 1;
    }
    return score;
}

int score_witch_heal_skill(WitchSchool school, std::string_view skill_name) noexcept {
    if (school == WitchSchool::None || !is_safe_witch_combat_skill_name(skill_name)) {
        return 0;
    }
    const std::string s(skill_name);
    if (contains_ci(s, "abysshp") || contains_ci(s, "damage") || contains_ci(s, "decrease") ||
        contains_ci(s, "drain") || contains_ci(s, "debuff") || contains_ci(s, "monster") ||
        contains_ci(s, "boss")) {
        return 0;
    }
    int score = 0;
    if (contains_ci(s, "hprecovery") || contains_ci(s, "recoveryhp") || contains_ci(s, "recovery_hp")) {
        score = 100;
    } else if (contains_ci(s, "heal") || contains_ci(s, "restorehp") || contains_ci(s, "restore_hp")) {
        score = 95;
    } else if (contains_ci(s, "regen") && contains_ci(s, "hp")) {
        score = 85;
    } else if (contains_ci(s, "potion") && (contains_ci(s, "hp") || (!contains_ci(s, "mp") && !contains_ci(s, "stamina") && !contains_ci(s, "sp")))) {
        score = 80;
    } else if (contains_ci(s, "_cure") || contains_ci(s, "cure_") || contains_ci(s, "curehp") || contains_ci(s, "firstaid") || contains_ci(s, "revive")) {
        score = 75;
    } else if (contains_ci(s, "recovery") && !contains_ci(s, "mp") && !contains_ci(s, "stamina") && !contains_ci(s, "sp")) {
        score = 70;
    }
    if (score > 0 && contains_ci(s, "groggy")) {
        score = (score > 35) ? (score - 35) : 1;
    }
    return score;
}

int score_witch_buff_skill(WitchSchool school, std::string_view skill_name) noexcept {
    if (school == WitchSchool::None || !is_safe_witch_combat_skill_name(skill_name)) {
        return 0;
    }
    const std::string s(skill_name);
    if (contains_ci(s, "debuff") || contains_ci(s, "heal") || contains_ci(s, "recovery") ||
        contains_ci(s, "throw") || contains_ci(s, "strike") || contains_ci(s, "slash") ||
        contains_ci(s, "bash") || contains_ci(s, "slam") || contains_ci(s, "hit") ||
        contains_ci(s, "shot") || contains_ci(s, "bolt") || contains_ci(s, "arrow") ||
        contains_ci(s, "spear") || contains_ci(s, "pierce") || contains_ci(s, "swing") ||
        contains_ci(s, "smash") || contains_ci(s, "damage") || contains_ci(s, "dash") ||
        contains_ci(s, "charge") || contains_ci(s, "leap") || contains_ci(s, "lunge") ||
        contains_ci(s, "wrestle") || contains_ci(s, "justguard") || contains_ci(s, "oongka") ||
        contains_ci(s, "damian") || contains_ci(s, "parry") || contains_ci(s, "block") ||
        contains_ci(s, "counter") || contains_ci(s, "grapple")) {
        return 0;
    }
    if (contains_ci(s, "guard") && !contains_ci(s, "guardbuff")) {
        return 0;
    }
    if (contains_ci(s, "attack") && !contains_ci(s, "attackbuff")) {
        return 0;
    }
    switch (school) {
        case WitchSchool::Power:
            if (contains_ci(s, "rushattackbuff")) return 130;
            if (contains_ci(s, "attackbuff") || contains_ci(s, "powerbuff")) return 115;
            if (contains_ci(s, "iceshield")) return 95;
            if (contains_ci(s, "shield")) return 65;
            return 0;
        case WitchSchool::Wisdom:
            if (contains_ci(s, "iceshield")) return 130;
            if (contains_ci(s, "defensebuff") || contains_ci(s, "guardbuff")) return 105;
            if (contains_ci(s, "rushattackbuff")) return 85;
            if (contains_ci(s, "shield")) return 75;
            return 0;
        case WitchSchool::Goodness:
            if (contains_ci(s, "defensebuff") || contains_ci(s, "guardbuff")) return 130;
            if (contains_ci(s, "iceshield")) return 120;
            if (contains_ci(s, "rushattackbuff") || contains_ci(s, "attackbuff")) return 95;
            if (contains_ci(s, "shield")) return 75;
            return 0;
        case WitchSchool::Modesty:
            if (contains_ci(s, "iceshield")) return 130;
            if (contains_ci(s, "defensebuff") || contains_ci(s, "guardbuff")) return 115;
            if (contains_ci(s, "rushattackbuff")) return 85;
            if (contains_ci(s, "shield")) return 75;
            return 0;
        case WitchSchool::None:
            break;
    }
    return 0;
}

int score_witch_blessing_skill(WitchSchool school, std::string_view skill_name) noexcept {
    if (school == WitchSchool::None || !is_safe_witch_combat_skill_name(skill_name)) {
        return 0;
    }
    const std::string s(skill_name);
    if (contains_ci(s, "throw") || contains_ci(s, "strike") || contains_ci(s, "slash") ||
        contains_ci(s, "bash") || contains_ci(s, "slam") || contains_ci(s, "shot") ||
        contains_ci(s, "damage") || contains_ci(s, "debuff") || contains_ci(s, "dash") ||
        contains_ci(s, "charge") || contains_ci(s, "leap") || contains_ci(s, "lunge") ||
        contains_ci(s, "wrestle") || contains_ci(s, "justguard") || contains_ci(s, "oongka") ||
        contains_ci(s, "damian") || contains_ci(s, "parry") || contains_ci(s, "block") ||
        contains_ci(s, "counter") || contains_ci(s, "grapple")) {
        return 0;
    }
    if (contains_ci(s, "guard") && !contains_ci(s, "guardbuff")) {
        return 0;
    }
    if (contains_ci(s, "attack") && !contains_ci(s, "attackbuff")) {
        return 0;
    }
    switch (school) {
        case WitchSchool::Power:
            if (contains_ci(s, "rushattackbuff")) return 130;
            if (contains_ci(s, "attackbuff") || contains_ci(s, "powerbuff")) return 115;
            return 0;
        case WitchSchool::Wisdom:
            if (contains_ci(s, "iceshield")) return 130;
            if (contains_ci(s, "defensebuff") || contains_ci(s, "guardbuff")) return 105;
            if (contains_ci(s, "rushattackbuff")) return 85;
            if (contains_ci(s, "shield")) return 75;
            return 0;
        case WitchSchool::Goodness:
            if (contains_ci(s, "hprecovery") || contains_ci(s, "heal")) return 130;
            if (contains_ci(s, "recovery")) return 105;
            if (contains_ci(s, "rushattackbuff")) return 85;
            return 0;
        case WitchSchool::Modesty:
            if (contains_ci(s, "iceshield")) return 130;
            if (contains_ci(s, "defensebuff") || contains_ci(s, "guardbuff")) return 115;
            if (contains_ci(s, "rushattackbuff")) return 85;
            if (contains_ci(s, "shield")) return 75;
            return 0;
        case WitchSchool::None:
            break;
    }
    return 0;
}

bool should_preserve_character_job(const CharacterJobRecord& rec, const SpouseJobsConfig& cfg) noexcept {
    if (!cfg.enabled || !rec.is_marriageable || rec.npc_idx == kInvalidIndex16) {
        return false;
    }
    const bool has_job = (rec.store_idx != kInvalidIndex16) || (rec.npc_func_mask != 0);
    if (!has_job) {
        return false;
    }
    if (rec.is_witch_store) {
        return cfg.preserve_witches || cfg.preserve_all_job_npcs;
    }
    return cfg.preserve_all_job_npcs;
}

uint16_t select_job_interaction_key(const CharacterJobRecord& rec, const ResolvedJobInteractions& keys) noexcept {
    if (rec.store_idx != kInvalidIndex16) {
        if (keys.shop_360_idx != kInvalidIndex16) return keys.shop_360_idx;
        if (keys.shop_120_idx != kInvalidIndex16) return keys.shop_120_idx;
        if (keys.func_talk_360_idx != kInvalidIndex16) return keys.func_talk_360_idx;
        return kInvalidIndex16;
    }
    if (rec.npc_func_mask != 0) {
        if (keys.func_talk_360_idx != kInvalidIndex16) return keys.func_talk_360_idx;
        if (keys.shop_360_idx != kInvalidIndex16) return keys.shop_360_idx;
        if (keys.shop_120_idx != kInvalidIndex16) return keys.shop_120_idx;
        return kInvalidIndex16;
    }
    return kInvalidIndex16;
}

bool is_job_interaction_key(uint16_t key, const ResolvedJobInteractions& keys) noexcept {
    if (key == kInvalidIndex16) {
        return false;
    }
    return (keys.shop_360_idx != kInvalidIndex16 && key == keys.shop_360_idx) ||
           (keys.shop_120_idx != kInvalidIndex16 && key == keys.shop_120_idx) ||
           (keys.func_talk_360_idx != kInvalidIndex16 && key == keys.func_talk_360_idx);
}

bool array_contains_job_interaction(
    const uint16_t* keys,
    uint32_t count,
    const ResolvedJobInteractions& job_keys) noexcept {
    if (!keys || count == 0 || count > kMaxSaneCharInteractions) {
        return false;
    }
    for (uint32_t i = 0; i < count; ++i) {
        if (is_job_interaction_key(keys[i], job_keys)) {
            return true;
        }
    }
    return false;
}

bool build_augmented_interaction_array(
    const uint16_t* orig_keys,
    uint32_t orig_count,
    uint16_t job_key,
    const ResolvedJobInteractions& job_keys,
    std::vector<uint16_t>& out_keys) {
    out_keys.clear();
    if (job_key == kInvalidIndex16 || !job_keys.has_any()) {
        return false;
    }
    if (orig_count >= kMaxSaneCharInteractions) {
        return false;
    }
    if (orig_count > 0 && !orig_keys) {
        return false;
    }
    if (array_contains_job_interaction(orig_keys, orig_count, job_keys)) {
        return false;
    }
    out_keys.reserve(static_cast<size_t>(orig_count) + 1u);
    for (uint32_t i = 0; i < orig_count; ++i) {
        out_keys.push_back(orig_keys[i]);
    }
    out_keys.push_back(job_key);
    return true;
}

bool is_marital_state_married(uint8_t state) noexcept {
    return state == kMaritalStateMarried;
}

namespace {

bool is_word_boundary_before(const std::string& s, size_t idx) noexcept {
    if (idx == 0) return true;
    const unsigned char prev = static_cast<unsigned char>(s[idx - 1]);
    const unsigned char cur = static_cast<unsigned char>(s[idx]);
    if (!std::isalnum(prev)) return true;
    // CamelCase boundary: lowercase/digit followed by uppercase.
    if ((std::islower(prev) || std::isdigit(prev)) && std::isupper(cur)) return true;
    return false;
}

bool is_word_boundary_after(const std::string& s, size_t end_idx) noexcept {
    if (end_idx >= s.size()) return true;
    const unsigned char prev = static_cast<unsigned char>(s[end_idx - 1]);
    const unsigned char next = static_cast<unsigned char>(s[end_idx]);
    if (!std::isalnum(next)) return true;
    // CamelCase boundary: lowercase followed by uppercase, or letter followed by digit.
    if (std::islower(prev) && std::isupper(next)) return true;
    if (std::isalpha(prev) && std::isdigit(next)) return true;
    return false;
}

bool contains_word_ci(const std::string& haystack, const char* needle) noexcept {
    if (!needle || *needle == '\0') {
        return false;
    }
    const size_t nlen = std::char_traits<char>::length(needle);
    if (haystack.size() < nlen) {
        return false;
    }
    for (size_t i = 0; i + nlen <= haystack.size(); ++i) {
        if (!is_word_boundary_before(haystack, i) || !is_word_boundary_after(haystack, i + nlen)) {
            continue;
        }
        bool match = true;
        for (size_t j = 0; j < nlen; ++j) {
            if (std::tolower(static_cast<unsigned char>(haystack[i + j])) !=
                std::tolower(static_cast<unsigned char>(needle[j]))) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

} // namespace

bool is_vanilla_romance_interaction_name(const std::string& name) noexcept {
    if (name.empty()) {
        return false;
    }

    // Strictly exclude quest, cutscene, failure, divorce, debug, shop, combat, and non-spouse world gimmicks.
    // Match on word boundaries so short tokens like "cat" or "dog" never exclude unrelated words like "location".
    static constexpr const char* kExcludes[] = {
        "quest", "fail", "cancel", "end", "stop", "decrease", "divorce", "breakup", "debug", "test",
        "cutscene", "sequencer", "shop", "store", "steal", "loot", "pickup", "kill", "attack", "battle",
        "combat", "monster", "boss", "wyvern", "horse", "mount", "vehicle", "dog", "cat", "animal",
        "child", "box", "barrel", "rock", "stone", "crate", "door", "chest", "gimmick", "propose",
        "wedding", "marry", "affinity_start",
    };
    for (const char* ex : kExcludes) {
        if (contains_word_ci(name, ex)) {
            return false;
        }
    }

    // Direct romance action keywords matched on word boundaries (so "hug" never matches "huge", "thug", "shrug").
    static constexpr const char* kDirectRomance[] = {
        "hug", "kiss", "embrace", "holdhand", "hold_hand", "cuddle", "caress",
    };
    for (const char* kw : kDirectRomance) {
        if (contains_word_ci(name, kw)) {
            return true;
        }
    }

    // Context-qualified spouse affection actions (require a concrete positive action alongside spouse context).
    const bool has_spouse_ctx =
        contains_word_ci(name, "livingtogether") ||
        contains_word_ci(name, "living_together") ||
        contains_word_ci(name, "spouse") ||
        contains_word_ci(name, "affection") ||
        contains_word_ci(name, "couple") ||
        contains_word_ci(name, "lover") ||
        contains_word_ci(name, "marital");
    if (!has_spouse_ctx) {
        return false;
    }

    static constexpr const char* kContextActions[] = {
        "pet", "pat", "lift", "scenery", "watchscenery", "watch_scenery",
        "sit", "sittogether", "sit_together", "lean", "greet", "stroke", "touch",
    };
    for (const char* kw : kContextActions) {
        if (contains_word_ci(name, kw)) {
            return true;
        }
    }
    return false;
}

std::vector<std::string> parse_extra_interactions_csv(const std::string& csv) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos <= csv.size()) {
        const size_t comma = csv.find(',', pos);
        const size_t end = (comma == std::string::npos) ? csv.size() : comma;
        size_t s = pos;
        size_t e = end;
        while (s < e && std::isspace(static_cast<unsigned char>(csv[s]))) ++s;
        while (e > s && std::isspace(static_cast<unsigned char>(csv[e - 1]))) --e;
        if (e > s) {
            out.emplace_back(csv.substr(s, e - s));
        }
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return out;
}

bool matches_extra_interaction_token(
    const std::string& token,
    uint32_t interaction_key,
    const std::string& interaction_name) noexcept {
    if (token.empty()) {
        return false;
    }
    bool all_digits = true;
    uint64_t num = 0;
    for (char c : token) {
        if (!std::isdigit(static_cast<unsigned char>(c))) {
            all_digits = false;
            break;
        }
        num = num * 10u + static_cast<uint64_t>(c - '0');
        if (num > 0xFFFFFFFFull) {
            all_digits = false;
            break;
        }
    }
    if (all_digits && static_cast<uint32_t>(num) == interaction_key) {
        return true;
    }
    if (token.size() != interaction_name.size()) {
        return false;
    }
    for (size_t i = 0; i < token.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(token[i])) !=
            std::tolower(static_cast<unsigned char>(interaction_name[i]))) {
            return false;
        }
    }
    return true;
}

bool merge_interaction_keys(
    const uint16_t* existing,
    uint32_t existing_count,
    const uint16_t* desired,
    size_t desired_count,
    std::vector<uint16_t>& out_merged) {
    out_merged.clear();
    if (existing_count > kMaxSaneCharInteractions) {
        return false;
    }
    if (existing_count > 0 && !existing) {
        return false;
    }
    out_merged.reserve(std::min<size_t>(kMaxSaneCharInteractions, static_cast<size_t>(existing_count) + desired_count));
    for (uint32_t i = 0; i < existing_count; ++i) {
        out_merged.push_back(existing[i]);
    }
    bool added = false;
    if (desired && desired_count > 0) {
        for (size_t i = 0; i < desired_count; ++i) {
            const uint16_t k = desired[i];
            if (k == kInvalidIndex16) continue;
            bool dup = false;
            for (uint16_t ex : out_merged) {
                if (ex == k) {
                    dup = true;
                    break;
                }
            }
            if (dup) continue;
            if (out_merged.size() >= kMaxSaneCharInteractions) {
                break;
            }
            out_merged.push_back(k);
            added = true;
        }
    }
    return added;
}

bool try_build_gendered_prompt_variants(
    std::string_view orig,
    std::string& out_male,
    std::string& out_female) {
    out_male.clear();
    out_female.clear();
    // UI interaction button labels are short and never carry dialogue punctuation (! ? . , ; : ").
    if (orig.size() < 6u || orig.size() > 40u) {
        return false;
    }
    for (char c : orig) {
        if (c == '\r' || c == '\n' || c == '\0' ||
            c == '!' || c == '?' || c == '.' || c == ',' || c == ';' || c == ':' || c == '"') {
            return false;
        }
    }

    std::string lower;
    lower.reserve(orig.size());
    for (char c : orig) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }

    static constexpr std::string_view kSingularSocialPhrases[] = {
        "get to know them",
        "get closer to them",
        "bond with them",
        "ask them",
        "tell them",
        "compliment them",
        "compliment their",
        "flirt with them",
        "give them",
        "gift them",
        "chat with them",
        "talk to them",
        "talk with them",
        "speak to them",
        "speak with them",
        "greet them",
        "hug them",
        "kiss them",
        "pet them",
        "lift them",
        "hold them",
        "sit with them",
        "propose to them",
        "marry them",
        "divorce them",
        "call them",
        "invite them",
        "spend time with them",
        "confess to them",
        "apologize to them",
        "thank them",
        "praise them",
        "praise their",
        "comfort them",
        "tease them",
        "dance with them",
        "walk with them",
        "watch the scenery with them",
        "learn about them",
        "learn about their",
        "ask about their",
        "hear them out",
        "woo them",
        "court them",
    };

    // Match only when the UI button label starts with one of the curated singular-NPC action phrases
    // so mid-sentence story dialogue or combat lines are never altered.
    bool matched_phrase = false;
    for (const auto phrase : kSingularSocialPhrases) {
        if (lower.size() >= phrase.size() &&
            std::string_view(lower).substr(0, phrase.size()) == phrase) {
            const size_t end = phrase.size();
            const bool right_ok = (end == lower.size()) || !std::isalpha(static_cast<unsigned char>(lower[end]));
            if (right_ok) {
                matched_phrase = true;
                break;
            }
        }
    }
    if (!matched_phrase) {
        return false;
    }

    auto is_word_char = [](char c) noexcept {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '\'';
    };

    auto apply_case = [](std::string_view src, std::string_view repl) {
        std::string res(repl);
        if (!src.empty() && std::isupper(static_cast<unsigned char>(src[0]))) {
            bool all_upper = true;
            for (char c : src) {
                if (std::isalpha(static_cast<unsigned char>(c)) && !std::isupper(static_cast<unsigned char>(c))) {
                    all_upper = false;
                    break;
                }
            }
            if (all_upper && src.size() > 1) {
                for (char& c : res) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            } else if (!res.empty()) {
                res[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(res[0])));
            }
        }
        return res;
    };

    auto rewrite = [&](bool female) {
        std::string out;
        out.reserve(orig.size());
        size_t i = 0;
        while (i < orig.size()) {
            if (!is_word_char(orig[i])) {
                out.push_back(orig[i++]);
                continue;
            }
            size_t j = i;
            while (j < orig.size() && is_word_char(orig[j])) ++j;
            const std::string_view tok_orig = orig.substr(i, j - i);
            const std::string_view tok_low = std::string_view(lower).substr(i, j - i);
            std::string_view repl;
            if (tok_low == "them") repl = female ? "her" : "him";
            else if (tok_low == "their") repl = female ? "her" : "his";
            else if (tok_low == "themselves") repl = female ? "herself" : "himself";
            else if (tok_low == "they're") repl = female ? "she's" : "he's";
            else if (tok_low == "they") repl = female ? "she" : "he";

            if (!repl.empty()) {
                out += apply_case(tok_orig, repl);
            } else {
                out.append(tok_orig.data(), tok_orig.size());
            }
            i = j;
        }
        return out;
    };

    out_male = rewrite(false);
    out_female = rewrite(true);
    if (out_male.size() > orig.size() || out_female.size() > orig.size() ||
        (out_male == orig && out_female == orig)) {
        out_male.clear();
        out_female.clear();
        return false;
    }
    return true;
}

uint32_t build_custom_equip_item_list(
    const uint16_t item_indices[kMaxCustomEquipItems],
    CharacterEquipmentData out_entries[kMaxCustomEquipItems]) noexcept {
    if (!item_indices || !out_entries) {
        return 0u;
    }
    uint32_t count = 0u;
    for (size_t i = 0; i < kMaxCustomEquipItems; ++i) {
        const uint16_t idx = item_indices[i];
        if (idx == kInvalidIndex16) {
            continue;
        }
        bool dup = false;
        for (uint32_t j = 0; j < count; ++j) {
            if (out_entries[j].equip_item_idx == idx) {
                dup = true;
                break;
            }
        }
        if (dup) {
            continue;
        }
        CharacterEquipmentData entry{};
        entry.equip_item_idx = idx;
        entry.equip_drop_set_idx = kInvalidIndex16;
        out_entries[count++] = entry;
    }
    for (uint32_t i = count; i < kMaxCustomEquipItems; ++i) {
        out_entries[i] = CharacterEquipmentData{};
    }
    return count;
}

uint32_t merge_witch_native_and_custom_equip_items(
    const CharacterEquipmentData* native_items,
    uint32_t native_count,
    const CharacterEquipmentData* custom_items,
    uint32_t custom_count,
    CharacterEquipmentData out_entries[kMaxCustomEquipItems]) noexcept {
    if (!out_entries) return 0u;
    uint32_t count = 0u;
    auto try_append = [&](const CharacterEquipmentData& item) noexcept {
        if (count >= kMaxCustomEquipItems) return;
        if (item.equip_item_idx == kInvalidIndex16) return;
        for (uint32_t j = 0; j < count; ++j) {
            if (out_entries[j].equip_item_idx == item.equip_item_idx) return;
        }
        out_entries[count++] = item;
    };
    if (native_items) {
        for (uint32_t i = 0; i < native_count && count < kMaxCustomEquipItems; ++i) {
            try_append(native_items[i]);
        }
    }
    if (custom_items) {
        for (uint32_t i = 0; i < custom_count && count < kMaxCustomEquipItems; ++i) {
            try_append(custom_items[i]);
        }
    }
    for (uint32_t i = count; i < kMaxCustomEquipItems; ++i) {
        out_entries[i] = CharacterEquipmentData{};
    }
    return count;
}

WitchCombatEquipFields select_witch_combat_equip_fields(
    bool combat_enabled,
    const WitchCombatEquipFields& orig_backup,
    const WitchCombatEquipFields& ref_witch_defaults,
    bool has_custom_gear,
    uint64_t custom_gear_ptr,
    uint64_t custom_gear_cnt_cap) noexcept {
    if (!combat_enabled) {
        return orig_backup;
    }

    auto pick_u16 = [](uint16_t primary, uint16_t orig) noexcept -> uint16_t {
        return (primary != kInvalidIndex16) ? primary : orig;
    };

    WitchCombatEquipFields out{};
    // Always preserve Witch idx=9's +0x84 (TwoHandScythe), +0x9E (Equip_Witch), and +0x260 (16) in Fight mode.
    out.socket_84 = pick_u16(ref_witch_defaults.socket_84, orig_backup.socket_84);
    out.equip_info_9e = pick_u16(ref_witch_defaults.equip_info_9e, orig_backup.equip_info_9e);
    out.weapon_type_260 = pick_u16(ref_witch_defaults.weapon_type_260, orig_backup.weapon_type_260);

    if (has_custom_gear && custom_gear_ptr != 0ull && (custom_gear_cnt_cap & 0xFFFFFFFFull) > 0ull) {
        out.equip_list_298_ptr = custom_gear_ptr;
        out.equip_list_2a0_cnt = custom_gear_cnt_cap;
        return out;
    }

    // Unarmed Witch fallback: clone Witch idx=9's native +0x298 items.
    const bool has_ref_list =
        (ref_witch_defaults.equip_list_298_ptr != 0ull) &&
        ((ref_witch_defaults.equip_list_2a0_cnt & 0xFFFFFFFFull) > 0ull);
    out.equip_list_298_ptr = has_ref_list ? ref_witch_defaults.equip_list_298_ptr : orig_backup.equip_list_298_ptr;
    out.equip_list_2a0_cnt = has_ref_list ? ref_witch_defaults.equip_list_2a0_cnt : orig_backup.equip_list_2a0_cnt;
    return out;
}

bool should_override_zero_weapon_index_sv(
    bool ai_reinit_done,
    bool weapon_index_found,
    int32_t weapon_index_val) noexcept {
    return ai_reinit_done && weapon_index_found && weapon_index_val == 0;
}

bool is_witch_offense_spell_usable(
    uint16_t skill_idx,
    int64_t skill_dmg,
    bool is_override) noexcept {
    return (skill_idx != kInvalidIndex16) && (skill_dmg > 0 || is_override);
}

BuffLevelDesc make_empty_buff_level_desc() noexcept {
    BuffLevelDesc desc{};
    desc.start_tick = 0ull;
    desc.end_tick = 0ull;
    desc.level = 0u;
    desc.unique_id = 0xFFFFFFFFu;
    desc.reserved_18 = 0u;
    desc.skill_id = 0u;
    desc.flags = 2u;
    return desc;
}

BuffLevelDesc make_active_buff_level_desc(uint64_t tick, uint32_t level, uint32_t unique_id) noexcept {
    BuffLevelDesc desc{};
    desc.start_tick = (tick >= 1ull) ? tick : 1ull;
    desc.end_tick = 0ull;
    desc.level = level;
    desc.unique_id = unique_id;
    desc.reserved_18 = 0u;
    desc.skill_id = 0u;
    desc.flags = 0u;
    return desc;
}

WitchSpellVfxSet select_witch_vfx_keys_for_school(
    WitchSchool school,
    WitchSpellKind kind,
    uint32_t variant_index) noexcept {
    WitchSpellVfxSet out{};
    if (kind == WitchSpellKind::Heal || kind == WitchSpellKind::Buff) {
        // Golden restorative / protective burst in hands -> traveling mote -> radiant heal/shield burst.
        // Avoid infinite looping aura keys (1000097, 1000578) in free world space so no spell aura lingers after combat.
        out.conjure_key = 1000523u;           // fx_cc_heal_b_gpu3 (finite radiant burst)
        out.conjure_secondary_key = 1000523u; // fx_cc_heal_b_gpu3
        out.projectile_key = 1000523u;        // fx_cc_heal_b_gpu3
        out.impact_key = 1000523u;            // fx_cc_heal_b_gpu3
        out.impact_secondary_key = 1000523u;  // fx_cc_heal_b_gpu3
        out.conjure_scale = 0.85f;
        out.projectile_scale = 0.68f;
        out.impact_scale = 1.05f;
        out.arc_height_m = 0.55f;
        return out;
    }

    const bool alt = ((variant_index & 1u) != 0u);
    const bool is_aoe = (kind == WitchSpellKind::AoE);
    switch (school) {
        case WitchSchool::Power: // Areciel: Fire / Flame / Meteor
            out.conjure_key = 1000343u;           // fx_fire_cast_a_cast2
            out.conjure_secondary_key = 1000343u; // fx_fire_cast_a_cast2 (avoid looping _casting_charge keys)
            out.projectile_key = alt ? 1001361u : 1000343u; // fx_gimmick_lava_bomb_01 / fx_fire_cast_a_cast2 (avoid looping _projectile_ keys)
            out.impact_key = 1000513u;            // fx_flamemyurdin_exp_a_exp2
            out.impact_secondary_key = 1001947u;  // fx_mechanic_exp_a_fire2
            out.conjure_scale = 1.38f;
            out.projectile_scale = is_aoe ? 1.55f : 1.38f;
            out.impact_scale = is_aoe ? 1.72f : 1.48f;
            out.arc_height_m = is_aoe ? 0.65f : 0.30f;
            break;

        case WitchSchool::Wisdom: // Elowen: Frost & Lightning
            if (is_aoe || alt) {
                // Frost conjure -> crystalline ice surge -> shatter + frost ring explosion (zero looping charge/orb keys).
                out.conjure_key = 1000379u;           // fx_gimmick_troll_ring_a_ice1 (finite frost ring)
                out.conjure_secondary_key = 1000523u; // fx_cc_heal_b_gpu3 (frost mist wisps)
                out.projectile_key = 1001616u;        // fx_gimmick_break_c_ice_break2 (finite ice shard burst)
                out.impact_key = 1001616u;            // fx_gimmick_break_c_ice_break2
                out.impact_secondary_key = 1000379u;  // fx_gimmick_troll_ring_a_ice1
                out.conjure_scale = 1.25f;
                out.projectile_scale = is_aoe ? 1.45f : 1.30f;
                out.impact_scale = is_aoe ? 1.65f : 1.45f;
                out.arc_height_m = is_aoe ? 0.55f : 0.28f;
            } else {
                // Electric violet/cyan conjure -> lightning arc -> detonation + shock burst (zero looping _switch keys).
                out.conjure_key = 1001676u;           // fx_lightning_cast_b_cast2
                out.conjure_secondary_key = 1000052u; // CC_Shock_Hit2
                out.projectile_key = 1001676u;        // fx_lightning_cast_b_cast2
                out.impact_key = 1000681u;            // fx_lightning_exp_d_exp5
                out.impact_secondary_key = 1000052u;  // CC_Shock_Hit2
                out.conjure_scale = 1.25f;
                out.projectile_scale = 1.35f;
                out.impact_scale = 1.52f;
                out.arc_height_m = 0.24f;
            }
            break;

        case WitchSchool::Goodness: // Bari: Storm / Restoration
            // Avoid all tornado keys (1002057, 1001080, 1001294) and looping charge keys (1001990) which can linger in world space.
            out.conjure_key = 1001676u;           // fx_lightning_cast_b_cast2 (finite storm cast)
            out.conjure_secondary_key = 1000523u; // fx_cc_heal_b_gpu3 (finite radiant mist)
            out.projectile_key = 1001676u;        // fx_lightning_cast_b_cast2 (finite storm bolt)
            out.impact_key = 1000681u;            // fx_lightning_exp_d_exp5 (finite storm burst)
            out.impact_secondary_key = 1000052u;  // CC_Shock_Hit2 (finite shock flash)
            out.conjure_scale = 1.35f;
            out.projectile_scale = is_aoe ? 1.50f : 1.35f;
            out.impact_scale = is_aoe ? 1.68f : 1.45f;
            out.arc_height_m = 0.35f;
            break;

        case WitchSchool::Modesty: // Lyseleah: Abyss / Witch (Hexe)
        default:
            // Avoid infinite looping _wait1 (1001353), cube-cloud _casting (1001054), looping Hexe black-smoke/rock _projectile_ (1001421), and boss _exp5_big (1000135).
            out.conjure_key = 1001676u;           // fx_lightning_cast_b_cast2 (finite violet/abyssal cast)
            out.conjure_secondary_key = 1000052u; // CC_Shock_Hit2 (finite abyssal spark)
            out.projectile_key = 1001676u;        // fx_lightning_cast_b_cast2 (finite bolt)
            out.impact_key = 1001339u;            // fx_blackhole_exp_a_exp1 (finite abyss detonation)
            out.impact_secondary_key = 1001339u;  // fx_blackhole_exp_a_exp1
            out.conjure_scale = 0.95f;
            out.projectile_scale = is_aoe ? 1.05f : 0.95f;
            out.impact_scale = is_aoe ? 1.18f : 1.05f;
            out.arc_height_m = 0.35f;
            break;
    }
    return out;
}

uint32_t compute_witch_spell_travel_ms(float distance_m) noexcept {
    if (!std::isfinite(distance_m) || distance_m <= 0.0f) {
        return 320u;
    }
    const float clamped_dist = (distance_m < 2.0f) ? 2.0f : ((distance_m > 35.0f) ? 35.0f : distance_m);
    // ~15.5 m/s spell bolt speed, clamped to [280ms, 950ms] so both close-range and long-range bolts read clearly.
    const uint32_t ms = static_cast<uint32_t>((clamped_dist / 15.5f) * 1000.0f);
    if (ms < 280u) return 280u;
    if (ms > 950u) return 950u;
    return ms;
}

WitchSpellTimingEval evaluate_witch_spell_timing(
    uint64_t start_ms,
    uint32_t prepare_ms,
    uint32_t travel_ms,
    uint64_t now_ms,
    float arc_height_m) noexcept {
    WitchSpellTimingEval ev{};
    const uint32_t prep = (prepare_ms < 250u) ? 250u : ((prepare_ms > 1500u) ? 1500u : prepare_ms);
    const uint32_t trav = (travel_ms < 200u) ? 200u : ((travel_ms > 1200u) ? 1200u : travel_ms);
    ev.prepare_ms = prep;
    ev.travel_ms = trav;
    // Total pose duration covers prepare + travel + crisp follow-through hold (~550ms).
    ev.total_anim_ms = std::max<uint32_t>(1850u, prep + trav + 550u);

    if (start_ms == 0ull || now_ms < start_ms) {
        ev.stage = WitchSpellStage::Idle;
        return ev;
    }
    const uint64_t elapsed = now_ms - start_ms;
    if (elapsed < static_cast<uint64_t>(prep)) {
        ev.stage = WitchSpellStage::Prepare;
        ev.should_conjure = (elapsed >= 90ull);
        return ev;
    }
    const uint64_t flight_elapsed = elapsed - static_cast<uint64_t>(prep);
    if (flight_elapsed < static_cast<uint64_t>(trav)) {
        ev.stage = (flight_elapsed < 60ull) ? WitchSpellStage::Release : WitchSpellStage::Travel;
        ev.should_launch = true;
        const float u = static_cast<float>(flight_elapsed) / static_cast<float>(trav);
        ev.travel_u = (u < 0.0f) ? 0.0f : ((u > 1.0f) ? 1.0f : u);
        // Smooth parabolic arc peaking at u=0.5 (4*u*(1-u)).
        const float clamped_arc = std::isfinite(arc_height_m)
            ? std::max(0.0f, std::min(1.5f, arc_height_m))
            : 0.35f;
        ev.arc_offset_y_m = 4.0f * ev.travel_u * (1.0f - ev.travel_u) * clamped_arc;
        return ev;
    }
    if (elapsed < static_cast<uint64_t>(prep) + static_cast<uint64_t>(trav) + 650ull) {
        ev.stage = WitchSpellStage::Impact;
        ev.travel_u = 1.0f;
        ev.should_launch = true;
        ev.should_impact = true;
        return ev;
    }
    ev.stage = WitchSpellStage::Done;
    ev.travel_u = 1.0f;
    ev.should_launch = true;
    ev.should_impact = true;
    return ev;
}

void normalize_sector_world_offset(
    float x,
    float y,
    float z,
    int16_t sector_x,
    int16_t sector_z,
    float dx,
    float dy,
    float dz,
    float& out_x,
    float& out_y,
    float& out_z,
    int16_t& out_sector_x,
    int16_t& out_sector_z) noexcept {
    // Matches CrimsonDesert.exe 0x019AF3E5..0x019AF44A right before ServerMovementActorComponent::vt[+0x198].
    const float abs_x = static_cast<float>(sector_x) * 1000.0f + x + dx;
    const float abs_z = static_cast<float>(sector_z) * 1000.0f + z + dz;
    const int32_t sx_i = static_cast<int32_t>(abs_x / 1000.0f);
    const int32_t sz_i = static_cast<int32_t>(abs_z / 1000.0f);
    out_sector_x = static_cast<int16_t>(std::clamp<int32_t>(sx_i, -32767, 32767));
    out_sector_z = static_cast<int16_t>(std::clamp<int32_t>(sz_i, -32767, 32767));
    out_x = abs_x - static_cast<float>(out_sector_x) * 1000.0f;
    out_y = y + dy;
    out_z = abs_z - static_cast<float>(out_sector_z) * 1000.0f;
}

bool should_accept_live_spell_target_update(
    float prev_x,
    float prev_y,
    float prev_z,
    float new_x,
    float new_y,
    float new_z) noexcept {
    if (!std::isfinite(new_x) || !std::isfinite(new_y) || !std::isfinite(new_z)) {
        return false;
    }
    // Reject dead-actor origin resets (0, 0..2, 0) or sudden >45m teleports mid-flight.
    if (std::fabs(new_x) < 0.05f && std::fabs(new_z) < 0.05f &&
        (std::fabs(prev_x) > 5.0f || std::fabs(prev_z) > 5.0f)) {
        return false;
    }
    const float dx = new_x - prev_x;
    const float dy = new_y - prev_y;
    const float dz = new_z - prev_z;
    const float d2 = dx * dx + dy * dy + dz * dz;
    return std::isfinite(d2) && d2 <= (45.0f * 45.0f);
}

WitchCombatAnimWeights evaluate_witch_combat_anim(
    bool stance_active,
    uint64_t stance_enter_ms,
    uint64_t stance_exit_ms,
    bool cast_active,
    uint64_t cast_start_ms,
    uint32_t cast_duration_ms,
    uint64_t now_ms,
    WitchCastStyle style,
    uint32_t release_ms) noexcept {
    WitchCombatAnimWeights out{};
    auto smooth01 = [](float x) noexcept -> float {
        const float c = (x < 0.0f) ? 0.0f : ((x > 1.0f) ? 1.0f : x);
        return c * c * (3.0f - 2.0f * c);
    };
    auto ramp_pulse = [&](float t, float a, float b, float c, float d) noexcept -> float {
        if (t <= a || t >= d) return 0.0f;
        if (t < b) return smooth01((t - a) / (b - a));
        if (t <= c) return 1.0f;
        return 1.0f - smooth01((t - c) / (d - c));
    };
    auto lerp_f = [](float a, float b, float w) noexcept -> float {
        return a + (b - a) * w;
    };

    float stance_sec = 0.0f;
    if (stance_active && stance_enter_ms != 0ull && now_ms >= stance_enter_ms) {
        stance_sec = static_cast<float>(now_ms - stance_enter_ms) * 0.001f;
        out.stance_env = smooth01(stance_sec / 0.45f);
        out.hover_phase = std::sin(stance_sec * 1.8f);
    } else if (!stance_active && stance_exit_ms != 0ull && now_ms >= stance_exit_ms) {
        const float sec = static_cast<float>(now_ms - stance_exit_ms) * 0.001f;
        if (sec < 0.55f) {
            out.stance_env = 1.0f - smooth01(sec / 0.55f);
            out.hover_phase = std::sin(sec * 1.8f) * out.stance_env;
            stance_sec = sec;
        }
    }

    // Calm, grounded battle-mage ready guard strictly in front of chest (entry/exit anchor for casts).
    const float breath = std::sin(stance_sec * 1.6f);
    const float st_l_fwd = 0.24f;
    const float st_l_lat = 0.18f;
    const float st_l_up  = 0.02f + 0.008f * breath;
    const float st_r_fwd = 0.24f;
    const float st_r_lat = -0.18f;
    const float st_r_up  = 0.02f + 0.008f * breath;
    const float st_root_up = -0.020f + 0.006f * breath;
    const float st_root_lat = 0.0f;
    const float st_torso_yaw = -0.12f;
    const float st_torso_pitch = 0.04f;
    const float st_finger = -0.22f;

    if (out.stance_env > 1e-4f) {
        out.root_up_m = st_root_up * out.stance_env;
        out.root_lat_m = st_root_lat * out.stance_env;
        out.torso_yaw_rad = st_torso_yaw * out.stance_env;
        out.torso_pitch_rad = st_torso_pitch * out.stance_env;
        out.l_hand_fwd = st_l_fwd;
        out.l_hand_lat = st_l_lat;
        out.l_hand_up = st_l_up;
        out.r_hand_fwd = st_r_fwd;
        out.r_hand_lat = st_r_lat;
        out.r_hand_up = st_r_up;
        out.l_arm_w = out.stance_env * 0.55f;
        out.r_arm_w = out.stance_env * 0.55f;
        out.l_finger_angle = st_finger * out.stance_env;
        out.r_finger_angle = st_finger * out.stance_env;
        out.finger_angle = out.r_finger_angle;
    }

    if (cast_active && cast_duration_ms >= 400u && now_ms >= cast_start_ms &&
        (now_ms - cast_start_ms) < static_cast<uint64_t>(cast_duration_ms)) {
        const float t = static_cast<float>(now_ms - cast_start_ms) / static_cast<float>(cast_duration_ms);
        // Smooth ease-in (0..14%) and soft natural release back to idle (80..100%) so her upper body never snaps robotically.
        out.cast_env = (t < 0.14f)
            ? smooth01(t / 0.14f)
            : ((t < 0.80f) ? 1.0f : smooth01((1.0f - t) / 0.20f));

        // Align gather-to-release crossover with caller's Stage 2 launch time (release_ms) when provided,
        // so her palms finish sweeping forward right at elapsed == prepare_ms!
        float t_rel_end = 0.46f;
        float t_rel_start = 0.36f;
        if (release_ms >= 200u && release_ms < cast_duration_ms) {
            t_rel_end = static_cast<float>(release_ms) / static_cast<float>(cast_duration_ms);
            t_rel_end = (t_rel_end < 0.22f) ? 0.22f : ((t_rel_end > 0.68f) ? 0.68f : t_rel_end);
            t_rel_start = std::max(0.14f, t_rel_end - 0.09f);
        }
        const float t_gather_in = std::min(0.16f, t_rel_start * 0.55f);

        // Base gather/release curves aligned to Prepare (0..t_rel_end) -> Release/Follow-through (t_rel_start..0.96).
        out.gather = ramp_pulse(t, 0.00f, t_gather_in, t_rel_start, t_rel_end);
        out.release = ramp_pulse(t, t_rel_start, t_rel_end, 0.78f, 0.96f);

        float c_root_fwd = 0.0f;
        float c_root_up = 0.0f;
        float c_root_lat = 0.0f;
        float c_torso_yaw = 0.0f;
        float c_torso_pitch = 0.0f;
        float c_head_pitch = 0.0f;
        float c_clav_l = 0.0f;
        float c_clav_r = 0.0f;
        float c_lf = st_l_fwd, c_ll = st_l_lat, c_lu = st_l_up;
        float c_rf = st_r_fwd, c_rl = st_r_lat, c_ru = st_r_up;
        float c_lw = 0.96f, c_rw = 0.96f;
        float c_l_wrist = 0.0f, c_r_wrist = 0.0f;
        float c_l_fing = -0.25f, c_r_fing = -0.25f;

        if (style == WitchCastStyle::ArcaneLance) {
            // Martial sniper-mage coil & explosive twin-palm whip-thrust:
            // Deep athletic crouch (-0.12m) + heavy right coil (-0.70 rad) -> explosive forward surge (+0.36m) & thrust!
            const float g = out.gather;
            const float r = out.release;
            const float charge_breath = std::sin(t * 24.0f) * 0.015f * g;
            const float follow_ease = smooth01(std::max(0.0f, t - t_rel_end) / 0.28f) * r;

            c_root_fwd = -0.14f * g + 0.36f * r;
            c_root_up = -0.12f * g + 0.14f * r;
            c_root_lat = -0.10f * g + 0.06f * r;
            c_torso_yaw = -0.70f * g + 0.42f * r;
            c_torso_pitch = -0.16f * g + 0.36f * r;
            c_head_pitch = -0.06f * g + 0.14f * r;
            c_clav_r = 0.22f * g + 0.34f * r;
            c_clav_l = 0.20f * g + 0.32f * r;

            // Left hand aims forward while right hand chambers low-right -> explosive twin-palm spear thrust.
            const float r_prep_f = 0.25f + charge_breath;
            const float r_prep_l = -0.28f;
            const float r_prep_u = -0.14f;
            const float l_prep_f = 0.46f - charge_breath;
            const float l_prep_l = 0.08f;
            const float l_prep_u = 0.16f;

            const float r_rel_f = 0.555f - 0.03f * follow_ease;
            const float r_rel_l = -0.05f - 0.04f * follow_ease;
            const float r_rel_u = 0.24f + 0.04f * follow_ease;
            const float l_rel_f = 0.545f - 0.04f * follow_ease;
            const float l_rel_l = 0.16f + 0.06f * follow_ease;
            const float l_rel_u = 0.20f + 0.04f * follow_ease;

            const float active_w = std::min(1.0f, g + r);
            const float blend_r = (g + r > 1e-4f) ? (r / (g + r)) : 0.0f;
            c_rf = lerp_f(st_r_fwd, lerp_f(r_prep_f, r_rel_f, blend_r), active_w);
            c_rl = lerp_f(st_r_lat, lerp_f(r_prep_l, r_rel_l, blend_r), active_w);
            c_ru = lerp_f(st_r_up,  lerp_f(r_prep_u, r_rel_u, blend_r), active_w);
            c_lf = lerp_f(st_l_fwd, lerp_f(l_prep_f, l_rel_f, blend_r), active_w);
            c_ll = lerp_f(st_l_lat, lerp_f(l_prep_l, l_rel_l, blend_r), active_w);
            c_lu = lerp_f(st_l_up,  lerp_f(l_prep_u, l_rel_u, blend_r), active_w);

            c_r_wrist = 0.65f * r;
            c_l_wrist = 0.65f * r;
            c_r_fing = -0.62f * g + 0.34f * r;
            c_l_fing = -0.62f * g + 0.34f * r;
        } else if (style == WitchCastStyle::TempestNova) {
            // Boss-tier Levitating Radial Shockwave: crouch (-0.14m) & pull arms tight -> explode +0.88m into the air with wide wingspan!
            const float g = out.gather;
            const float r = out.release;
            const float flare_arc = smooth01((t - t_rel_start) / 0.30f) * r;
            const float hum = std::sin(t * 22.0f) * 0.014f * g;

            c_root_fwd = -0.10f * g + 0.16f * r;
            c_root_up = -0.14f * g + 0.88f * r;
            c_torso_pitch = 0.26f * g - 0.38f * r;
            c_head_pitch = -0.14f * g + 0.38f * r;
            c_clav_l = -0.10f * g + 0.40f * r;
            c_clav_r = -0.10f * g + 0.40f * r;

            const float base_fwd = lerp_f(0.25f, 0.54f - 0.04f * flare_arc, r);
            const float base_lat = lerp_f(0.04f, 0.24f + 0.34f * flare_arc, r);
            const float base_up  = lerp_f(-0.02f, 0.32f + 0.12f * flare_arc, r);

            c_lf = base_fwd + hum;
            c_ll = base_lat;
            c_lu = base_up + 0.03f * g;
            c_rf = base_fwd - hum;
            c_rl = -base_lat;
            c_ru = base_up - 0.03f * g;

            c_l_wrist = 0.62f * r;
            c_r_wrist = 0.62f * r;
            c_l_fing = -0.62f * g + 0.34f * r;
            c_r_fing = -0.62f * g + 0.34f * r;
        } else if (style == WitchCastStyle::SkyCall) {
            // Boss-tier Levitating Sky Invocation & Meteor Slam:
            // Levitate +1.10m high with arms flung overhead (+0.68m) & back arched -> violent slam down to -0.14m crouch!
            const float g = out.gather;
            const float r = out.release;
            const float slash = smooth01((t - t_rel_start) / std::max(0.07f, t_rel_end - t_rel_start));

            c_root_fwd = -0.08f * g + 0.26f * r;
            c_root_up = 1.10f * g - 0.14f * r;
            c_torso_yaw = -0.22f * g + 0.22f * r;
            c_torso_pitch = -0.40f * g + 0.44f * r;
            c_head_pitch = 0.44f * g - 0.18f * r;
            c_clav_r = 0.42f * g + 0.28f * r;
            c_clav_l = 0.42f * g + 0.28f * r;

            const float active_w = std::min(1.0f, std::max(g, r));
            const float sky_fwd = lerp_f(0.24f, 0.555f, slash);
            const float sky_lat = lerp_f(0.28f, 0.14f, slash);
            const float sky_up  = lerp_f(0.68f, -0.16f, slash);

            c_rf = lerp_f(st_r_fwd, sky_fwd, active_w);
            c_rl = lerp_f(st_r_lat, -sky_lat, active_w);
            c_ru = lerp_f(st_r_up,  sky_up, active_w);

            c_lf = lerp_f(st_l_fwd, sky_fwd, active_w);
            c_ll = lerp_f(st_l_lat, sky_lat, active_w);
            c_lu = lerp_f(st_l_up,  sky_up, active_w);

            c_r_wrist = 0.34f * g + 0.64f * r;
            c_l_wrist = 0.34f * g + 0.64f * r;
            c_r_fing = -0.60f * g + 0.34f * r;
            c_l_fing = -0.60f * g + 0.34f * r;
        } else if (style == WitchCastStyle::DualBarrage) {
            // Snappy 3-beat alternating sorcerer bolt volley (Left -> Right -> Twin-Surge) with big torso whip & surge.
            const float b1 = ramp_pulse(t, 0.06f, 0.18f, 0.34f, 0.46f);
            const float b2 = ramp_pulse(t, 0.40f, 0.52f, 0.72f, 0.84f);
            const float b3 = ramp_pulse(t, 0.76f, 0.84f, 0.90f, 0.98f);
            const float g = ramp_pulse(t, 0.00f, 0.10f, 0.16f, 0.26f);
            const float r = std::max(b1, std::max(b2, b3));

            c_root_fwd = 0.18f * b1 + 0.20f * b2 + 0.28f * b3 - 0.08f * g;
            c_root_up = -0.10f * g + 0.22f * b3;
            c_root_lat = 0.14f * b1 - 0.14f * b2;
            c_torso_yaw = -0.52f * b1 + 0.52f * b2;
            c_torso_pitch = 0.24f * b1 + 0.24f * b2 + 0.32f * b3;
            c_clav_l = 0.28f * std::max(b1, b3);
            c_clav_r = 0.28f * std::max(b2, b3);

            c_lf = lerp_f(0.22f, 0.555f, std::max(b1, b3));
            c_ll = lerp_f(0.32f, 0.06f, b1) + 0.14f * b3;
            c_lu = lerp_f(-0.02f, 0.26f, std::max(b1, b3));

            c_rf = lerp_f(0.22f, 0.555f, std::max(b2, b3));
            c_rl = lerp_f(-0.32f, -0.06f, b2) - 0.14f * b3;
            c_ru = lerp_f(-0.02f, 0.26f, std::max(b2, b3));

            c_l_wrist = 0.60f * std::max(b1, b3);
            c_r_wrist = 0.60f * std::max(b2, b3);
            c_l_fing = 0.32f * std::max(b1, b3) - 0.54f * b2;
            c_r_fing = -0.54f * b1 + 0.32f * std::max(b2, b3);
            out.gather = g;
            out.release = r;
        } else if (style == WitchCastStyle::VoidVortex) {
            // Boss-tier Levitating Arcane Spiral (+0.72m hover) -> dramatic wide twin-arm cross-sweep release!
            const float g = out.gather;
            const float r = out.release;
            const float swirl_ang = t * 15.0f;
            const float swirl_r = 0.26f * g;
            const float sweep = smooth01(std::max(0.0f, t - t_rel_start) / std::max(0.08f, 0.78f - t_rel_start)) * r;

            c_root_fwd = -0.08f * g + 0.24f * r;
            c_root_up = 0.72f * g + 0.35f * r;
            c_root_lat = 0.18f * g * std::sin(swirl_ang * 0.5f);
            c_torso_yaw = 0.54f * g * std::sin(swirl_ang * 0.5f) - 0.58f * r;
            c_torso_pitch = -0.22f * g + 0.32f * r;
            c_head_pitch = 0.22f * g - 0.08f * r;
            c_clav_l = 0.30f * g + 0.36f * r;
            c_clav_r = 0.30f * g + 0.36f * r;

            const float l_prep_f = 0.32f + swirl_r * 0.30f;
            const float l_prep_l = 0.20f + swirl_r * std::cos(swirl_ang);
            const float l_prep_u = 0.26f + swirl_r * std::sin(swirl_ang);
            const float r_prep_f = 0.32f - swirl_r * 0.30f;
            const float r_prep_l = -0.20f - swirl_r * std::cos(swirl_ang);
            const float r_prep_u = 0.26f - swirl_r * std::sin(swirl_ang);

            const float l_rel_f = 0.50f + 0.05f * sweep;
            const float l_rel_l = 0.16f + 0.40f * sweep;
            const float l_rel_u = 0.34f - 0.14f * sweep;
            const float r_rel_f = 0.50f + 0.05f * sweep;
            const float r_rel_l = -0.16f - 0.40f * sweep;
            const float r_rel_u = 0.34f - 0.14f * sweep;

            const float active_w = std::min(1.0f, g + r);
            const float blend_r = (g + r > 1e-4f) ? (r / (g + r)) : 0.0f;
            c_lf = lerp_f(st_l_fwd, lerp_f(l_prep_f, l_rel_f, blend_r), active_w);
            c_ll = lerp_f(st_l_lat, lerp_f(l_prep_l, l_rel_l, blend_r), active_w);
            c_lu = lerp_f(st_l_up,  lerp_f(l_prep_u, l_rel_u, blend_r), active_w);
            c_rf = lerp_f(st_r_fwd, lerp_f(r_prep_f, r_rel_f, blend_r), active_w);
            c_rl = lerp_f(st_r_lat, lerp_f(r_prep_l, r_rel_l, blend_r), active_w);
            c_ru = lerp_f(st_r_up,  lerp_f(r_prep_u, r_rel_u, blend_r), active_w);

            c_l_wrist = 0.40f * g + 0.64f * r;
            c_r_wrist = 0.40f * g + 0.64f * r;
            c_l_fing = -0.60f * g + 0.34f * r;
            c_r_fing = -0.60f * g + 0.34f * r;
        } else {
            // RadiantBlessing (Heal / Buff): stay grounded with a natural forward blessing gesture (no hovering or wide T-pose arms).
            const float g = out.gather;
            const float r = out.release;

            c_root_fwd = 0.04f * r;
            c_root_up = 0.0f;
            c_torso_pitch = -0.06f * r + 0.04f * g;
            c_head_pitch = 0.08f * r;
            c_clav_l = 0.12f * r;
            c_clav_r = 0.12f * r;

            const float fwd_d = lerp_f(0.22f, 0.36f, r);
            const float lat_d = lerp_f(0.08f, 0.22f, r);
            const float up_d  = lerp_f(0.08f, 0.22f, r);
            c_lf = fwd_d; c_ll = lat_d;  c_lu = up_d;
            c_rf = fwd_d; c_rl = -lat_d; c_ru = up_d;
            c_lw = 0.92f; c_rw = 0.92f;
            c_l_wrist = 0.42f * r;
            c_r_wrist = 0.42f * r;
            c_l_fing = -0.45f * g + 0.28f * r;
            c_r_fing = -0.45f * g + 0.28f * r;
        }

        const float a = out.cast_env;
        if (out.stance_env > 1e-4f) {
            out.root_fwd_m = c_root_fwd * a;
            out.root_up_m = lerp_f(st_root_up * out.stance_env, c_root_up, a);
            out.root_lat_m = lerp_f(st_root_lat * out.stance_env, c_root_lat, a);
            out.torso_yaw_rad = lerp_f(st_torso_yaw * out.stance_env, c_torso_yaw, a);
            out.torso_pitch_rad = lerp_f(st_torso_pitch * out.stance_env, c_torso_pitch, a);
            out.head_pitch_rad = c_head_pitch * a;
            out.clav_l_lift_rad = c_clav_l * a;
            out.clav_r_lift_rad = c_clav_r * a;
            out.l_hand_fwd = lerp_f(st_l_fwd, c_lf, a);
            out.l_hand_lat = lerp_f(st_l_lat, c_ll, a);
            out.l_hand_up  = lerp_f(st_l_up,  c_lu, a);
            out.r_hand_fwd = lerp_f(st_r_fwd, c_rf, a);
            out.r_hand_lat = lerp_f(st_r_lat, c_rl, a);
            out.r_hand_up  = lerp_f(st_r_up,  c_ru, a);
            out.l_arm_w = std::max(out.stance_env * 0.55f, c_lw * a);
            out.r_arm_w = std::max(out.stance_env * 0.55f, c_rw * a);
            out.l_wrist_flare = c_l_wrist * a;
            out.r_wrist_flare = c_r_wrist * a;
            out.l_finger_angle = lerp_f(st_finger * out.stance_env, c_l_fing, a);
            out.r_finger_angle = lerp_f(st_finger * out.stance_env, c_r_fing, a);
        } else {
            out.root_fwd_m = c_root_fwd * a;
            out.root_up_m = c_root_up * a;
            out.root_lat_m = c_root_lat * a;
            out.torso_yaw_rad = c_torso_yaw * a;
            out.torso_pitch_rad = c_torso_pitch * a;
            out.head_pitch_rad = c_head_pitch * a;
            out.clav_l_lift_rad = c_clav_l * a;
            out.clav_r_lift_rad = c_clav_r * a;
            out.l_hand_fwd = c_lf;
            out.l_hand_lat = c_ll;
            out.l_hand_up  = c_lu;
            out.r_hand_fwd = c_rf;
            out.r_hand_lat = c_rl;
            out.r_hand_up  = c_ru;
            out.l_arm_w = c_lw * a;
            out.r_arm_w = c_rw * a;
            out.l_wrist_flare = c_l_wrist * a;
            out.r_wrist_flare = c_r_wrist * a;
            out.l_finger_angle = c_l_fing * a;
            out.r_finger_angle = c_r_fing * a;
        }
        out.finger_angle = out.r_finger_angle;
    }
    return out;
}

SpouseCatchUpWarpEval evaluate_spouse_catchup_warp(const SpouseCatchUpWarpInput& in) noexcept {
    SpouseCatchUpWarpEval out{};
    if (!in.spouse_following || !in.spouse_spawned || in.player_mounted ||
        in.cutscene_suppressed || in.kiss_active) {
        return out;
    }

    // Give freshly summoned spouses 6 seconds for client actor coordinates and AI to settle.
    if (in.last_summon_ms != 0u && in.now_ms >= in.last_summon_ms &&
        (in.now_ms - in.last_summon_ms) < 6000u) {
        return out;
    }

    uint64_t required_dwell_ms = 0u;
    if (!in.spouse_client_loaded) {
        out.is_far = true;
        required_dwell_ms = in.in_combat ? 400u : 700u;
    } else {
        // A loaded client actor inside ActorManager is already within the streamed bubble;
        // readings > 1000m (e.g. 9885m/11319m when ClientMovementActorComponent + 0xB4 has stale/zero sector_x/sector_z)
        // indicate a sector-origin coordinate desync, not real distance. Real cross-region fast travel
        // unloads the client actor (spouse_client_loaded == false) and triggers the branch above.
        if (!std::isfinite(in.distance_m) || in.distance_m < 0.0f || in.distance_m > 1000.0f) {
            return out;
        }
        const float dist_thresh_m = in.in_combat ? 18.0f : 22.0f;
        if (in.distance_m <= dist_thresh_m) {
            return out;
        }
        out.is_far = true;
        required_dwell_ms = in.in_combat ? 400u : 800u;
    }

    if (in.far_since_ms == 0u || in.now_ms < in.far_since_ms) {
        return out;
    }
    if ((in.now_ms - in.far_since_ms) < required_dwell_ms) {
        return out;
    }
    const uint64_t warp_throttle_ms = in.in_combat ? 1800u : 2500u;
    if (in.last_warp_ms != 0u && in.now_ms >= in.last_warp_ms && (in.now_ms - in.last_warp_ms) < warp_throttle_ms) {
        return out;
    }
    out.should_warp = true;
    return out;
}

WitchCombatSwapStep step_witch_combat_swap(
    WitchCombatSwapState& io_state,
    const WitchCombatSwapInput& in) noexcept {
    WitchCombatSwapStep step{};

    // Logout, world exit, or shutdown must never touch server actors; immediately reset and restore CharacterInfo +0x8E.
    if (in.logout_or_shutdown) {
        if (io_state.phase != WitchCombatSwapPhase::Idle) {
            step.should_restore_appearance = true;
        }
        io_state.phase = WitchCombatSwapPhase::Idle;
        io_state.combat_ally_key = 0u;
        io_state.phase_entered_ms = 0u;
        io_state.last_combat_ms = 0u;
        io_state.restore_after_despawn = false;
        return step;
    }

    const bool can_fight =
        in.feature_enabled &&
        in.is_married_witch &&
        in.combat_enabled &&
        in.fight_mode &&
        !in.force_exit;

    const bool elapsed_phase_timed_out =
        (io_state.phase_entered_ms != 0u) &&
        (in.now_ms >= io_state.phase_entered_ms) &&
        ((in.now_ms - io_state.phase_entered_ms) >= kWitchCombatSwapPhaseTimeoutMs);

    switch (io_state.phase) {
    case WitchCombatSwapPhase::Idle: {
        if (!can_fight || !in.spouse_following || !in.lt_spouse_spawned || !in.enemies_engaged) {
            return step;
        }
        if (io_state.last_swap_ended_ms != 0u &&
            in.now_ms >= io_state.last_swap_ended_ms &&
            (in.now_ms - io_state.last_swap_ended_ms) < kWitchCombatSwapCooldownMs) {
            return step;
        }
        io_state.phase = WitchCombatSwapPhase::DespawningSpouse;
        io_state.combat_ally_key = 0u;
        io_state.phase_entered_ms = in.now_ms;
        io_state.last_combat_ms = in.now_ms;
        io_state.restore_after_despawn = true;
        step.action = WitchCombatSwapAction::DespawnLivingTogether;
        step.should_mirror_appearance = true;
        return step;
    }

    case WitchCombatSwapPhase::DespawningSpouse: {
        if (!can_fight) {
            step.should_restore_appearance = true;
            if (!in.lt_spouse_spawned && in.is_married_witch) {
                io_state.phase = WitchCombatSwapPhase::RestoringSpouse;
                io_state.phase_entered_ms = in.now_ms;
                step.action = WitchCombatSwapAction::RestoreLivingTogether;
            } else {
                io_state.phase = WitchCombatSwapPhase::Idle;
                io_state.phase_entered_ms = 0u;
                io_state.last_swap_ended_ms = in.now_ms;
            }
            return step;
        }
        if (!in.lt_spouse_spawned) {
            io_state.phase = WitchCombatSwapPhase::SpawningAlly;
            io_state.phase_entered_ms = in.now_ms;
            io_state.last_combat_ms = in.now_ms;
            step.action = WitchCombatSwapAction::SpawnCombatWitch;
            step.should_mirror_appearance = true;
            return step;
        }
        if (elapsed_phase_timed_out) {
            io_state.phase = WitchCombatSwapPhase::Idle;
            io_state.phase_entered_ms = 0u;
            io_state.last_swap_ended_ms = in.now_ms;
            step.should_restore_appearance = true;
        }
        return step;
    }

    case WitchCombatSwapPhase::SpawningAlly: {
        if (io_state.combat_ally_key != 0u && in.combat_ally_alive) {
            io_state.phase = WitchCombatSwapPhase::CombatActive;
            io_state.phase_entered_ms = in.now_ms;
            io_state.last_combat_ms = in.now_ms;
            if (!can_fight) {
                io_state.phase = WitchCombatSwapPhase::DespawningAlly;
                io_state.phase_entered_ms = in.now_ms;
                io_state.restore_after_despawn = in.is_married_witch;
                step.action = WitchCombatSwapAction::DespawnCombatWitch;
                step.should_restore_appearance = true;
            }
            return step;
        }
        if (!can_fight || elapsed_phase_timed_out) {
            step.should_restore_appearance = true;
            if (io_state.combat_ally_key != 0u) {
                io_state.phase = WitchCombatSwapPhase::DespawningAlly;
                io_state.phase_entered_ms = in.now_ms;
                io_state.restore_after_despawn = in.is_married_witch;
                step.action = WitchCombatSwapAction::DespawnCombatWitch;
            } else if (in.is_married_witch && !in.lt_spouse_spawned) {
                io_state.phase = WitchCombatSwapPhase::RestoringSpouse;
                io_state.phase_entered_ms = in.now_ms;
                step.action = WitchCombatSwapAction::RestoreLivingTogether;
            } else {
                io_state.phase = WitchCombatSwapPhase::Idle;
                io_state.phase_entered_ms = 0u;
                io_state.last_swap_ended_ms = in.now_ms;
            }
            return step;
        }
        return step;
    }

    case WitchCombatSwapPhase::CombatActive: {
        if (in.enemies_engaged) {
            io_state.last_combat_ms = in.now_ms;
        }
        if (io_state.combat_ally_key == 0u || !in.combat_ally_alive) {
            io_state.combat_ally_key = 0u;
            step.should_restore_appearance = true;
            if (in.is_married_witch && !in.lt_spouse_spawned) {
                io_state.phase = WitchCombatSwapPhase::RestoringSpouse;
                io_state.phase_entered_ms = in.now_ms;
                step.action = WitchCombatSwapAction::RestoreLivingTogether;
            } else {
                io_state.phase = WitchCombatSwapPhase::Idle;
                io_state.phase_entered_ms = 0u;
                io_state.last_swap_ended_ms = in.now_ms;
            }
            return step;
        }
        const bool out_of_combat_expired =
            !in.enemies_engaged &&
            (io_state.last_combat_ms != 0u) &&
            (in.now_ms >= io_state.last_combat_ms) &&
            ((in.now_ms - io_state.last_combat_ms) >= kWitchCombatExitDelayMs);
        if (!can_fight || out_of_combat_expired) {
            io_state.phase = WitchCombatSwapPhase::DespawningAlly;
            io_state.phase_entered_ms = in.now_ms;
            io_state.restore_after_despawn = in.is_married_witch;
            step.action = WitchCombatSwapAction::DespawnCombatWitch;
            step.should_restore_appearance = true;
        }
        return step;
    }

    case WitchCombatSwapPhase::DespawningAlly: {
        if (io_state.combat_ally_key == 0u || !in.combat_ally_alive || elapsed_phase_timed_out) {
            io_state.combat_ally_key = 0u;
            step.should_restore_appearance = true;
            if (io_state.restore_after_despawn && in.is_married_witch && !in.lt_spouse_spawned) {
                io_state.phase = WitchCombatSwapPhase::RestoringSpouse;
                io_state.phase_entered_ms = in.now_ms;
                step.action = WitchCombatSwapAction::RestoreLivingTogether;
            } else {
                io_state.phase = WitchCombatSwapPhase::Idle;
                io_state.phase_entered_ms = 0u;
                io_state.last_swap_ended_ms = in.now_ms;
            }
        }
        return step;
    }

    case WitchCombatSwapPhase::RestoringSpouse: {
        if (in.lt_spouse_spawned || !in.is_married_witch || elapsed_phase_timed_out) {
            io_state.phase = WitchCombatSwapPhase::Idle;
            io_state.phase_entered_ms = 0u;
            io_state.last_swap_ended_ms = in.now_ms;
            step.should_restore_appearance = true;
        }
        return step;
    }
    }

    return step;
}

WitchRangedAiStep step_witch_ranged_ai(
    WitchRangedAiState& io_state,
    const WitchRangedAiInput& in) noexcept {
    WitchRangedAiStep step{};

    const bool can_operate =
        in.feature_enabled && in.is_married_witch && in.combat_enabled &&
        in.fight_mode && in.spouse_spawned && !in.force_cancel;

    if (!can_operate) {
        if (in.cast_in_progress || io_state.phase == WitchRangedAiPhase::Casting) {
            step.action = WitchRangedAiAction::CancelCast;
        }
        io_state.phase = WitchRangedAiPhase::Idle;
        io_state.phase_entered_ms = 0u;
        return step;
    }

    if (in.enemies_engaged) {
        io_state.last_combat_ms = in.now_ms;
    }
    const bool want_cast = in.enemies_engaged || in.need_post_fight_heal;
    const bool stance_recent =
        (io_state.last_combat_ms != 0u) &&
        (in.now_ms >= io_state.last_combat_ms) &&
        ((in.now_ms - io_state.last_combat_ms) < kWitchAiStanceHoldMs);

    if (in.cast_in_progress) {
        io_state.phase = WitchRangedAiPhase::Casting;
        step.in_combat_stance = true;
        return step;
    }

    switch (io_state.phase) {
    case WitchRangedAiPhase::Casting: {
        // Cast just completed on this tick; enter short recovery so animations settle cleanly.
        io_state.phase = WitchRangedAiPhase::Recovering;
        io_state.phase_entered_ms = in.now_ms;
        step.in_combat_stance = want_cast || stance_recent;
        return step;
    }

    case WitchRangedAiPhase::Recovering: {
        step.in_combat_stance = want_cast || stance_recent;
        if (!want_cast && !stance_recent) {
            io_state.phase = WitchRangedAiPhase::Idle;
            io_state.phase_entered_ms = 0u;
            return step;
        }
        if (in.now_ms >= io_state.phase_entered_ms &&
            (in.now_ms - io_state.phase_entered_ms) >= kWitchAiRecoverMs) {
            io_state.phase = want_cast ? WitchRangedAiPhase::Engaging : WitchRangedAiPhase::Idle;
            io_state.phase_entered_ms = in.now_ms;
        }
        return step;
    }

    case WitchRangedAiPhase::Idle: {
        if (want_cast) {
            io_state.phase = WitchRangedAiPhase::Engaging;
            io_state.phase_entered_ms = in.now_ms;
            step.in_combat_stance = true;
        } else {
            step.in_combat_stance = stance_recent;
            return step;
        }
        [[fallthrough]];
    }

    case WitchRangedAiPhase::Engaging: {
        if (!want_cast) {
            io_state.phase = WitchRangedAiPhase::Idle;
            io_state.phase_entered_ms = 0u;
            step.in_combat_stance = stance_recent;
            return step;
        }
        step.in_combat_stance = true;
        // Arcane Phase-Step (Witch Blink): when melee enemies close within 5.5m, blink back to optimal casting range!
        const bool enemy_too_close =
            in.enemies_engaged &&
            std::isfinite(in.nearest_enemy_dist_m) &&
            in.nearest_enemy_dist_m > 0.1f &&
            in.nearest_enemy_dist_m < kWitchAiPhaseStepTriggerDistM;
        const bool phase_step_cd_ready =
            (io_state.last_phase_step_ms == 0u) ||
            (in.now_ms >= io_state.last_phase_step_ms &&
             (in.now_ms - io_state.last_phase_step_ms) >= kWitchAiPhaseStepCooldownMs);
        if (enemy_too_close && phase_step_cd_ready) {
            io_state.last_phase_step_ms = in.now_ms;
            io_state.last_face_ms = in.now_ms;
            step.action = WitchRangedAiAction::PhaseStep;
            return step;
        }
        if (!in.cast_cd_ready) {
            return step;
        }
        const bool need_face =
            std::isfinite(in.abs_yaw_error_rad) &&
            (in.abs_yaw_error_rad > kWitchAiFaceThresholdRad);
        const bool face_cd_ready =
            (io_state.last_face_ms == 0u) ||
            (in.now_ms >= io_state.last_face_ms &&
             (in.now_ms - io_state.last_face_ms) >= kWitchAiFaceCooldownMs);
        if (need_face && face_cd_ready) {
            io_state.phase = WitchRangedAiPhase::Facing;
            io_state.phase_entered_ms = in.now_ms;
            io_state.last_face_ms = in.now_ms;
            step.action = WitchRangedAiAction::FaceTarget;
            return step;
        }
        io_state.phase = WitchRangedAiPhase::Casting;
        io_state.phase_entered_ms = in.now_ms;
        step.action = WitchRangedAiAction::StartCast;
        return step;
    }

    case WitchRangedAiPhase::Facing: {
        if (!want_cast) {
            io_state.phase = WitchRangedAiPhase::Idle;
            io_state.phase_entered_ms = 0u;
            step.in_combat_stance = stance_recent;
            return step;
        }
        step.in_combat_stance = true;
        const bool settled =
            (in.now_ms >= io_state.phase_entered_ms) &&
            ((in.now_ms - io_state.phase_entered_ms) >= kWitchAiFaceSettleMs);
        const bool aligned =
            std::isfinite(in.abs_yaw_error_rad) &&
            (in.abs_yaw_error_rad <= kWitchAiFaceThresholdRad);
        if (in.cast_cd_ready && (aligned || settled)) {
            io_state.phase = WitchRangedAiPhase::Casting;
            io_state.phase_entered_ms = in.now_ms;
            step.action = WitchRangedAiAction::StartCast;
        }
        return step;
    }
    }

    return step;
}

WitchAnimWorkflowStep step_witch_anim_workflow(
    WitchAnimWorkflowState& io_state,
    const WitchAnimWorkflowInput& in) noexcept {
    WitchAnimWorkflowStep step{};

    if (in.cast_in_progress) {
        io_state.mode = WitchAnimMode::Casting;
        io_state.mode_entered_ms = in.now_ms;
        return step;
    }

    if (!in.in_combat_stance) {
        if (io_state.mode != WitchAnimMode::Relaxed && io_state.mode != WitchAnimMode::ExitingCombat) {
            io_state.mode = WitchAnimMode::ExitingCombat;
            io_state.mode_entered_ms = in.now_ms;
            io_state.last_assert_ms = in.now_ms;
            step.play_clip = true;
            step.clip_idx = kWitchClipExitCombat;
            step.blend_sec = 0.25f;
            step.loop = false;
            return step;
        }
        if (io_state.mode == WitchAnimMode::ExitingCombat &&
            in.now_ms >= io_state.mode_entered_ms &&
            (in.now_ms - io_state.mode_entered_ms) >= kWitchAnimEnterCombatMs) {
            io_state.mode = WitchAnimMode::Relaxed;
            io_state.mode_entered_ms = in.now_ms;
        }
        return step;
    }

    // Active combat stance (not currently casting): enter combat cleanly, then hold poised Witch
    // CombatIdle / CombatWalk / CombatRun continuously so civilian cowering never takes channel 0.
    if (io_state.mode == WitchAnimMode::Relaxed || io_state.mode == WitchAnimMode::ExitingCombat) {
        io_state.mode = WitchAnimMode::EnteringCombat;
        io_state.mode_entered_ms = in.now_ms;
        io_state.last_assert_ms = in.now_ms;
        step.play_clip = true;
        step.clip_idx = kWitchClipEnterCombat;
        step.blend_sec = 0.22f;
        step.loop = false;
        return step;
    }

    if (io_state.mode == WitchAnimMode::EnteringCombat) {
        if (in.now_ms < io_state.mode_entered_ms ||
            (in.now_ms - io_state.mode_entered_ms) < kWitchAnimEnterCombatMs) {
            return step;
        }
    }

    const float spd = std::isfinite(in.move_speed_mps) ? in.move_speed_mps : 0.0f;
    WitchAnimMode desired = WitchAnimMode::CombatIdle;
    uint8_t desired_clip = kWitchClipCombatIdle;
    float desired_blend = (io_state.mode == WitchAnimMode::Casting) ? 0.26f : 0.22f;
    if (io_state.mode == WitchAnimMode::CombatRun) {
        if (spd >= 1.80f) {
            desired = WitchAnimMode::CombatRun;
            desired_clip = kWitchClipCombatRun;
            desired_blend = 0.20f;
        } else if (spd >= 0.25f) {
            desired = WitchAnimMode::CombatWalk;
            desired_clip = kWitchClipCombatWalk;
            desired_blend = 0.20f;
        }
    } else if (io_state.mode == WitchAnimMode::CombatWalk) {
        if (spd >= 2.50f) {
            desired = WitchAnimMode::CombatRun;
            desired_clip = kWitchClipCombatRun;
            desired_blend = 0.20f;
        } else if (spd >= 0.25f) {
            desired = WitchAnimMode::CombatWalk;
            desired_clip = kWitchClipCombatWalk;
            desired_blend = 0.20f;
        }
    } else {
        if (spd >= 2.50f) {
            desired = WitchAnimMode::CombatRun;
            desired_clip = kWitchClipCombatRun;
            desired_blend = 0.20f;
        } else if (spd >= 0.65f) {
            desired = WitchAnimMode::CombatWalk;
            desired_clip = kWitchClipCombatWalk;
            desired_blend = 0.20f;
        }
    }

    const bool mode_changed = (io_state.mode != desired);
    const bool need_reassert =
        (io_state.last_assert_ms == 0u) ||
        (in.now_ms >= io_state.last_assert_ms && (in.now_ms - io_state.last_assert_ms) >= kWitchAnimReassertMs);

    if (mode_changed || need_reassert) {
        io_state.mode = desired;
        if (mode_changed) {
            io_state.mode_entered_ms = in.now_ms;
        }
        io_state.last_assert_ms = in.now_ms;
        step.play_clip = true;
        step.clip_idx = desired_clip;
        step.blend_sec = mode_changed ? desired_blend : 0.26f;
        step.loop = true;
    }
    return step;
}

std::string clean_npc_display_name(std::string_view raw) {
    std::string s(raw);
    auto trim = [](std::string& str) {
        while (!str.empty() && std::isspace(static_cast<unsigned char>(str.front()))) str.erase(str.begin());
        while (!str.empty() && std::isspace(static_cast<unsigned char>(str.back()))) str.pop_back();
    };
    trim(s);
    if (s.empty()) return {};

    for (const char* pfx : {"NHW_Unique_", "NHM_Unique_", "NHW_", "NHM_", "NPC_", "Npc_"}) {
        const size_t plen = std::strlen(pfx);
        if (s.size() > plen && s.compare(0, plen, pfx) == 0) {
            s.erase(0, plen);
            break;
        }
    }

    for (char& ch : s) {
        if (ch == '_') ch = ' ';
    }
    trim(s);

    // Strip trailing internal numeric IDs (e.g. "Turnuli 200010254") and trailing "Store" / "Shop" tags.
    bool stripped = true;
    while (stripped && !s.empty()) {
        stripped = false;
        trim(s);
        const size_t sp = s.find_last_of(' ');
        if (sp == std::string::npos || sp == 0u) {
            break;
        }
        const std::string_view tail(s.data() + sp + 1u, s.size() - (sp + 1u));
        bool all_digits = !tail.empty();
        for (char c : tail) {
            if (!std::isdigit(static_cast<unsigned char>(c))) {
                all_digits = false;
                break;
            }
        }
        if (all_digits || tail == "Store" || tail == "Shop") {
            s.erase(sp);
            stripped = true;
        }
    }

    std::string out;
    out.reserve(s.size());
    bool prev_space = false;
    for (char ch : s) {
        const bool is_sp = (std::isspace(static_cast<unsigned char>(ch)) != 0);
        if (is_sp) {
            if (!prev_space && !out.empty()) {
                out.push_back(' ');
            }
        } else {
            out.push_back(ch);
        }
        prev_space = is_sp;
    }
    trim(out);
    return out;
}

std::string format_spouse_speaker_name(
    const std::string& raw_char_name,
    const std::string& display_name,
    NpcGender gender,
    bool is_witch_spouse) {
    if (is_witch_spouse) {
        const WitchSchool ws = classify_witch_school(raw_char_name, display_name);
        if (ws == WitchSchool::Power) return "Areciel";
        if (ws == WitchSchool::Wisdom) return "Elowen";
        if (ws == WitchSchool::Goodness) return "Bari";
        if (ws == WitchSchool::Modesty) return "Lyseleah";
    }

    auto is_generic_or_raw_token = [](const std::string& s) -> bool {
        if (s.empty() || s == "Married Spouse" || s == "Spouse") return true;
        bool has_alpha = false;
        for (char ch : s) {
            if (std::isalpha(static_cast<unsigned char>(ch))) {
                has_alpha = true;
                break;
            }
        }
        return !has_alpha;
    };

    const std::string cleaned_display = clean_npc_display_name(display_name);
    if (!is_generic_or_raw_token(cleaned_display)) {
        return cleaned_display;
    }

    // If raw_char_name has no underscores and is human-readable, use it directly.
    if (!raw_char_name.empty() && raw_char_name.find('_') == std::string::npos && !is_generic_or_raw_token(raw_char_name)) {
        return raw_char_name;
    }

    if (gender == NpcGender::Male) {
        return is_witch_spouse ? "Husband (Witch)" : "Husband";
    }
    if (gender == NpcGender::Female) {
        return is_witch_spouse ? "Wife (Witch)" : "Wife";
    }
    return is_witch_spouse ? "Witch Spouse" : "Spouse";
}

float compute_effective_ui_scale(
    uint32_t ui_scale_percent,
    int window_dpi,
    int game_height_px) noexcept {
    if (ui_scale_percent != 0u) {
        const uint32_t clamped = std::clamp(ui_scale_percent, 75u, 200u);
        return static_cast<float>(clamped) / 100.0f;
    }
    const float dpi_scale = (window_dpi >= 72)
        ? std::clamp(static_cast<float>(window_dpi) / 96.0f, 1.0f, 2.0f)
        : 1.0f;
    float res_scale = 1.0f;
    if (game_height_px > 1080) {
        // Scales smoothly for 1440p (~1.15x) and 2160p / 2K+2.25x DLDSR (~1.50x) even when Windows DPI stays 96.
        res_scale = 1.0f + ((static_cast<float>(game_height_px) - 1080.0f) / 1080.0f) * 0.50f;
    }
    float eff = std::max(dpi_scale, res_scale);
    // Keep the 660px logical Hub window comfortably within 88% of the game window height when known.
    if (game_height_px >= 480) {
        const float max_fit = (static_cast<float>(game_height_px) * 0.88f) / 660.0f;
        if (eff > max_fit) {
            eff = max_fit;
        }
    }
    return std::clamp(eff, 0.75f, 2.0f);
}

} // namespace nax::sj
