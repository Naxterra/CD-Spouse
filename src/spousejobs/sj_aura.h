#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace nax::sj {

enum class WitchSchool : uint8_t {
    None = 0u,
    Power = 1u,    // Crimson Desert Witch of Power (Fire)
    Wisdom = 2u,   // Hernand Witch of Wisdom (Frost & Lightning)
    Goodness = 3u, // Pailune Witch of Goodness (Wind & Restoration)
    Modesty = 4u,  // Demeniss Witch of Modesty (Abyss & Protection)
};

enum class AuraMode : uint8_t {
    Off = 0,
    AlwaysOn = 1,
    CombatOnly = 2,
};

enum class AuraAnchor : uint8_t {
    Ground = 0,      // Actor-attached low hem / ground trail (base Y = 0.00m)
    Pelvis = 1,      // Actor-attached pelvis / cloak waist (base Y = 0.10m)
    LowerSpine = 2,  // Actor-attached lower spine (base Y = 0.25m)
    GroundSigil = 3, // Actor-attached flat ground sigil under root (base Y = 0.00m)
    LeftHand = 4,    // Optional rate-limited one-shot hand accent (IPoseModifier left palm)
    RightHand = 5,   // Optional rate-limited one-shot hand accent (IPoseModifier right palm)
};

constexpr size_t kAuraSchoolCount = 4u; // Power=0, Wisdom=1, Goodness=2, Modesty=3
constexpr size_t kAuraLayerCount = 3u;  // Layer 1 (Hem)=0, Layer 2 (Rising)=1, Layer 3 (Accent)=2
constexpr uint32_t kAuraTintNative = 0xFFFFFFFFu; // No color override (use native .pae color)

struct AuraLayerConfig {
    uint32_t effect_key = 0u; // 0 disables this layer
    AuraAnchor anchor = AuraAnchor::Ground;
    float offset_x = 0.0f;    // Side offset in meters (-1.00 .. +1.00)
    float offset_y = 0.08f;   // Height offset in meters relative to anchor base (-0.50 .. +1.50)
    float offset_z = 0.0f;    // Depth offset in meters (-1.00 .. +1.00)
    uint32_t scale_pct = 55u; // Layer scale percent (5 .. 200)
    uint32_t tint_rgb = kAuraTintNative; // 0x00RRGGBB native Color/EmissiveColor tint, or kAuraTintNative

    bool operator==(const AuraLayerConfig& o) const noexcept;
    bool operator!=(const AuraLayerConfig& o) const noexcept { return !(*this == o); }
};

struct AuraTintPreset {
    uint32_t rgb = kAuraTintNative;
    const char* label = "";
};

struct AuraSchoolProfile {
    std::array<AuraLayerConfig, kAuraLayerCount> layers{};
};

struct AuraCandidateEntry {
    uint32_t effect_key = 0u;
    const char* label = "";
    const char* engine_name = "";
};

const char* aura_mode_name(AuraMode mode) noexcept;
const wchar_t* aura_mode_label(AuraMode mode) noexcept;
AuraMode parse_aura_mode(std::string_view raw, AuraMode fallback) noexcept;

const char* aura_anchor_name(AuraAnchor anchor) noexcept;
const wchar_t* aura_anchor_label(AuraAnchor anchor) noexcept;
AuraAnchor parse_aura_anchor(std::string_view raw, AuraAnchor fallback) noexcept;
bool is_hand_aura_anchor(AuraAnchor anchor) noexcept;
float aura_anchor_base_y(AuraAnchor anchor) noexcept;

int witch_school_to_aura_index(WitchSchool school) noexcept;
WitchSchool aura_index_to_witch_school(int idx) noexcept;
const char* aura_school_ini_prefix(int school_idx) noexcept;
const wchar_t* aura_school_short_label(int school_idx) noexcept;
const wchar_t* aura_layer_short_label(int layer_idx) noexcept;

AuraLayerConfig clamp_aura_layer_config(AuraLayerConfig cfg) noexcept;
AuraLayerConfig default_aura_layer_config(WitchSchool school, size_t layer_idx) noexcept;
AuraSchoolProfile default_aura_school_profile(WitchSchool school) noexcept;
std::array<AuraSchoolProfile, kAuraSchoolCount> default_aura_profiles() noexcept;

bool is_builtin_blacklisted_aura_key(uint32_t effect_key) noexcept;
bool is_aura_effect_blacklisted(uint32_t effect_key, const std::vector<uint32_t>& extra_blacklist) noexcept;
bool add_unique_aura_blacklist_key(std::vector<uint32_t>& blacklist, uint32_t effect_key);
std::vector<uint32_t> parse_u32_csv(std::string_view csv);
std::string format_u32_csv(const std::vector<uint32_t>& vals);

