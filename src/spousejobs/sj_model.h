#pragma once

#include "sj_config.h"

#include <cstdint>
#include <string>
#include <vector>

namespace nax::sj {

constexpr uint16_t kInvalidIndex16 = 0xFFFFu;
constexpr uint32_t kMaxSaneCharInteractions = 64u;
constexpr uint8_t kMaritalStateSingle = 0u;
constexpr uint8_t kMaritalStateDating = 1u;
constexpr uint8_t kMaritalStateMarried = 2u;
constexpr uint8_t kMaritalStateDivorced = 3u;

struct ResolvedJobInteractions {
    uint16_t shop_360_idx = kInvalidIndex16;      // Npc_Shop_360
    uint16_t shop_120_idx = kInvalidIndex16;      // Npc_Shop_120
    uint16_t func_talk_360_idx = kInvalidIndex16; // Npc_FuncNpcTalk_360

    bool has_any() const noexcept {
        return shop_360_idx != kInvalidIndex16 ||
               shop_120_idx != kInvalidIndex16 ||
               func_talk_360_idx != kInvalidIndex16;
    }
};

struct CharacterJobRecord {
    uint16_t char_idx = kInvalidIndex16;
    uint32_t char_key = 0;
    bool is_marriageable = false;
    bool is_witch_store = false;
    uint16_t npc_idx = kInvalidIndex16;
    uint16_t store_idx = kInvalidIndex16;
    uint64_t npc_func_mask = 0;
    std::string char_name;
    std::string npc_name;
    std::string store_name;
};

bool is_witch_store_character(const std::string& char_name, const std::string& store_name) noexcept;

bool should_preserve_character_job(const CharacterJobRecord& rec, const SpouseJobsConfig& cfg) noexcept;

uint16_t select_job_interaction_key(const CharacterJobRecord& rec, const ResolvedJobInteractions& keys) noexcept;

bool is_job_interaction_key(uint16_t key, const ResolvedJobInteractions& keys) noexcept;

bool array_contains_job_interaction(
    const uint16_t* keys,
    uint32_t count,
    const ResolvedJobInteractions& job_keys) noexcept;

// Copies existing keys (bounded by kMaxSaneCharInteractions) and appends job_key if no job interaction is present.
// Returns true if job_key was newly appended, false if already present or invalid/oversized.
bool build_augmented_interaction_array(
    const uint16_t* orig_keys,
    uint32_t orig_count,
    uint16_t job_key,
    const ResolvedJobInteractions& job_keys,
    std::vector<uint16_t>& out_keys);

bool is_marital_state_married(uint8_t state) noexcept;

} // namespace nax::sj
