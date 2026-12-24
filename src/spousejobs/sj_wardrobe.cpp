#include "sj_wardrobe.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace nax::sj {

namespace {

std::string trim(std::string s) {
    auto not_space = [](unsigned char c) { return !std::isspace(c); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), not_space));
    s.erase(std::find_if(s.rbegin(), s.rend(), not_space).base(), s.end());
    return s;
}

std::string to_lower_copy(std::string_view sv) {
    std::string out(sv.size(), '\0');
    for (size_t i = 0; i < sv.size(); ++i) {
        out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(sv[i])));
    }
    return out;
}

std::string strip_utf8_bom(std::string s) {
    if (s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB &&
        static_cast<unsigned char>(s[2]) == 0xBF) {
        s.erase(0, 3);
    }
    return s;
}

bool contains_ci(const std::string& hay_lower, std::string_view needle_lower) noexcept {
    return hay_lower.find(needle_lower) != std::string::npos;
}

bool has_token(const std::string& hay_lower, std::string_view tok) noexcept {
    size_t pos = 0;
    while ((pos = hay_lower.find(tok, pos)) != std::string::npos) {
        const bool left_ok = (pos == 0) || (hay_lower[pos - 1] == '_') || (hay_lower[pos - 1] == '/');
        const size_t end = pos + tok.size();
        const bool right_ok = (end == hay_lower.size()) || (hay_lower[end] == '_') || (hay_lower[end] == '.');
        if (left_ok && right_ok) {
            return true;
        }
        pos += 1;
    }
    return false;
}

bool is_safe_part_name(std::string_view name) noexcept {
    if (name.empty() || name.size() > 128) {
        return false;
    }
    for (unsigned char c : name) {
        if (c < 0x21 || c > 0x7E || c == '=' || c == ';' || c == '#' || c == '[' || c == ']') {
            return false;
        }
    }
    return true;
}

bool write_file_atomic(const std::wstring& path, const std::string& content) {
    const std::wstring tmp_path = path + L".tmp";
    {
        std::ofstream out(tmp_path.c_str(), std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return false;
        }
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
        if (!out.good()) {
            out.close();
            DeleteFileW(tmp_path.c_str());
            return false;
        }
    }
    if (!MoveFileExW(tmp_path.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp_path.c_str());
        return false;
    }
    return true;
}

std::atomic<bool> g_spouse_beauty_outfits_detected{false};

std::string lookup_spouse_beauty_label(std::string_view low) {
    if (low == "cd_phw_00_ub_00_0204_u") return "Crimson Corset Dress [Beauty]";
    if (low == "cd_phw_00_ub_00_0180_u") return "Obsidian Corset Dress [Beauty]";
    if (low == "cd_phw_00_ub_00_0205_u") return "Crimson Shadow Sorceress [Beauty]";
    if (low == "cd_phw_00_ub_00_0170_u") return "Obsidian Battlemage [Beauty]";
    if (low == "cd_phw_00_ub_00_0184_u") return "Obsidian Two-Piece [Beauty]";
    if (low == "cd_phw_00_ub_00_0191_u") return "Crimson Two-Piece [Beauty]";
    if (low == "cd_phw_00_ub_00_0161") return "Obsidian Armored Witch [Beauty]";
    if (low == "cd_phw_00_ub_00_0162") return "Crimson Armored Witch [Beauty]";
    if (low == "cd_phw_00_foot_00_0181") return "Stiletto Boots Gold [Beauty]";
    if (low == "cd_phw_00_foot_00_0182") return "Stiletto Boots Obsidian [Beauty]";
    return {};
}

} // namespace

void set_spouse_beauty_outfits_detected(bool detected) noexcept {
    g_spouse_beauty_outfits_detected.store(detected, std::memory_order_relaxed);
}

bool is_spouse_beauty_outfits_detected() noexcept {
    return g_spouse_beauty_outfits_detected.load(std::memory_order_relaxed);
}