const AuraCandidateEntry* aura_candidates_for_school(WitchSchool school, size_t& out_count) noexcept;
const char* find_aura_candidate_label(WitchSchool school, uint32_t effect_key) noexcept;
const char* find_aura_engine_name(uint32_t effect_key) noexcept;

std::string format_aura_tint_hex(uint32_t tint_rgb);
uint32_t parse_aura_tint_hex(std::string_view raw, uint32_t fallback) noexcept;
const char* find_aura_tint_label(uint32_t tint_rgb) noexcept;
uint32_t step_aura_tint_preset(uint32_t current_rgb, int delta) noexcept;

struct CivilianFearRecoveryDecision {
    bool clear_detect_target = false;
    bool send_calm_follow = false;
};

// Pure decision gate preventing peaceful standing spouses (enemies == 0, calm reaction, spAct == 2)
// from receiving 1 Hz OnPartyJoinFollow resets that cause repeating idle hand gestures and silent talk loops.
CivilianFearRecoveryDecision evaluate_civilian_fear_recovery(
    bool has_fear_detect_reaction,
    bool ai_diag_valid,
    uint32_t ai_s1_hash,
    uint8_t sp_act_flag,
    bool in_active_combat) noexcept;
uint32_t step_aura_candidate_key(
    WitchSchool school,
    uint32_t current_key,
    int delta,
    const std::vector<uint32_t>& extra_blacklist) noexcept;
uint32_t step_valid_effect_key(
    const std::vector<uint32_t>& sorted_valid_keys,
    uint32_t current_key,
    int delta,
    const std::vector<uint32_t>& extra_blacklist) noexcept;

struct AuraEvalInput {
    bool mod_enabled = true;
    AuraMode mode = AuraMode::CombatOnly;
    WitchSchool effective_school = WitchSchool::None;
    bool spouse_present = false;
    bool in_combat = false;
    bool is_casting = false;
    bool is_stationary_idle = false;
    bool suppressed_cutscene = false;
    bool suppressed_riding = false;
    bool suppressed_romance = false;
    bool suppressed_wardrobe = false;
    bool tuner_preview_active = false;
    WitchSchool tuner_school = WitchSchool::Power;
    uint8_t tuner_layer_idx = 0u;
    uint32_t global_scale_pct = 100u;
    std::array<AuraSchoolProfile, kAuraSchoolCount> profiles = default_aura_profiles();
    std::vector<uint32_t> extra_blacklist{};
};

struct AuraLayerDesired {
    bool want_active = false;
    uint32_t effect_key = 0u;
    AuraAnchor anchor = AuraAnchor::Ground;
    float offset_x = 0.0f;
    float offset_y = 0.0f;
    float offset_z = 0.0f;
    float effective_scale = 0.55f;
    uint32_t tint_rgb = kAuraTintNative;
    bool is_hand_oneshot = false;
};

struct AuraLayerPlan {
    bool any_active = false;
    bool suppressed = false;
    WitchSchool active_school = WitchSchool::None;
    std::array<AuraLayerDesired, kAuraLayerCount> layers{};
};

AuraLayerPlan evaluate_aura_layer_plan(const AuraEvalInput& in) noexcept;

struct AuraAttachedLayerState {
    bool attached = false;
    uint32_t effect_key = 0u;
    AuraAnchor anchor = AuraAnchor::Ground;
    float offset_x = 0.0f;
    float offset_y = 0.0f;
    float offset_z = 0.0f;
    float effective_scale = 0.0f;
    uint32_t tint_rgb = kAuraTintNative;
};

struct AuraSyncOps {
    std::array<uint32_t, kAuraLayerCount> remove_keys{};
    size_t remove_count = 0u;
    std::array<bool, kAuraLayerCount> attach_layer{};
    std::array<bool, kAuraLayerCount> detach_state_layer{};
    std::array<bool, kAuraLayerCount> update_tint_layer{};
    bool host_changed = false;
};

// Computes exact detach-first, then attach/re-attach operations for actor-attached layers
// (non-hand layers). Automatically re-attaches surviving layers that shared a removed effect_key
// because FnClientRemoveEffect matches effect_key with sub_id=0.
AuraSyncOps compute_aura_sync_ops(
    uint32_t current_host_key,
    uint32_t desired_host_key,
    const std::array<AuraAttachedLayerState, kAuraLayerCount>& attached,
    const AuraLayerPlan& plan,
    bool allow_live_tint_update = true) noexcept;

} // namespace nax::sj
