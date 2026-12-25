#pragma once

#include "sj_model.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

namespace nax::sj {

// Verified WeatherState bit flags from CrimsonDesert.exe (0x5EDF6E8 / 0x1A62F60).
namespace weather_flag {
constexpr uint32_t kRainy = 1u << 0;
constexpr uint32_t kSnowy = 1u << 1;
constexpr uint32_t kWindy = 1u << 2;
constexpr uint32_t kFog = 1u << 3;
constexpr uint32_t kCloudy = 1u << 4;
constexpr uint32_t kSunny = 1u << 5;
constexpr uint32_t kStorm = 1u << 6;
constexpr uint32_t kHarshMask = kRainy | kSnowy | kStorm;
} // namespace weather_flag

enum class SpouseEmotion : uint8_t {
    Calm = 0,
    Affectionate = 1,
    Playful = 2,
    FiredUp = 3,
    Worried = 4,
    Grumpy = 5,
    Count = 6,
};

enum class SpousePersonality : uint8_t {
    Balanced = 0,   // Default town/merchant spouse
    Fierce = 1,     // Witch of Power: bold, thrives in fights, dislikes being benched
    Analytical = 2, // Witch of Wisdom: composed, observant, witty
    Nurturing = 3,  // Witch of Goodness: protective, warm, reacts strongly to injury
    Guarded = 4,    // Slow to warm up, deeply devoted once close
    Daemoness = 5,  // Witches: fearless, remorseless, merciless, jealous, devoted strictly to one
    Count = 6,
};

enum class MindEvent : uint8_t {
    Kiss = 0,
    Hug = 1,
    Summon = 2,
    FollowStart = 3,
    FollowStop = 4,
    CombatStart = 5,
    CombatOutnumbered = 6,
    CombatVictory = 7,
    PlayerLowHp = 8,
    SpouseLowHp = 9,
    CombatModeFight = 10,
    CombatModePassive = 11,
    WardrobeChange = 12,
    WardrobeHideSlot = 13,
    ShopVisit = 14,
    RideStart = 15,
    RideStop = 16,
    WeatherHarsh = 17,
    Nightfall = 18,
    ReunionLong = 19,
    WitchMagicCast = 20,
    ManualBanter = 21,
    Jealousy = 22,
};

enum class AutonomousDecisionKind : uint8_t {
    None = 0,
    CastProtectiveBlessing = 1,
    PressCombatAggro = 2,
    HoldBackCombat = 3,
    EquipCombatWeapon = 4,
    InitiateAffection = 5,
};

struct SpouseMindState {
    float warmth = 0.58f;       // [0..1] long-term emotional closeness
    float mood = 0.62f;         // [0..1] current emotional valence (low=grumpy, high=delighted)
    float tension = 0.0f;       // [0..1] combat adrenaline / danger stress
    float social_need = 0.18f;  // [0..1] grows slowly when unengaged or apart
    float jealousy = 0.0f;      // [0..1] spikes when player lingers near other female NPCs
    SpousePersonality personality = SpousePersonality::Balanced;
    bool personality_overridden = false;

    uint32_t battles_fought_together = 0;
    uint32_t kisses_recent = 0;
    uint32_t shop_visits_without_affection = 0;
    float away_seconds_accum = 0.0f;

    // Runtime-only tracking (not serialized to INI).
    uint64_t last_update_ms = 0;
    uint64_t last_kiss_ms = 0;
    uint64_t last_hug_ms = 0;
    uint64_t last_combat_ms = 0;
    uint64_t last_victory_ms = 0;
    uint64_t last_shop_ms = 0;
    uint64_t last_wardrobe_ms = 0;
    uint64_t last_weather_react_ms = 0;
    uint64_t last_night_react_ms = 0;
    uint64_t last_low_hp_react_ms = 0;
    uint64_t last_decision_ms = 0;
    uint64_t last_autonomous_affection_ms = 0;
    uint64_t last_near_player_ms = 0;
    uint64_t last_jealousy_react_ms = 0;
    float other_female_linger_sec = 0.0f;
    uint32_t peak_combat_enemies = 0;
    bool was_in_combat = false;
    bool last_weather_harsh = false;
    bool last_was_night = false;
    bool has_env_baseline = false;
};

struct SpouseExpressionPose {
    SpouseEmotion emotion = SpouseEmotion::Calm;
    float smile = 0.0f;          // [-1..+1]: + lifts lip corners & cheeks, - flattens/drops
    float brow_raise = 0.0f;     // [-1..+1]: + raises brows softly, - furrows brows
    float brow_worry = 0.0f;     // [0..1]: inner brow raise + outer drop for concern
    float eye_squint = 0.0f;     // [0..1]: lower eyelid lift (warm smile or sharp focus)
    float eye_soft = 0.0f;       // [0..1]: gentle upper eyelid soften (affectionate/calm)
    float head_tilt_rad = 0.0f;  // subtle warm head tilt toward partner (rad)
    float gaze_weight = 0.0f;    // [0..1]: subtle head gaze bias toward player
    float gaze_avert_rad = 0.0f; // subtle head yaw aversion when grumpy (rad)
};

struct MindSensorInput {
    uint64_t now_ms = 0;
    uint16_t spouse_char_idx = kInvalidIndex16;
    WitchSchool witch_school = WitchSchool::None;
    bool spouse_present = false;
    bool is_following = false;
    bool combat_passive = false;
    bool is_mounted = false;
    bool kiss_active = false;
    bool shop_open = false;
    float dist_to_player_m = 999.0f;
    uint32_t enemy_count = 0;
    float player_hp_ratio = -1.0f; // [0..1], < 0 if unavailable
    float spouse_hp_ratio = -1.0f; // [0..1], < 0 if unavailable
    uint32_t weather_mask = 0;
    bool weather_valid = false;
    int ingame_hour = -1; // [0..23], < 0 if unavailable