bool detect_spouse_beauty_outfits(const std::wstring& game_root) {
    bool found = false;
    if (!game_root.empty()) {
        std::wstring state_path = game_root;
        if (state_path.back() != L'\\' && state_path.back() != L'/') {
            state_path.push_back(L'\\');
        }
        state_path += L"0009\\nax_beauty_state.json";
        std::ifstream in(state_path.c_str(), std::ios::binary);
        if (in.is_open()) {
            std::string buf((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            const std::string low = to_lower_copy(buf);
            found = (low.find("cd_phw_00_ub_00_0184_u.prefab") != std::string::npos) ||
                    (low.find("cd_phw_00_ub_00_0204_u.prefab") != std::string::npos) ||
                    (low.find("cd_phw_00_ub_00_0170_u.prefab") != std::string::npos);
        }
    }
    set_spouse_beauty_outfits_detected(found);
    return found;
}

const char* wardrobe_slot_key(WardrobeSlot slot) noexcept {
    switch (slot) {
        case WardrobeSlot::UpperBody: return "UpperBody";
        case WardrobeSlot::LowerBody: return "LowerBody";
        case WardrobeSlot::Gloves: return "Gloves";
        case WardrobeSlot::Boots: return "Boots";
        case WardrobeSlot::Helm: return "Helm";
        case WardrobeSlot::Cloak: return "Cloak";
        case WardrobeSlot::Jacket: return "Jacket";
        case WardrobeSlot::Vest: return "Vest";
        case WardrobeSlot::Shoulder: return "Shoulder";
        case WardrobeSlot::Belt: return "Belt";
        case WardrobeSlot::Mask: return "Mask";
        case WardrobeSlot::Accessory: return "Accessory";
        case WardrobeSlot::Earring: return "Earring";
        case WardrobeSlot::Underwear: return "Underwear";
        case WardrobeSlot::Hair: return "Hair";
        case WardrobeSlot::Count: break;
    }
    return "UpperBody";
}

const char* wardrobe_slot_display_name(WardrobeSlot slot) noexcept {
    switch (slot) {
        case WardrobeSlot::UpperBody: return "Upper Body";
        case WardrobeSlot::LowerBody: return "Lower Body";
        case WardrobeSlot::Gloves: return "Gloves";
        case WardrobeSlot::Boots: return "Boots";
        case WardrobeSlot::Helm: return "Headwear";
        case WardrobeSlot::Cloak: return "Cloak";
        case WardrobeSlot::Jacket: return "Jacket";
        case WardrobeSlot::Vest: return "Vest";
        case WardrobeSlot::Shoulder: return "Shoulders";
        case WardrobeSlot::Belt: return "Belt";
        case WardrobeSlot::Mask: return "Mask";
        case WardrobeSlot::Accessory: return "Accessory";
        case WardrobeSlot::Earring: return "Earrings";
        case WardrobeSlot::Underwear: return "Underwear";
        case WardrobeSlot::Hair: return "Hairstyle";
        case WardrobeSlot::Count: break;
    }
    return "Upper Body";
}

bool parse_wardrobe_slot_key(std::string_view raw, WardrobeSlot& out_slot) noexcept {
    const std::string key = to_lower_copy(raw);
    for (size_t i = 0; i < kWardrobeSlotCount; ++i) {
        const auto s = static_cast<WardrobeSlot>(i);
        if (key == to_lower_copy(wardrobe_slot_key(s))) {
            out_slot = s;
            return true;
        }
    }
    if (key == "ub" || key == "top" || key == "chest" || key == "armor") {
        out_slot = WardrobeSlot::UpperBody;
        return true;
    }
    if (key == "lb" || key == "legs" || key == "pants") {
        out_slot = WardrobeSlot::LowerBody;
        return true;
    }
    if (key == "hand" || key == "hands") {
        out_slot = WardrobeSlot::Gloves;
        return true;
    }
    if (key == "foot" || key == "feet" || key == "shoes") {
        out_slot = WardrobeSlot::Boots;
        return true;
    }
    if (key == "hel" || key == "helmet" || key == "hat" || key == "headwear") {
        out_slot = WardrobeSlot::Helm;
        return true;
    }
    if (key == "sho" || key == "shoulders") {
        out_slot = WardrobeSlot::Shoulder;
        return true;
    }
    if (key == "acc") {
        out_slot = WardrobeSlot::Accessory;
        return true;
    }
    if (key == "earrings") {
        out_slot = WardrobeSlot::Earring;
        return true;
    }
    if (key == "uw") {
        out_slot = WardrobeSlot::Underwear;
        return true;
    }
    if (key == "hairstyle") {
        out_slot = WardrobeSlot::Hair;
        return true;
    }
    return false;
}

bool classify_part_prefab_name(
    std::string_view part_name,
    WardrobeSlot& out_slot,
    NpcGender& out_gender) noexcept {
    if (!is_safe_part_name(part_name)) {
        return false;
    }

    const std::string low = to_lower_copy(part_name);

    // Exclude monsters, props, children, nude body bases, head/face bases, teeth, and weapons.
    if (contains_ci(low, "cd_m00") || contains_ci(low, "_mon_") ||
        contains_ci(low, "_child_") || contains_ci(low, "_girl_") || contains_ci(low, "_boy_") ||
        contains_ci(low, "_40_6001") || contains_ci(low, "_nude_") || contains_ci(low, "_tooth_") ||
        contains_ci(low, "_beard_") || contains_ci(low, "_fuzz_") || contains_ci(low, "_weapon") ||
        contains_ci(low, "_sword_") || contains_ci(low, "_shield_") || contains_ci(low, "_bow_") ||
        contains_ci(low, "_spear_") || contains_ci(low, "_dagger_") || contains_ci(low, "_axe_") ||
        contains_ci(low, "_mace_") || contains_ci(low, "_staff_") || contains_ci(low, "_pistol_") ||
        contains_ci(low, "_musket_") || contains_ci(low, "_gauntlet_") || contains_ci(low, "_rope_") ||
        contains_ci(low, "_dummy") || contains_ci(low, "_test")) {
        return false;
    }

    // Determine gender from Pearl Abyss human character rig tokens.
    NpcGender gender = NpcGender::Unknown;
    if (has_token(low, "phw") || has_token(low, "nhw") || has_token(low, "pgw")) {
        gender = NpcGender::Female;
    } else if (has_token(low, "phm") || has_token(low, "nhm") || has_token(low, "pgm")) {
        gender = NpcGender::Male;
    } else {
        return false;
    }

    // Exclude base face/head meshes that are not hair or helmets.
    if ((has_token(low, "head") || contains_ci(low, "_head_sub_")) && !has_token(low, "hair")) {
        return false;
    }

    // Match canonical slot tokens in priority order (handles compound names like vest_belt and hair_acc cleanly).
    WardrobeSlot slot = WardrobeSlot::Count;
    if (has_token(low, "hair")) {
        slot = WardrobeSlot::Hair;
    } else if (has_token(low, "ub") || has_token(low, "upperbody")) {
        slot = WardrobeSlot::UpperBody;
    } else if (has_token(low, "lb") || has_token(low, "lowerbody")) {
        slot = WardrobeSlot::LowerBody;
    } else if (has_token(low, "hand") || has_token(low, "glove") || has_token(low, "gloves")) {
        slot = WardrobeSlot::Gloves;
    } else if (has_token(low, "foot") || has_token(low, "boot") || has_token(low, "boots") || has_token(low, "shoe") || has_token(low, "shoes")) {
        slot = WardrobeSlot::Boots;
    } else if (has_token(low, "hel") || has_token(low, "helm") || has_token(low, "helmet") || has_token(low, "hat")) {
        slot = WardrobeSlot::Helm;
    } else if (has_token(low, "cloak") || has_token(low, "cape")) {
        slot = WardrobeSlot::Cloak;
    } else if (has_token(low, "jacket") || has_token(low, "coat")) {
        slot = WardrobeSlot::Jacket;
    } else if (has_token(low, "vest")) {
        slot = WardrobeSlot::Vest;
    } else if (has_token(low, "sho") || has_token(low, "shoulder")) {
        slot = WardrobeSlot::Shoulder;
    } else if (has_token(low, "belt")) {
        slot = WardrobeSlot::Belt;
    } else if (has_token(low, "mask")) {
        slot = WardrobeSlot::Mask;
    } else if (has_token(low, "earring") || has_token(low, "earrings")) {
        slot = WardrobeSlot::Earring;
    } else if (has_token(low, "uw") || has_token(low, "underwear")) {
        slot = WardrobeSlot::Underwear;
    } else if (has_token(low, "acc")) {
        slot = WardrobeSlot::Accessory;
    } else {
        return false;
    }

    out_slot = slot;
    out_gender = gender;
    return true;
}

std::string format_part_prefab_label(std::string_view part_name, WardrobeSlot slot) {
    const std::string low = to_lower_copy(part_name);
    if (is_spouse_beauty_outfits_detected()) {
        const std::string beauty = lookup_spouse_beauty_label(low);
        if (!beauty.empty()) {
            return beauty;
        }
    }

    // Split on '_' into clean lowercase tokens.
    std::vector<std::string> toks;
    size_t pos = 0;
    while (pos < low.size()) {
        const size_t us = low.find('_', pos);
        if (us == std::string::npos) {
            toks.push_back(low.substr(pos));
            break;
        }
        if (us > pos) {
            toks.push_back(low.substr(pos, us - pos));
        }
        pos = us + 1;
    }

    auto has_tok = [&](std::string_view t) -> bool {
        for (const auto& x : toks) {
            if (x == t) return true;
        }
        return false;
    };

    // Map Pearl Abyss region/style tokens to readable English names.
    std::string style;
    if (has_tok("witch")) style = "Witch";
    else if (has_tok("royal")) style = "Royal";
    else if (has_tok("noble")) style = "Noble";
    else if (has_tok("knight")) style = "Knight";
    else if (has_tok("guard")) style = "Guard";
    else if (has_tok("merchant")) style = "Merchant";
    else if (has_tok("de") || has_tok("dem") || has_tok("demeniss")) style = "Demeniss";
    else if (has_tok("he") || has_tok("her") || has_tok("hernand")) style = "Hernand";
    else if (has_tok("pa") || has_tok("pai") || has_tok("pailune")) style = "Pailune";
    else if (has_tok("cr") || has_tok("crim") || has_tok("crimson")) style = "Crimson";
    else if (has_tok("so") || has_tok("south")) style = "Southern";
    else if (has_tok("no") || has_tok("north")) style = "Northern";
    else if (has_tok("ea") || has_tok("east")) style = "Eastern";
    else if (has_tok("we") || has_tok("west")) style = "Western";
    else if (has_tok("ak") || has_tok("akman")) style = "Akman";
    else if (has_tok("ca") || has_tok("ka") || has_tok("calphade")) style = "Calphade";
    else if (has_tok("phw") || has_tok("pgw")) style = "Heroine";
    else if (has_tok("phm") || has_tok("pgm")) style = "Hero";
    else style = "Classic";

    // Friendly slot noun.
    const char* noun = "Outfit";
    switch (slot) {
        case WardrobeSlot::UpperBody: noun = (has_tok("phw") || has_tok("phm")) ? "Armor" : "Outfit"; break;
        case WardrobeSlot::LowerBody: noun = "Trousers"; break;
        case WardrobeSlot::Gloves: noun = "Gloves"; break;
        case WardrobeSlot::Boots: noun = "Boots"; break;
        case WardrobeSlot::Helm: noun = "Headwear"; break;
        case WardrobeSlot::Cloak: noun = "Cloak"; break;
        case WardrobeSlot::Jacket: noun = "Jacket"; break;
        case WardrobeSlot::Vest: noun = "Vest"; break;
        case WardrobeSlot::Shoulder: noun = "Shoulders"; break;
        case WardrobeSlot::Belt: noun = "Belt"; break;
        case WardrobeSlot::Mask: noun = "Mask"; break;
        case WardrobeSlot::Accessory: noun = "Accessory"; break;
        case WardrobeSlot::Earring: noun = "Earrings"; break;
        case WardrobeSlot::Underwear: noun = "Underwear"; break;
        case WardrobeSlot::Hair: noun = "Hairstyle"; break;
        case WardrobeSlot::Count: break;
    }

    auto is_all_digits = [](const std::string& s) -> bool {
        if (s.empty()) return false;
        for (unsigned char c : s) {
            if (!std::isdigit(c)) return false;
        }
        return true;
    };
    auto strip_leading_zeros = [](const std::string& s) -> std::string {
        size_t i = 0;
        while (i + 1 < s.size() && s[i] == '0') ++i;
        return s.substr(i);
    };

    // Extract primary numeric ID and optional trailing variant number (e.g. ..._0008_01 -> #8 (Style 1)).
    std::string primary_id;
    std::string variant_id;
    int primary_idx = -1;
    for (int i = static_cast<int>(toks.size()) - 1; i >= 0; --i) {
        const std::string& t = toks[static_cast<size_t>(i)];
        if (is_all_digits(t)) {
            if (primary_id.empty()) {
                primary_id = strip_leading_zeros(t);
                primary_idx = i;
            } else if (t.size() >= 3u) {
                // Previous shorter number was a sub-variant (e.g. 0008_01 -> primary=8, variant=1).
                variant_id = primary_id;
                primary_id = strip_leading_zeros(t);
                primary_idx = i;
                break;
            } else {
                break;
            }
        } else if (!primary_id.empty()) {
            break;
        }
    }

    // Preserve distinguishing series/tier/material tokens between the rig and primary ID (e.g. cd_phw_01_hand_0001 -> Set 1).
    std::vector<std::string> extras;
    if (primary_idx >= 0) {
        for (size_t i = 0; i < static_cast<size_t>(primary_idx); ++i) {
            const std::string& t = toks[i];
            if (t == "cd" || t == "phw" || t == "nhw" || t == "pgw" || t == "phm" || t == "nhm" || t == "pgm" ||
                t == "ub" || t == "upperbody" || t == "lb" || t == "lowerbody" || t == "hand" || t == "glove" ||
                t == "gloves" || t == "foot" || t == "boot" || t == "boots" || t == "shoe" || t == "hel" ||
                t == "helm" || t == "helmet" || t == "hat" || t == "cloak" || t == "cape" || t == "jacket" ||
                t == "coat" || t == "vest" || t == "sho" || t == "shoulder" || t == "belt" || t == "mask" ||
                t == "earring" || t == "earrings" || t == "uw" || t == "underwear" || t == "acc" || t == "hair" ||
                t == "de" || t == "dem" || t == "demeniss" || t == "he" || t == "her" || t == "hernand" ||
                t == "pa" || t == "pai" || t == "pailune" || t == "cr" || t == "crim" || t == "crimson" ||
                t == "so" || t == "south" || t == "no" || t == "north" || t == "ea" || t == "east" ||
                t == "we" || t == "west" || t == "ak" || t == "akman" || t == "ca" || t == "ka" ||
                t == "calphade" || t == "witch" || t == "royal" || t == "noble" || t == "knight" ||
                t == "guard" || t == "merchant" || t == "00") {
                continue;
            }
            if (is_all_digits(t)) {
                extras.push_back("Set " + strip_leading_zeros(t));
            } else if (t.size() >= 2u) {
                std::string pretty = t;
                pretty[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(pretty[0])));
                extras.push_back(std::move(pretty));
            }
        }
    }
    if (!variant_id.empty()) {
        extras.push_back("Style " + variant_id);
    }
    if (primary_idx >= 0) {
        for (size_t i = static_cast<size_t>(primary_idx) + 1u; i < toks.size(); ++i) {
            const std::string& t = toks[i];
            if (t.empty() || is_all_digits(t)) continue;
            std::string pretty = t;
            pretty[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(pretty[0])));
            extras.push_back(std::move(pretty));
        }
    }

    std::string label = style + " " + noun;
    if (!primary_id.empty()) {
        label += " #" + primary_id;
    }
    if (!extras.empty()) {
        label += " (";
        for (size_t i = 0; i < extras.size(); ++i) {
            if (i > 0) label += ", ";
            label += extras[i];
        }
        label += ")";
    }
    return label;
}

