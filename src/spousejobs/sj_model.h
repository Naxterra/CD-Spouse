#pragma once

#include "sj_config.h"

#include <cstddef>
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

// WitchSchool is defined in sj_aura.h (included via sj_config.h).

enum class WitchSpellKind : uint8_t {
    None = 0u,
    SingleTarget = 1u,
    AoE = 2u,
    Heal = 3u,
    Buff = 4u,
};

bool is_witch_store_character(const std::string& char_name, const std::string& store_name) noexcept;
WitchSchool classify_witch_school(const std::string& char_name, const std::string& store_name) noexcept;
const char* witch_school_name(WitchSchool school) noexcept;
const char* witch_spell_kind_name(WitchSpellKind kind) noexcept;
WitchSchool resolve_effective_witch_school(WitchSchool native_school, WitchSchoolOverride school_override) noexcept;
bool effective_witch_banter_enabled(bool is_native_witch, WitchVoiceProfile voice_profile) noexcept;
const wchar_t* witch_voice_profile_folder(WitchVoiceProfile profile) noexcept;

// Filters out unsafe, instant-death, debug, quest, or passive skills before dynamic Witch combat skill selection.
bool is_safe_witch_combat_skill_name(std::string_view skill_name) noexcept;
int score_witch_offense_skill(WitchSchool school, std::string_view skill_name) noexcept;
int score_witch_aoe_skill(WitchSchool school, std::string_view skill_name) noexcept;
int score_witch_heal_skill(WitchSchool school, std::string_view skill_name) noexcept;
int score_witch_buff_skill(WitchSchool school, std::string_view skill_name) noexcept;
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

constexpr size_t kMaxCustomEquipItems = 4u;

struct CharacterEquipmentData {
    uint16_t equip_item_idx = kInvalidIndex16;     // +0x00
    uint16_t equip_drop_set_idx = kInvalidIndex16; // +0x02
    uint32_t pad_04 = 0u;                          // +0x04
    int64_t dead_drop_percent = 0;                 // +0x08
    int64_t throw_drop_percent = 0;                // +0x10
    int64_t min_endurance_percent = 0;             // +0x18
    int64_t max_endurance_percent = 0;             // +0x20
    int64_t enhanced_percent = 0;                  // +0x28
    uint64_t pad_30[2] = {};                       // +0x30..+0x3F
};
static_assert(sizeof(CharacterEquipmentData) == 0x40, "CharacterEquipmentData must be 64 bytes");

struct WitchCombatEquipFields {
    uint16_t socket_84 = kInvalidIndex16;
    uint16_t equip_info_9e = kInvalidIndex16;
    uint16_t weapon_type_260 = kInvalidIndex16;
    uint64_t equip_list_298_ptr = 0;
    uint64_t equip_list_2a0_cnt = 0;
    bool operator==(const WitchCombatEquipFields&) const = default;
};

uint32_t build_custom_equip_item_list(
    const uint16_t item_indices[kMaxCustomEquipItems],
    CharacterEquipmentData out_entries[kMaxCustomEquipItems]) noexcept;

uint32_t merge_witch_native_and_custom_equip_items(
    const CharacterEquipmentData* native_items,
    uint32_t native_count,
    const CharacterEquipmentData* custom_items,
    uint32_t custom_count,
    CharacterEquipmentData out_entries[kMaxCustomEquipItems]) noexcept;

WitchCombatEquipFields select_witch_combat_equip_fields(
    bool combat_enabled,
    const WitchCombatEquipFields& orig_backup,
    const WitchCombatEquipFields& ref_witch_defaults,
    bool has_custom_gear,
    uint64_t custom_gear_ptr,
    uint64_t custom_gear_cnt_cap) noexcept;

bool should_override_zero_weapon_index_sv(
    bool ai_reinit_done,
    bool weapon_index_found,
    int32_t weapon_index_val) noexcept;

bool is_witch_offense_spell_usable(
    uint16_t skill_idx,
    int64_t skill_dmg,
    bool is_override) noexcept;

constexpr uint16_t kBuffInfoIdxDetectReaction = 1u;
constexpr uint16_t kBuffInfoIdxBattleOrder = 4u;
constexpr uint32_t kBuffLevelDetectReactionBattle = 4u;
constexpr uint32_t kBuffLevelDetectReactionBattleEnemyOnly = 9u;
constexpr uint32_t kBuffLevelBattleOrderMelee = 1u;
constexpr uint32_t kModBuffLevelUniqueIdDetectReaction = 0x534A0001u;
constexpr uint32_t kModBuffLevelUniqueIdBattleOrder = 0x534A0002u;

