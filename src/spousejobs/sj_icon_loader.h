#pragma once

#include "sj_wardrobe.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace nax::sj {

struct PamtIconEntry {
    uint32_t paz_offset = 0;
    uint32_t size = 0;
    uint16_t paz_id = 0;
};

// Pure BC1 (DXT1) and BC3 (DXT5) DDS decoder returning BGRA32 pixels (top-down).
bool decode_dds_dxt_to_bgra(
    const uint8_t* data,
    size_t size,
    int& out_width,
    int& out_height,
    std::vector<uint8_t>& out_bgra);

// Box-downsamples top-down BGRA32 into premultiplied BGRA32 (ready for Win32 AlphaBlend).
bool downsample_bgra_premul(
    const uint8_t* src_bgra,
    int src_w,
    int src_h,
    int dst_size,
    std::vector<uint8_t>& out_bgra);

// Read-only loader for Crimson Desert's 0012/0.pamt UI icon archive (uncompressed DXT1/DXT5 DDS icons).
class WardrobeIconArchive {
public:
    WardrobeIconArchive() = default;

    // Opens <game_root>\0012\0.pamt read-only and indexes UI equipment and barber icons.
    bool open_from_game_root(const std::wstring& game_root);
    bool is_open() const noexcept { return !entries_.empty(); }
    size_t indexed_icon_count() const noexcept { return entries_.size(); }

    // Resolves the best matching icon key in 0012 for a PartPrefab (exact/normalized prefab or barber icon if present,
    // otherwise the verified Crimson Desert category icon for that slot).
    bool resolve_icon_for_part(
        std::string_view part_name,
        WardrobeSlot slot,
        std::string& out_icon_key,
        bool& out_is_exact) const;

    // Returns true when this exact lowercase icon stem exists in 0012/0.pamt.
    bool has_icon_key(std::string_view icon_key) const;

    // Returns true when this PartPrefab has a dedicated preview icon in 0012 (not the generic slot fallback).
    bool has_exact_icon_for_part(std::string_view part_name, WardrobeSlot slot) const;

    // Resolves the verified Crimson Desert category icon key for a slot.
    bool resolve_slot_category_icon(WardrobeSlot slot, std::string& out_icon_key) const;

    // Reads and decodes the requested icon key into premultiplied BGRA32 (target_size x target_size).
    bool decode_icon_bgra32(std::string_view icon_key, int target_size, std::vector<uint8_t>& out_bgra) const;

    // Adds a single icon key to the in-memory index (used internally by open_from_game_root and by unit tests).
    void index_icon_entry(std::string_view icon_key, PamtIconEntry entry);

private:
    std::wstring group_dir_;
    std::unordered_map<std::string, PamtIconEntry> entries_;
    std::unordered_map<std::string, std::string> norm_entries_;
    std::unordered_map<std::string, std::string> rig_slot_id_entries_;
};

} // namespace nax::sj