bool natural_less_part_label(std::string_view a, std::string_view b) noexcept {
    size_t ia = 0;
    size_t ib = 0;
    while (ia < a.size() && ib < b.size()) {
        const unsigned char ca = static_cast<unsigned char>(a[ia]);
        const unsigned char cb = static_cast<unsigned char>(b[ib]);
        if (std::isdigit(ca) && std::isdigit(cb)) {
            uint64_t na = 0;
            uint64_t nb = 0;
            while (ia < a.size() && std::isdigit(static_cast<unsigned char>(a[ia]))) {
                na = na * 10u + static_cast<uint64_t>(a[ia] - '0');
                ++ia;
            }
            while (ib < b.size() && std::isdigit(static_cast<unsigned char>(b[ib]))) {
                nb = nb * 10u + static_cast<uint64_t>(b[ib] - '0');
                ++ib;
            }
            if (na != nb) return na < nb;
        } else {
            const int la = std::tolower(ca);
            const int lb = std::tolower(cb);
            if (la != lb) return la < lb;
            ++ia;
            ++ib;
        }
    }
    if (ia != a.size() || ib != b.size()) {
        return ia == a.size();
    }
    return false;
}

const SpouseOutfitPreset* WardrobeOutfitStore::find_for_spouse(uint16_t char_idx) const noexcept {
    if (char_idx != kInvalidIndex16) {
        const auto it = by_char_idx.find(char_idx);
        if (it != by_char_idx.end()) {
            return &it->second;
        }
    }
    if (default_preset.has_any_override()) {
        return &default_preset;
    }
    return nullptr;
}