    // User config gates
    bool enable_mind = true;
    bool enable_autonomy = true;
    bool allow_autonomous_combat = true;
    bool allow_autonomous_affection = true;
    bool has_configured_weapon = false;
    bool weapon_already_equipped = false;
    uint32_t autonomy_cooldown_sec = 25u;
    bool enable_jealousy = false;
    bool other_female_near_player = false;
    uint32_t jealousy_cooldown_sec = 45u;
};

struct MindReactionSignal {
    bool triggered = false;
    MindEvent event = MindEvent::ManualBanter;
    SpouseEmotion emotion = SpouseEmotion::Calm;
    bool high_priority = false;
};

struct AutonomousDecision {
    AutonomousDecisionKind kind = AutonomousDecisionKind::None;
    SpouseEmotion emotion = SpouseEmotion::Calm;
    float score = 0.0f;
    const char* reason = "";
};

struct MindTickResult {
    SpouseEmotion emotion = SpouseEmotion::Calm;
    SpouseExpressionPose expression{};
    MindReactionSignal reaction{};
    AutonomousDecision decision{};
    bool state_valid = false;
};

const char* spouse_emotion_name(SpouseEmotion emo) noexcept;
bool parse_spouse_emotion_name(std::string_view name, SpouseEmotion& out_emo) noexcept;
const char* spouse_personality_name(SpousePersonality p) noexcept;
bool parse_spouse_personality_name(std::string_view name, SpousePersonality& out_p) noexcept;
SpousePersonality default_personality_for_school(WitchSchool school) noexcept;

SpouseEmotion classify_spouse_emotion(const SpouseMindState& st) noexcept;

SpouseExpressionPose compute_expression_pose(
    const SpouseMindState& st,
    float elapsed_sec,
    float dist_to_player_m,
    bool in_combat,
    float expression_intensity = 1.0f) noexcept;

class SpouseMindEngine {
public:
    void reset_runtime_session() noexcept;
    void clear_all() noexcept;

    bool load_from_ini_text(const std::string& text);
    std::string serialize_ini_text() const;

    bool load_file(const std::wstring& path);
    bool save_file_if_dirty(const std::wstring& path, uint64_t now_ms, bool force = false);

    SpouseMindState& get_or_create(uint16_t char_idx, WitchSchool school);
    const SpouseMindState* find(uint16_t char_idx) const noexcept;

    // Applies an explicit gameplay event (kiss, hug, wardrobe swap, shop visit, summon, etc.).
    SpouseEmotion record_event(
        uint16_t char_idx,
        WitchSchool school,
        MindEvent ev,
        uint64_t now_ms) noexcept;

    // Advances mood decay, detects live world/combat/HP/weather/night transitions,
    // computes facial expression pose, and evaluates the Utility AI decision loop.
    MindTickResult tick(const MindSensorInput& in) noexcept;

    // Stamps decision cooldowns ONLY after the caller confirms the chosen action actually executed.
    void commit_decision(uint16_t char_idx, AutonomousDecisionKind kind, uint64_t now_ms) noexcept;

    bool is_dirty() const noexcept { return dirty_; }
    size_t tracked_spouse_count() const noexcept { return states_.size(); }

private:
    static float clamp01(float v) noexcept;
    static void apply_decay(SpouseMindState& st, float dt_sec, bool spouse_near, bool in_combat, bool is_following) noexcept;
    static AutonomousDecision evaluate_utility_ai(
        const SpouseMindState& st,
        SpouseEmotion emo,
        const MindSensorInput& in) noexcept;

