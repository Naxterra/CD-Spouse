#pragma once

#include "sj_config.h"
#include "sj_model.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace nax::sj {

enum class LoadoutSlot : uint8_t {
    Focus = 0,     // Staff / Focus (Weapon)
    Relic = 1,     // Grimoire / Relic (Offhand)
    Vestment = 2,  // Enchanted Vestment (Armor - pure stat/ward, never alters Wardrobe visuals)
    Talisman = 3,  // Talisman / Ring (Accessory)
};
constexpr size_t kLoadoutSlotCount = 4u;

enum class LoadoutWardKind : uint8_t {
    None = 0,
    FrostWard = 1, // Active_IceShield
    StormAura = 2, // Passive_Aura_ElectricityArea
    FlameWard = 3, // Passive_Effect_Burn
    VoidWard = 4,  // Passive_Effect_VoidKnight_Effect
};

struct CompanionLoadoutItem {
    uint32_t item_id = 0; // Persisted in SpouseWeaponItemKey / Offhand / Armor / Accessory
    LoadoutSlot slot = LoadoutSlot::Focus;
    const char* name = "";
    const char* short_stats = "";
    const char* icon_key = ""; // Verified lowercase DDS stem in 0012/0.pamt
    LoadoutWardKind ward_kind = LoadoutWardKind::None;
    uint16_t spell_power_bonus_pct = 0;
    uint16_t cast_speed_bonus_pct = 0;
    uint16_t support_bonus_pct = 0;
    uint16_t defense_bonus_pct = 0;
    uint8_t bonus_aoe_targets = 0;
    bool party_rush_aura = false;
    bool regen_aura = false;
};

struct CompanionLoadoutStats {
    WitchSchool native_school = WitchSchool::None; // Always preserved; Loadout never alters a Witch's spellset
    LoadoutWardKind active_ward = LoadoutWardKind::None;
    uint32_t spell_power_pct = 100u;     // 100..250
    uint32_t cast_speed_pct = 100u;      // 100..220
    uint32_t support_power_pct = 100u;   // 100..220
    uint32_t defense_pct = 100u;         // 100..220
    uint8_t max_aoe_targets = 4u;        // 4..8
    uint8_t bonus_elemental_pulses = 0u; // 0, 1 (>=135% spell power), or 2 (>=175% spell power)
    uint32_t effective_cooldown_ms = 8000u;
    uint32_t heal_threshold_pct = 72u;   // 72% base, up to 84% with high support / regen aura
    float vfx_impact_scale_mult = 1.0f;  // 1.00..1.25
    bool has_party_rush_aura = false;
    bool has_regen_aura = false;
    std::array<uint32_t, kLoadoutSlotCount> equipped_ids{};
};

const char* loadout_slot_name(LoadoutSlot slot) noexcept;
const char* loadout_ward_name(LoadoutWardKind ward) noexcept;

const CompanionLoadoutItem* all_loadout_items(size_t& out_count) noexcept;
const CompanionLoadoutItem* find_loadout_item(uint32_t item_id) noexcept;
const CompanionLoadoutItem* find_loadout_item_for_slot(LoadoutSlot slot, uint32_t item_id) noexcept;

uint32_t get_config_loadout_id(const SpouseJobsConfig& cfg, LoadoutSlot slot) noexcept;
void set_config_loadout_id(SpouseJobsConfig& cfg, LoadoutSlot slot, uint32_t item_id) noexcept;

CompanionLoadoutStats compute_companion_loadout_stats(
    const SpouseJobsConfig& cfg,
    WitchSchool native_school) noexcept;

uint32_t scale_witch_prepare_ms(uint32_t base_prepare_ms, uint32_t cast_speed_pct) noexcept;

} // namespace nax::sj