SpouseOutfitPreset& WardrobeOutfitStore::get_or_create_for_spouse(uint16_t char_idx) {
    if (char_idx == kInvalidIndex16) {
        return default_preset;
    }
    auto it = by_char_idx.find(char_idx);
    if (it != by_char_idx.end()) {
        return it->second;
    }
    // Seed newly created per-spouse profiles from [Default] so editing one slot preserves inherited defaults.
    auto inserted = by_char_idx.emplace(char_idx, default_preset);
    return inserted.first->second;
}

bool WardrobeOutfitStore::preset_differs_from_default(const SpouseOutfitPreset& preset) const noexcept {
    for (size_t i = 0; i < kWardrobeSlotCount; ++i) {
        if (preset.slots[i].mode != default_preset.slots[i].mode ||
            preset.slots[i].part_name != default_preset.slots[i].part_name) {
            return true;
        }
    }
    return false;
}

void WardrobeOutfitStore::set_slot_choice(uint16_t char_idx, WardrobeSlot slot, const WardrobeSlotChoice& choice) {
    const size_t idx = static_cast<size_t>(slot);
    if (idx >= kWardrobeSlotCount) {
        return;
    }
    SpouseOutfitPreset& preset = get_or_create_for_spouse(char_idx);
    if (choice.mode == WardrobeSlotMode::Custom && !is_safe_part_name(choice.part_name)) {
        preset.slots[idx] = WardrobeSlotChoice{};
    } else if (choice.mode == WardrobeSlotMode::Hidden) {
        preset.slots[idx] = WardrobeSlotChoice{WardrobeSlotMode::Hidden, {}};
    } else if (choice.mode == WardrobeSlotMode::Custom) {
        preset.slots[idx] = choice;
    } else {
        preset.slots[idx] = WardrobeSlotChoice{};
    }
    if (char_idx != kInvalidIndex16 && !preset.has_any_override() && !default_preset.has_any_override()) {
        by_char_idx.erase(char_idx);
    }
}

