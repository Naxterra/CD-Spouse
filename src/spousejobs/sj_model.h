#pragma once

#include "sj_config.h"

#include <cstdint>
#include <string>
#include <string_view>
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

enum class WitchSchool : uint8_t {
    None = 0u,
    Power = 1u,    // Crimson Desert Witch of Power (Fire)
    Wisdom = 2u,   // Hernand Witch of Wisdom (Frost & Lightning)
    Goodness = 3u, // Pailune Witch of Goodness (Wind & Restoration)
    Modesty = 4u,  // Demeniss Witch of Modesty (Abyss & Protection)
};

bool is_witch_store_character(const std::string& char_name, const std::string& store_name) noexcept;
WitchSchool classify_witch_school(const std::string& char_name, const std::string& store_name) noexcept;
const char* witch_school_name(WitchSchool school) noexcept;

// Filters out unsafe, instant-death, debug, quest, or passive skills before dynamic Witch combat skill selection.
bool is_safe_witch_combat_skill_name(std::string_view skill_name) noexcept;
int score_witch_offense_skill(WitchSchool school, std::string_view skill_name) noexcept;
int score_witch_blessing_skill(WitchSchool school, std::string_view skill_name) noexcept;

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

struct RomanceInteractionEntry {
    uint16_t index = kInvalidIndex16;
    uint32_t key = 0;
    std::string name;
};

constexpr size_t kMaxRomanceKeysPerCmd = 16u;

bool is_marital_state_married(uint8_t state) noexcept;

// Recognizes vanilla spouse affection/romance InteractionInfo names while excluding quest, cutscene, divorce,
// debug, shop, monster, and non-spouse gimmick interactions.
bool is_vanilla_romance_interaction_name(const std::string& name) noexcept;

// Parses comma-separated InteractionInfo names or numeric keys from ExtraSpouseInteractions.
std::vector<std::string> parse_extra_interactions_csv(const std::string& csv);

bool matches_extra_interaction_token(
    const std::string& token,
    uint32_t interaction_key,
    const std::string& interaction_name) noexcept;

// Merges desired interaction indices onto existing indices in order, deduplicating and bounding by kMaxSaneCharInteractions.
// Returns true if at least one new key was appended.
bool merge_interaction_keys(
    const uint16_t* existing,
    uint32_t existing_count,
    const uint16_t* desired,
    size_t desired_count,
    std::vector<uint16_t>& out_merged);

// Verified from CharacterInfo + 0x53 (ConditionData_CheckGender at 0x257B6E0) and eGender registrar (0x1C0D6C..0x1C0DA0).
enum class NpcGender : uint8_t {
    Unknown = 0u,
    Male = 1u,
    Female = 2u,
};

// Rewrites short singular-NPC interaction prompts (for example "Get to know them") into male ("him"/"he"/"his")
// and female ("her"/"she"/"her") variants strictly bounded to orig.size() bytes so in-place pool writes never overflow.
// Returns false for non-matching strings, plural/combat strings, or overly long prose.
bool try_build_gendered_prompt_variants(
    std::string_view orig,
    std::string& out_male,
    std::string& out_female);

} // namespace nax::sj