struct BuffLevelDesc {
    uint64_t start_tick = 0;          // +0x00
    uint64_t end_tick = 0;            // +0x08
    uint32_t level = 0;               // +0x10
    uint32_t unique_id = 0xFFFFFFFFu; // +0x14
    uint32_t reserved_18 = 0;         // +0x18
    uint32_t skill_id = 0;            // +0x1C
    uint8_t flags = 0;                // +0x20
    uint8_t pad[7] = {};              // +0x21..+0x27
};
static_assert(sizeof(BuffLevelDesc) == 0x28, "BuffLevelDesc must be 40 bytes");

BuffLevelDesc make_empty_buff_level_desc() noexcept;
BuffLevelDesc make_active_buff_level_desc(uint64_t tick, uint32_t level, uint32_t unique_id) noexcept;

enum class WitchCastStyle : uint8_t {
    ArcaneLance = 0,     // Classic Hadouken two-hand side coil -> explosive twin-palm forward blast
    TempestNova = 1,     // Focused chest arcane sphere charge -> twin-hand elemental shockwave release
    SkyCall = 2,         // Grand overhead sky invocation -> downward diagonal strike slam
    DualBarrage = 3,     // Crisp 2-beat alternating sorcerer bolt volley
    RadiantBlessing = 4, // Heart-to-open-palm warm restorative / protective blessing
    VoidVortex = 5,      // Circular arcane weaving spiral -> dramatic wide cross-sweep release
};

enum class WitchSpellStage : uint8_t {
    Idle = 0,
    Prepare = 1, // Gathering elemental energy between cupped hands (conjure orb active)
    Release = 2, // Explosive forward thrust unleashing the spell from her palms
    Travel = 3,  // Spell projectile streaking across 3D space toward the target
    Impact = 4,  // Detonation on target synchronized with server skill hit
    Done = 5,
};

struct WitchSpellVfxSet {
    uint32_t conjure_key = 0u;
    uint32_t conjure_secondary_key = 0u;
    uint32_t projectile_key = 0u;
    uint32_t impact_key = 0u;
    uint32_t impact_secondary_key = 0u;
    float conjure_scale = 1.0f;
    float projectile_scale = 1.0f;
    float impact_scale = 1.0f;
    float arc_height_m = 0.35f;
};

struct WitchSpellTimingEval {
    WitchSpellStage stage = WitchSpellStage::Idle;
    uint32_t prepare_ms = 750u;
    uint32_t travel_ms = 450u;
    uint32_t total_anim_ms = 1850u;
    float travel_u = 0.0f;       // 0..1 normalized projectile flight progress
    float arc_offset_y_m = 0.0f; // vertical parabolic arc height in meters at travel_u
    bool should_conjure = false;
    bool should_launch = false;
    bool should_impact = false;
};

WitchSpellVfxSet select_witch_vfx_keys_for_school(
    WitchSchool school,
    WitchSpellKind kind,
    uint32_t variant_index) noexcept;

uint32_t compute_witch_spell_travel_ms(float distance_m) noexcept;

WitchSpellTimingEval evaluate_witch_spell_timing(
    uint64_t start_ms,
    uint32_t prepare_ms,
    uint32_t travel_ms,
    uint64_t now_ms,
    float arc_height_m = 0.35f) noexcept;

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
    int16_t& out_sector_z) noexcept;

bool should_accept_live_spell_target_update(
    float prev_x,
    float prev_y,
    float prev_z,
    float new_x,
    float new_y,
    float new_z) noexcept;

struct WitchCombatAnimWeights {
    float stance_env = 0.0f;       // 0..1 poised battle-mage stance blend between casts
    float cast_env = 0.0f;         // 0..1 active spellcast choreography blend
    float gather = 0.0f;           // 0..1 primary wind-up intensity
    float release = 0.0f;          // 0..1 primary release intensity
    float finger_angle = 0.0f;     // legacy combined finger angle (matches r_finger_angle)
    float hover_phase = 0.0f;      // continuous oscillation [-1, 1]

    // Full-body procedural choreography outputs (in character aim_fwd / aim_left / world_up frame):
    float root_fwd_m = 0.0f;       // Bip01 root lunge / pull-back (meters)
    float root_up_m = 0.0f;        // Bip01 root knee-dip / arcane lift (meters)
    float root_lat_m = 0.0f;       // Bip01 root lateral combat shift (meters)
    float torso_yaw_rad = 0.0f;    // Spine twist (+left / -right)
    float torso_pitch_rad = 0.0f;  // Spine pitch (+forward lunge / -backward arch)
    float head_pitch_rad = 0.0f;   // Head pitch (+upward sky gaze / -downward)
    float clav_l_lift_rad = 0.0f;  // Left clavicle elevation
    float clav_r_lift_rad = 0.0f;  // Right clavicle elevation