void WardrobeOutfitStore::reset_spouse(uint16_t char_idx) {
    if (char_idx == kInvalidIndex16) {
        default_preset.reset_all();
    } else if (default_preset.has_any_override()) {
        // Keep an explicit all-Vanilla per-spouse profile so [Default] does not resurrect reset slots.
        by_char_idx[char_idx].reset_all();
    } else {
        by_char_idx.erase(char_idx);
    }
}

WardrobeOutfitStore parse_wardrobe_outfits_text(const std::string& text) {
    WardrobeOutfitStore store{};
    std::istringstream iss(strip_utf8_bom(text));
    std::string line;

    bool in_default = false;
    bool in_char_section = false;
    uint16_t current_char_idx = kInvalidIndex16;

    while (std::getline(iss, line)) {
        const size_t hash_pos = line.find('#');
        const size_t semi_pos = line.find(';');
        const size_t cut = std::min(hash_pos, semi_pos);
        if (cut != std::string::npos) {
            line.erase(cut);
        }
        line = trim(line);
        if (line.empty()) {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            const std::string sec = trim(line.substr(1, line.size() - 2));
            const std::string low = to_lower_copy(sec);
            in_default = false;
            in_char_section = false;
            current_char_idx = kInvalidIndex16;
            if (low == "default") {
                in_default = true;
            } else if (low.rfind("charidx_", 0) == 0 && low.size() > 8) {
                char* end = nullptr;
                const unsigned long v = std::strtoul(low.c_str() + 8, &end, 10);
                if (end && *end == '\0' && v < 0xFFFFul) {
                    in_char_section = true;
                    current_char_idx = static_cast<uint16_t>(v);
                }
            }
            continue;
        }
        if (!in_default && !in_char_section) {
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string k = trim(line.substr(0, eq));
        const std::string v = trim(line.substr(eq + 1));

        WardrobeSlot slot = WardrobeSlot::UpperBody;
        if (!parse_wardrobe_slot_key(k, slot)) {
            continue;
        }

        WardrobeSlotChoice choice{};
        const std::string vlow = to_lower_copy(v);
        if (v.empty() || vlow == "vanilla" || vlow == "default") {
            choice.mode = WardrobeSlotMode::Vanilla;
        } else if (vlow == "none" || vlow == "hide" || vlow == "hidden") {
            choice.mode = WardrobeSlotMode::Hidden;
        } else if (is_safe_part_name(v)) {
            choice.mode = WardrobeSlotMode::Custom;
            choice.part_name = v;
        } else {
            continue;
        }

        if (in_default) {
            store.default_preset.slots[static_cast<size_t>(slot)] = choice;
        } else if (in_char_section) {
            auto& p = store.by_char_idx[current_char_idx];
            p.slots[static_cast<size_t>(slot)] = choice;
        }
    }

    // Prune empty per-spouse profiles only when no [Default] overrides exist to mask.
    if (!store.default_preset.has_any_override()) {
        for (auto it = store.by_char_idx.begin(); it != store.by_char_idx.end(); ) {
            if (!it->second.has_any_override()) {
                it = store.by_char_idx.erase(it);
            } else {
                ++it;
            }
        }
    }

    return store;
}

std::string serialize_wardrobe_outfits(const WardrobeOutfitStore& store) {
    std::ostringstream out;
    out << "; Nax-SpouseJobs saved spouse outfits (Crimson Desert)\n";
    out << "; Managed automatically by the in-game Spouse Wardrobe overlay, or editable by hand.\n";
    out << "; Leave a slot omitted for Vanilla, set to NONE to hide that piece, or specify any engine PartPrefab name.\n\n";

    auto emit_preset = [&](const SpouseOutfitPreset& p, bool emit_explicit_vanilla_overrides) {
        for (size_t i = 0; i < kWardrobeSlotCount; ++i) {
            const auto& ch = p.slots[i];
            const auto s = static_cast<WardrobeSlot>(i);
            if (ch.mode == WardrobeSlotMode::Vanilla) {
                if (emit_explicit_vanilla_overrides &&
                    store.default_preset.slots[i].mode != WardrobeSlotMode::Vanilla) {
                    out << wardrobe_slot_key(s) << "=Vanilla\n";
                }
                continue;
            }
            if (ch.mode == WardrobeSlotMode::Hidden) {
                out << wardrobe_slot_key(s) << "=NONE\n";
            } else if (ch.mode == WardrobeSlotMode::Custom && !ch.part_name.empty()) {
                out << wardrobe_slot_key(s) << "=" << ch.part_name << "\n";
            }
        }
    };

    if (store.default_preset.has_any_override()) {
        out << "[Default]\n";
        emit_preset(store.default_preset, false);
        out << "\n";
    }

    std::vector<uint16_t> keys;
    keys.reserve(store.by_char_idx.size());
    for (const auto& kv : store.by_char_idx) {
        if (kv.second.has_any_override() ||
            (store.default_preset.has_any_override() && store.preset_differs_from_default(kv.second))) {
            keys.push_back(kv.first);
        }
    }
    std::sort(keys.begin(), keys.end());
    for (uint16_t char_idx : keys) {
        const auto it = store.by_char_idx.find(char_idx);
        if (it == store.by_char_idx.end()) {
            continue;
        }
        out << "[CharIdx_" << char_idx << "]\n";
        emit_preset(it->second, store.default_preset.has_any_override());
        out << "\n";
    }

    return out.str();
}

bool load_wardrobe_outfits_file(const std::wstring& path, WardrobeOutfitStore& out_store) {
    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in.is_open()) {
        out_store = WardrobeOutfitStore{};
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    if (in.bad()) {
        return false;
    }
    out_store = parse_wardrobe_outfits_text(ss.str());
    return true;
}

bool save_wardrobe_outfits_file(const std::wstring& path, const WardrobeOutfitStore& store) {
    return write_file_atomic(path, serialize_wardrobe_outfits(store));
}

} // namespace nax::sj
