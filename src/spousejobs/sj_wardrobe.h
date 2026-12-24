#pragma once

#include "sj_model.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace nax::sj {

enum class WardrobeSlot : uint8_t {
    UpperBody = 0,
    LowerBody = 1,
    Gloves = 2,
    Boots = 3,
    Helm = 4,
    Cloak = 5,
    Jacket = 6,
    Vest = 7,
    Shoulder = 8,
    Belt = 9,
    Mask = 10,
    Accessory = 11,
    Earring = 12,
    Underwear = 13,
    Hair = 14,
    Count = 15,
};

constexpr size_t kWardrobeSlotCount = static_cast<size_t>(WardrobeSlot::Count);

enum class WardrobeSlotMode : uint8_t {
    Vanilla = 0,
    Hidden = 1,
    Custom = 2,
};

struct WardrobeSlotChoice {
    WardrobeSlotMode mode = WardrobeSlotMode::Vanilla;
    std::string part_name; // non-empty only when mode == Custom
};

struct SpouseOutfitPreset {
    std::array<WardrobeSlotChoice, kWardrobeSlotCount> slots{};

    bool has_any_override() const noexcept {
        for (const auto& s : slots) {
            if (s.mode != WardrobeSlotMode::Vanilla) {
                return true;
            }
        }
        return false;
    }

    void reset_all() noexcept {
        for (auto& s : slots) {
            s.mode = WardrobeSlotMode::Vanilla;
            s.part_name.clear();
        }
    }
};

constexpr size_t kMaxPartEngineSlots = 16;

struct WardrobePartItem {
    std::string name;         // Exact engine PartPrefab key (e.g. "cd_phw_00_ub_0002")
    std::string label;        // Readable display label (real localized ItemInfo name when linked)
    std::string icon_key;     // Lowercase 0012/0.pamt DDS icon stem from ItemInfo (empty if unlinked)
    WardrobeSlot slot = WardrobeSlot::UpperBody;
    NpcGender gender = NpcGender::Unknown;
    void* engine_pa_str = nullptr; // Engine-owned PAString* from AppearanceTableLoader::_partPrefabMap
    std::array<uint32_t, kMaxPartEngineSlots> engine_slot_ids{};
    uint8_t engine_slot_id_count = 0;

    bool uses_engine_slot_id(uint32_t sid) const noexcept {
        if (sid == 0xFFFFFFFFu) {
            return false;
        }
        for (uint8_t i = 0; i < engine_slot_id_count && i < kMaxPartEngineSlots; ++i) {
            if (engine_slot_ids[i] == sid) {
                return true;
            }
        }
        return false;
    }
};

struct WardrobeOutfitStore {
    std::unordered_map<uint16_t, SpouseOutfitPreset> by_char_idx;
    SpouseOutfitPreset default_preset{};

    const SpouseOutfitPreset* find_for_spouse(uint16_t char_idx) const noexcept;
    SpouseOutfitPreset& get_or_create_for_spouse(uint16_t char_idx);
    void set_slot_choice(uint16_t char_idx, WardrobeSlot slot, const WardrobeSlotChoice& choice);
    void reset_spouse(uint16_t char_idx);
    bool preset_differs_from_default(const SpouseOutfitPreset& preset) const noexcept;
};

const char* wardrobe_slot_key(WardrobeSlot slot) noexcept;
const char* wardrobe_slot_display_name(WardrobeSlot slot) noexcept;
bool parse_wardrobe_slot_key(std::string_view raw, WardrobeSlot& out_slot) noexcept;

// Classifies a Crimson Desert PartPrefab name into a wearable outfit slot and character gender.
// Excludes monster parts, children, nude base meshes, face/head bases, teeth, and weapons.
bool classify_part_prefab_name(
    std::string_view part_name,
    WardrobeSlot& out_slot,
    NpcGender& out_gender) noexcept;

// Formats a concise, user-friendly label for a classified PartPrefab name without raw internal codes.
std::string format_part_prefab_label(std::string_view part_name, WardrobeSlot slot);

// Optional companion integration with Nax-SpouseBeauty: when 0009\nax_beauty_state.json contains
// custom Nax-SpouseBeauty outfit prefabs, Wardrobe labels for those 10 slots show friendly [Beauty] names.
void set_spouse_beauty_outfits_detected(bool detected) noexcept;
bool is_spouse_beauty_outfits_detected() noexcept;
bool detect_spouse_beauty_outfits(const std::wstring& game_root);

// Natural comparator for PartPrefab labels so "#2" sorts before "#10" and "#26".
bool natural_less_part_label(std::string_view a, std::string_view b) noexcept;

// Parses and serializes NaxSpouseOutfits.ini with [CharIdx_<idx>] and [Default] sections.
WardrobeOutfitStore parse_wardrobe_outfits_text(const std::string& text);
std::string serialize_wardrobe_outfits(const WardrobeOutfitStore& store);

bool load_wardrobe_outfits_file(const std::wstring& path, WardrobeOutfitStore& out_store);
bool save_wardrobe_outfits_file(const std::wstring& path, const WardrobeOutfitStore& store);

} // namespace nax::sj