    float l_hand_fwd = 0.0f;
    float l_hand_lat = 0.0f;
    float l_hand_up = 0.0f;
    float r_hand_fwd = 0.0f;
    float r_hand_lat = 0.0f;
    float r_hand_up = 0.0f;
    float l_arm_w = 0.0f;
    float r_arm_w = 0.0f;

    float l_wrist_flare = 0.0f;    // Palm-forward wrist extension (radians)
    float r_wrist_flare = 0.0f;
    float l_finger_angle = 0.0f;   // Local-Y finger rotation (negative=curl, positive=splay)
    float r_finger_angle = 0.0f;
};

WitchCombatAnimWeights evaluate_witch_combat_anim(
    bool stance_active,
    uint64_t stance_enter_ms,
    uint64_t stance_exit_ms,
    bool cast_active,
    uint64_t cast_start_ms,
    uint32_t cast_duration_ms,
    uint64_t now_ms,
    WitchCastStyle style = WitchCastStyle::TempestNova,
    uint32_t release_ms = 0u) noexcept;

struct SpouseCatchUpWarpInput {
    bool spouse_following = false;
    bool spouse_spawned = false;
    bool spouse_client_loaded = false;
    bool player_mounted = false;
    bool cutscene_suppressed = false;
    bool kiss_active = false;
    bool in_combat = false;
    float distance_m = 0.0f;       // valid when spouse_client_loaded == true
    uint64_t far_since_ms = 0u;    // timestamp when spouse first became unloaded or beyond threshold
    uint64_t last_warp_ms = 0u;
    uint64_t last_summon_ms = 0u;  // post-summon settle grace so fresh spawns are never despawned
    uint64_t now_ms = 0u;
};

struct SpouseCatchUpWarpEval {
    bool is_far = false;
    bool should_warp = false;
};

SpouseCatchUpWarpEval evaluate_spouse_catchup_warp(const SpouseCatchUpWarpInput& in) noexcept;

// Option 2 Real Combat Witch Companion (SpawnType = 1 Mercenary Pipeline) state machine.
enum class WitchCombatSwapPhase : uint8_t {
    Idle = 0,
    DespawningSpouse = 1,
    SpawningAlly = 2,
    CombatActive = 3,
    DespawningAlly = 4,
    RestoringSpouse = 5,
};

enum class WitchCombatSwapAction : uint8_t {
    None = 0,
    DespawnLivingTogether = 1,
    SpawnCombatWitch = 2,
    DespawnCombatWitch = 3,
    RestoreLivingTogether = 4,
};

struct WitchCombatSwapState {
    WitchCombatSwapPhase phase = WitchCombatSwapPhase::Idle;
    uint32_t combat_ally_key = 0u;
    uint64_t phase_entered_ms = 0u;
    uint64_t last_combat_ms = 0u;
    uint64_t last_swap_ended_ms = 0u;
    bool restore_after_despawn = true;
};

struct WitchCombatSwapInput {
    bool feature_enabled = false;
    bool is_married_witch = false;
    bool combat_enabled = false;
    bool fight_mode = false;
    bool spouse_following = false;
    bool lt_spouse_spawned = false;
    bool enemies_engaged = false;
    bool force_exit = false;         // Passive, Kiss, Shop, Workshop, Mount, Cutscene, disable, divorce
    bool logout_or_shutdown = false; // uiMode == 5, world exit, or shutdown (never touch server actors)
    bool combat_ally_alive = false;  // server/client confirms combat_ally_key is currently spawned
    uint64_t now_ms = 0u;
};

struct WitchCombatSwapStep {
    WitchCombatSwapAction action = WitchCombatSwapAction::None;
    bool should_mirror_appearance = false;
    bool should_restore_appearance = false;
};

constexpr uint64_t kWitchCombatExitDelayMs = 5000u;
constexpr uint64_t kWitchCombatSwapCooldownMs = 1500u;
constexpr uint64_t kWitchCombatSwapPhaseTimeoutMs = 3500u;

WitchCombatSwapStep step_witch_combat_swap(
    WitchCombatSwapState& io_state,
    const WitchCombatSwapInput& in) noexcept;

// Pure mod-driven Ranged Witch Combat AI state machine running directly on the married
// LivingTogether spouse (zero Mercenary actor swap, zero despawn/respawn blink, zero
// ServerField teardown risk).
enum class WitchRangedAiPhase : uint8_t {
    Idle = 0,
    Engaging = 1,
    Facing = 2,
    Casting = 3,
    Recovering = 4,
};

enum class WitchRangedAiAction : uint8_t {
    None = 0,
    FaceTarget = 1,
    StartCast = 2,
    CancelCast = 3,
    PhaseStep = 4,
};