    std::unordered_map<uint16_t, SpouseMindState> states_;
    bool dirty_ = false;
    uint64_t last_save_ms_ = 0;
};

struct WitchSpellContext {
    SpousePersonality personality = SpousePersonality::Balanced;
    SpouseEmotion emotion = SpouseEmotion::Calm;
    uint32_t enemy_count = 0;
    float player_hp_ratio = -1.0f;
    float spouse_hp_ratio = -1.0f;
    bool has_single_target = false;
    bool has_aoe = false;
    bool has_heal = false;
    bool has_buff = false;
    bool allow_offense = true;
    bool allow_player_blessing = true;
    bool heal_ready = true;
    bool buff_needed = false;
    bool prefer_support = false;
};

struct WitchSpellChoice {
    WitchSpellKind kind = WitchSpellKind::None;
    bool also_heal_spouse = false;
    const char* reason = "";
};

WitchSpellChoice select_witch_combat_spell(const WitchSpellContext& ctx) noexcept;

inline bool should_suppress_civilian_combat_panic(bool is_civilian_job, bool has_custom_weapon) noexcept {
    return is_civilian_job && !has_custom_weapon;
}

inline bool is_fear_or_runaway_detect_reaction(uint8_t reaction_enum) noexcept {
    switch (reaction_enum) {
        case 0x01u:
        case 0x03u:
        case 0x17u:
        case 0x18u:
        case 0x2Au:
        case 0x2Bu:
            return true;
        default:
            return false;
    }
}

inline bool is_hostile_combat_detect_reaction(uint8_t reaction_enum) noexcept {
    switch (reaction_enum) {
        case 0x00u:
        case 0x1Fu:
        case 0x20u:
        case 0x21u:
        case 0x2Fu:
        case 0x36u:
        case 0x37u:
        case 0x38u:
        case 0x39u:
        case 0x3Au:
            return true;
        default:
            return false;
    }
}

inline bool detect_reaction_entry_has_range(float r00, float r0c, float r10, float r20) noexcept {
    return (r00 > 0.0f) || (r0c > 0.0f) || (r10 > 0.0f) || (r20 > 0.0f);
}

inline uint32_t score_calm_detect_reaction_candidate(uint16_t key, bool has_fear, uint32_t active_reactions) noexcept {
    if (key == kInvalidIndex16 || has_fear) {
        return 0u;
    }
    const uint32_t penalty = (active_reactions < 900u) ? active_reactions : 900u;
    return 1000u - penalty;
}

inline bool is_valid_hostile_combat_actor_type(uint8_t actor_type) noexcept {
    return (actor_type > 1u) && (actor_type != 7u);
}

inline bool is_valid_faction_id(uint16_t faction_id) noexcept {
    return (faction_id != 0u) && (faction_id != kInvalidIndex16);
}

inline uint16_t resolve_effective_faction_id(uint16_t live_faction, uint16_t static_faction) noexcept {
    if (is_valid_faction_id(live_faction)) {
        return live_faction;
    }
    if (is_valid_faction_id(static_faction)) {
        return static_faction;
    }
    return kInvalidIndex16;
}

inline bool is_ally_faction_match(
    uint16_t player_live_faction,
    uint16_t player_static_faction,
    uint16_t cand_live_faction,
    uint16_t cand_static_faction) noexcept {
    const uint16_t player_fac = resolve_effective_faction_id(player_live_faction, player_static_faction);
    const uint16_t cand_fac = resolve_effective_faction_id(cand_live_faction, cand_static_faction);
    return is_valid_faction_id(player_fac) && is_valid_faction_id(cand_fac) && (cand_fac == player_fac);
}

struct AllyTargetCheck {
    bool is_player_party_member = false;
    bool has_player_ally_buff = false;
    bool shares_player_faction = false;
    bool is_marriageable_npc = false;
    bool is_engine_ally = false;
};

inline bool is_protected_ally_actor(const AllyTargetCheck& in) noexcept {
    return in.is_player_party_member ||
           in.has_player_ally_buff ||
           in.shares_player_faction ||
           in.is_marriageable_npc ||
           in.is_engine_ally;
}

struct HostileTargetCheck {
    uint8_t actor_type = 0;
    bool is_dead = false;
    bool is_protected_ally = false;
    bool has_direct_aggro_on_pair = false;
    bool is_engine_enemy = false;
    float distance_meters = 999.0f;
    bool target_damaged = false;
    bool combat_already_active = false;
};

inline bool should_accept_hostile_combat_target(const HostileTargetCheck& in) noexcept {
    if (in.is_dead || !is_valid_hostile_combat_actor_type(in.actor_type) || in.is_protected_ally) {
        return false;
    }
    if (in.has_direct_aggro_on_pair) {
        return true;
    }
    if (!in.is_engine_enemy) {
        return false;
    }
    if (in.distance_meters >= 0.0f && in.distance_meters <= 22.0f) {
        return true;
    }
    if (in.distance_meters >= 0.0f && in.distance_meters <= 28.0f &&
        (in.target_damaged || in.combat_already_active)) {
        return true;
    }
    return false;
}

} // namespace nax::sj
