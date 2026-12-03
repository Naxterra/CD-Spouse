#include "sj_model.h"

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

} // namespace nax::sj