struct WitchRangedAiState {
    WitchRangedAiPhase phase = WitchRangedAiPhase::Idle;
    uint64_t phase_entered_ms = 0u;
    uint64_t last_face_ms = 0u;
    uint64_t last_combat_ms = 0u;
    uint64_t last_phase_step_ms = 0u;
};

struct WitchRangedAiInput {
    bool feature_enabled = false;
    bool is_married_witch = false;
    bool combat_enabled = false;
    bool fight_mode = false;
    bool spouse_spawned = false;
    bool enemies_engaged = false;
    bool need_post_fight_heal = false;
    bool cast_in_progress = false;
    bool cast_cd_ready = false;
    float abs_yaw_error_rad = 0.0f;
    float nearest_enemy_dist_m = 999.0f;
    bool force_cancel = false; // Passive, Kiss, Shop, Workshop, Mount, Cutscene, Logout, Shutdown
    uint64_t now_ms = 0u;
};

struct WitchRangedAiStep {
    WitchRangedAiAction action = WitchRangedAiAction::None;
    bool in_combat_stance = false;
};

constexpr float kWitchAiFaceThresholdRad = 0.28f; // ~16 deg
constexpr uint64_t kWitchAiFaceSettleMs = 120u;
constexpr uint64_t kWitchAiFaceCooldownMs = 400u;
constexpr uint64_t kWitchAiRecoverMs = 200u;
constexpr uint64_t kWitchAiStanceHoldMs = 4000u;
constexpr float kWitchAiPhaseStepTriggerDistM = 5.5f;
constexpr uint64_t kWitchAiPhaseStepCooldownMs = 5500u;

WitchRangedAiStep step_witch_ranged_ai(
    WitchRangedAiState& io_state,
    const WitchRangedAiInput& in) noexcept;

// Continuous native 2_phw Witch animation workflow (eliminates civilian cowering between casts
// and smoothly blends EnterCombat -> CombatIdle / CombatWalk / CombatRun -> Casting -> ExitCombat).
enum class WitchAnimMode : uint8_t {
    Relaxed = 0,
    EnteringCombat = 1,
    CombatIdle = 2,
    CombatWalk = 3,
    CombatRun = 4,
    Casting = 5,
    ExitingCombat = 6,
};

struct WitchAnimWorkflowState {
    WitchAnimMode mode = WitchAnimMode::Relaxed;
    uint64_t mode_entered_ms = 0u;
    uint64_t last_assert_ms = 0u;
};

struct WitchAnimWorkflowInput {
    bool in_combat_stance = false;
    bool cast_in_progress = false;
    float move_speed_mps = 0.0f;
    uint64_t now_ms = 0u;
};

struct WitchAnimWorkflowStep {
    bool play_clip = false;
    uint8_t clip_idx = 0xFFu;
    float blend_sec = 0.20f;
    bool loop = false;
};

constexpr uint8_t kWitchClipCombatIdle = 14u;
constexpr uint8_t kWitchClipEnterCombat = 15u;
constexpr uint8_t kWitchClipExitCombat = 16u;
constexpr uint8_t kWitchClipCombatRun = 17u;
constexpr uint8_t kWitchClipCombatWalk = 18u;
constexpr uint64_t kWitchAnimEnterCombatMs = 260u;
constexpr uint64_t kWitchAnimReassertMs = 2600u;

WitchAnimWorkflowStep step_witch_anim_workflow(
    WitchAnimWorkflowState& io_state,
    const WitchAnimWorkflowInput& in) noexcept;

// Cleanly formats a spouse speaker label for banter subtitles without hardcoding "Wife" for male spouses.
// Strips internal engine prefixes (NHW_Unique_, NHM_, NPC_), trailing _Store/_Shop tags, and trailing numeric IDs
// (for example, "NHM_Unique_Turnuli_200010254" -> "Turnuli").
std::string clean_npc_display_name(std::string_view raw);

// Prefers canonical Witch names, then a cleaned NPC display name, and falls back to gender-accurate
// "Husband" / "Wife" / "Spouse".
std::string format_spouse_speaker_name(
    const std::string& raw_char_name,
    const std::string& display_name,
    NpcGender gender,
    bool is_witch_spouse);

// Computes effective UI scale factor (0.75..2.0) for the Hub and subtitle overlays.
// When ui_scale_percent == 0 ("Auto"), scales cleanly for high-resolution / DLDSR displays (where Windows DPI
// often stays at 96 while game_height_px is 1440..2160+) and respects higher Windows DPI scaling.
float compute_effective_ui_scale(
    uint32_t ui_scale_percent,
    int window_dpi,
    int game_height_px) noexcept;

} // namespace nax::sj

