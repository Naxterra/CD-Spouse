#pragma once

#include "sj_aura.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace nax::sj {

enum class SpouseCombatMode : uint8_t {
    Fight = 0,
    Passive = 1,
};

// Normalized lowercase language code: built-in "en" (English), "de" (Deutsch), or any external
// NaxSpouseJobs_lang\<code>.ini file stem (such as "zh-cn", "pt-br", "ja", "ko", "tr").
bool is_valid_language_code(const std::string& code) noexcept;
std::string normalize_language_code(const std::string& raw);
std::wstring language_code_display_label(const std::string& code);

enum class WitchSchoolOverride : uint8_t {
    Auto = 0,
    Power = 1,
    Wisdom = 2,
    Goodness = 3,
    Modesty = 4,
};

enum class WitchVoiceProfile : uint8_t {
    Auto = 0,
    Witch = 1,
    Areciel = 2,
    Elowen = 3,
    Bari = 4,
    Lyseleah = 5,
};

const char* witch_school_override_name(WitchSchoolOverride s) noexcept;
const wchar_t* witch_school_override_label(WitchSchoolOverride s) noexcept;
const char* witch_voice_profile_name(WitchVoiceProfile p) noexcept;
const wchar_t* witch_voice_profile_label(WitchVoiceProfile p) noexcept;

struct SpouseJobsConfig {
    bool enabled = true;
    bool preserve_witches = true;
    bool preserve_all_job_npcs = true;
    bool live_dynamic_guard = true;
    bool audio_feedback = true;
    std::string language_code = "en";
    uint32_t ui_scale_percent = 0u; // 0 = Auto (scales for 1440p/4K/DLDSR), 75..200 = manual %
    bool enable_romance_interactions = true;
    bool enable_companion_orders = true;
    bool fix_npc_pronouns = true;
    bool auto_follow_on_summon = true;
    bool enable_affection_buff = true;
    uint32_t affection_buff_skill_key = 10030u;
    uint32_t affection_buff_cooldown_seconds = 5u;
    bool enable_real_lip_kiss = true;
    bool relabel_cheek_kiss_prompt = true;
    uint32_t kiss_duration_seconds = 5u;
    uint32_t kiss_head_tilt_degrees = 13u;
    std::string extra_spouse_interactions;
    bool enable_banter = true;
    bool enable_native_voice_barks = true;
    bool enable_custom_banter = true;
    bool enable_custom_voice_packs = true;
    WitchVoiceProfile witch_voice_profile = WitchVoiceProfile::Auto;
    uint32_t custom_voice_volume_percent = 90u;
    uint32_t banter_cooldown_seconds = 25u;
    uint32_t idle_banter_interval_seconds = 90u;
    uint32_t banter_subtitle_duration_seconds = 6u;
    uint32_t banter_subtitle_opacity = 225u;
    uint32_t banter_subtitle_bottom_offset_px = 110u;

    // v1.5.0 Combat & Weapon Equip
    bool enable_spouse_combat = true;
    SpouseCombatMode spouse_combat_mode = SpouseCombatMode::Fight;
    bool auto_equip_weapon = true;
    uint32_t spouse_weapon_item_key = 0u;
    uint32_t spouse_offhand_item_key = 0u;
    uint32_t spouse_armor_item_key = 0u;
    uint32_t spouse_accessory_item_key = 0u;
    bool sync_player_aggro_in_fight_mode = true;

    // v1.7.0 Witch Spouse Elemental Combat Magic
    bool enable_witch_combat_magic = true;
    WitchSchoolOverride witch_school_override = WitchSchoolOverride::Auto;
    bool witch_magic_blessing_player = true;
    bool witch_ambient_aura_idle = false;   // Legacy toggle synced with aura_mode (kept for INI compatibility)
    uint32_t witch_ambient_aura_key = 0u;   // Legacy EffectInfo key override (preserved cleanly on load; never overwrites 3-layer keys)
    uint32_t witch_ambient_aura_scale = 25u; // Legacy scale (%) kept for INI compatibility

