#include "sj_model.h"

#include <algorithm>
#include <cctype>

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
        contains_ci(s, "kliff_mp") || contains_ci(s, "falling")) {
        return false;
    }
    return true;
}

int score_witch_offense_skill(WitchSchool school, std::string_view skill_name) noexcept {
    if (school == WitchSchool::None || !is_safe_witch_combat_skill_name(skill_name)) {
        return 0;
    }
    const std::string s(skill_name);
    if (contains_ci(s, "buff") || contains_ci(s, "heal") || contains_ci(s, "recovery") || contains_ci(s, "shield")) {
        return 0;
    }
    switch (school) {
        case WitchSchool::Power:
            if (contains_ci(s, "firepillar")) return 100;
            if (contains_ci(s, "firefist")) return 90;
            if (contains_ci(s, "firearrow")) return 85;
            if (contains_ci(s, "flamethrower")) return 80;
            if (contains_ci(s, "fire") || contains_ci(s, "flame")) return 60;
            return 0;
        case WitchSchool::Wisdom:
            if (contains_ci(s, "icetornado")) return 100;
            if (contains_ci(s, "icearea")) return 95;
            if (contains_ci(s, "lightning")) return 90;
            if (contains_ci(s, "icethrower")) return 85;
            if (contains_ci(s, "hugeice")) return 80;
            if (contains_ci(s, "ice") || contains_ci(s, "frost") || contains_ci(s, "shock")) return 60;
            return 0;
        case WitchSchool::Goodness:
            if (contains_ci(s, "wind") && !contains_ci(s, "window")) return 95;
            if (contains_ci(s, "lightning")) return 85;
            if (contains_ci(s, "icetornado")) return 75;
            if (contains_ci(s, "storm") || contains_ci(s, "shock")) return 65;
            return 0;
        case WitchSchool::Modesty:
            if (contains_ci(s, "abyss") && !contains_ci(s, "abyssgear") && !contains_ci(s, "abysshp")) return 95;
            if (contains_ci(s, "lightning")) return 85;
            if (contains_ci(s, "icearea")) return 80;
            if (contains_ci(s, "shadow") || contains_ci(s, "dark") || contains_ci(s, "curse")) return 70;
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
    switch (school) {
        case WitchSchool::Power:
            if (contains_ci(s, "rushattackbuff")) return 100;
            if (contains_ci(s, "attackbuff") || contains_ci(s, "powerbuff")) return 90;
            return 0;
        case WitchSchool::Wisdom:
            if (contains_ci(s, "iceshield")) return 100;
            if (contains_ci(s, "shield")) return 85;
            if (contains_ci(s, "rushattackbuff")) return 70;
            return 0;
        case WitchSchool::Goodness:
            if (contains_ci(s, "hprecovery") || contains_ci(s, "heal")) return 100;
            if (contains_ci(s, "recovery")) return 85;
            if (contains_ci(s, "rushattackbuff")) return 70;
            return 0;
        case WitchSchool::Modesty:
            if (contains_ci(s, "iceshield")) return 95;
            if (contains_ci(s, "defensebuff") || contains_ci(s, "shield")) return 90;
            if (contains_ci(s, "rushattackbuff")) return 70;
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

} // namespace nax::sj