    // v2.4.0 Per-Element 3-Layer Native Visual Aura System
    AuraMode aura_mode = AuraMode::CombatOnly;
    uint32_t aura_scale_percent = 100u;     // 25..200 (%): global scale multiplier across all 3 aura layers
    uint32_t aura_hand_pulse_ms = 900u;     // 350..3000 (ms): rate limit for optional LeftHand/RightHand one-shot accents
    std::array<AuraSchoolProfile, kAuraSchoolCount> aura_profiles = default_aura_profiles();
    std::vector<uint32_t> aura_blacklisted_keys{};
    uint32_t witch_magic_cooldown_seconds = 5u;
    uint32_t witch_divine_power_percent = 160u; // 100..250: scales Witch spell power, cast speed, AoE, and bonus pulses
    uint32_t witch_power_spell_key = 0u;    // 0 = auto-discover Fire spell from SkillInfo
    uint32_t witch_wisdom_spell_key = 0u;   // 0 = auto-discover Frost/Lightning spell from SkillInfo
    uint32_t witch_goodness_spell_key = 0u; // 0 = auto-discover Wind/Support spell from SkillInfo
    uint32_t witch_modesty_spell_key = 0u;  // 0 = auto-discover Abyss/Shadow spell from SkillInfo

    // v1.5.0 Riding Together (Horse & Wyvern)
    bool enable_ride_together = true;
    bool auto_ride_with_player = true;

    // v1.6.0 Spouse Wardrobe & Outfit Customization
    bool enable_spouse_wardrobe = true;
    bool auto_apply_saved_outfit = true;

    // v1.13.0 Companion Mind (Emotions, Procedural Expressions, Context Reactions, Autonomous Utility AI)
    bool enable_companion_mind = true;
    bool enable_mind_expressions = true;
    bool enable_mind_reactions = true;
    bool enable_mind_autonomy = true;
    bool mind_allow_autonomous_combat = true;
    bool mind_allow_autonomous_affection = true;
    uint32_t mind_autonomy_cooldown_seconds = 25u;
    uint32_t mind_expression_intensity_percent = 100u;
    bool enable_witch_jealousy = true;
    uint32_t witch_jealousy_radius_m = 4u;
    uint32_t witch_jealousy_cooldown_seconds = 45u;
    bool enable_kiss_whispers = true;

    // Unified Dark-Mode Hub Menu hotkey (Ctrl+F2 by default, disjoint from all sibling mods).
    uint32_t hotkey_menu = 0x00010071u;     // Ctrl+F2 (kModCtrl | VK_F2)
    uint32_t hotkey_toggle = 0;             // None by default (no collision with sibling plugins)
    uint32_t hotkey_dump = 0;               // None by default
    uint32_t hotkey_summon = 0;             // None by default (no collision with sibling plugins)
    uint32_t hotkey_toggle_follow = 0;      // None by default (toggles native Party Follow & Combat companion mode)
    uint32_t hotkey_banter = 0;             // None by default (triggers on-demand spouse banter)
    uint32_t hotkey_toggle_combat_mode = 0; // None by default (toggles Fight Together / Stay Out of Fights)
    uint32_t hotkey_equip_weapon = 0;       // None by default (equips configured SpouseWeaponItemKey onto spouse)
    uint32_t hotkey_toggle_ride = 0;        // None by default (mounts/dismounts spouse on player's Horse or Wyvern)
    uint32_t hotkey_wardrobe = 0;           // None by default (opens Dark-Mode Spouse Wardrobe outfit overlay)
    uint32_t hotkey_open_shop = 0;          // None by default (opens married Witch/Merchant spouse's Workshop/Shop UI)
    uint32_t hotkey_kiss = 0;               // None by default (initiates real lip-to-lip kiss with nearby spouse)
};

enum class ConfigLoadStatus {
    Loaded,
    Created,
    FailedToWriteDefault,
};

constexpr int kHubHotkeySlotCount = 12;

SpouseJobsConfig default_config() noexcept;
SpouseJobsConfig clamp_config(SpouseJobsConfig cfg) noexcept;
SpouseJobsConfig parse_config_text(const std::string& text);
std::string serialize_config(const SpouseJobsConfig& cfg);

bool apply_hub_toggle_field(SpouseJobsConfig& cfg, int toggle_id) noexcept;
bool apply_hub_step_field(SpouseJobsConfig& cfg, int stepper_id, int delta) noexcept;
bool assign_hub_hotkey_slot(SpouseJobsConfig& cfg, int slot, uint32_t chord) noexcept;

ConfigLoadStatus load_or_create_config_file(const std::wstring& path, SpouseJobsConfig& out_cfg);
bool reload_config_file(const std::wstring& path, SpouseJobsConfig& out_cfg);
bool save_config_file(const std::wstring& path, const SpouseJobsConfig& cfg);

uint32_t parse_hotkey_value(const std::string& raw, uint32_t fallback) noexcept;
std::string hotkey_name(uint32_t vk);
bool is_supported_hotkey(uint32_t vk) noexcept;

} // namespace nax::sj
