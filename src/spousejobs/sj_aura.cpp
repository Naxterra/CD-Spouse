#include "sj_aura.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace nax::sj {

namespace {

std::string ascii_lower_trim(std::string_view s) {
    size_t b = 0;
    size_t e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    std::string out;
    out.reserve(e - b);
    for (size_t i = b; i < e; ++i) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(s[i]))));
    }
    return out;
}

bool float_near(float a, float b, float eps = 1e-3f) noexcept {
    return std::fabs(a - b) <= eps;
}

// Curated per-school flare-free persistent EffectInfo keys audited against 0008
// effectinfo.staticinfoheader + 0007 .pae textures.
// 1000905 (pafx_soulknight_aura_switch_02) is the primary body/cloak aura across all four schools,
// natively recolored per Witch school via EffectSceneInstance::vt[+0x308]
// (_targetBaseColor + _targetEmissiveColor + _targetColorLerpRatio = 1.0).
constexpr AuraCandidateEntry kPowerCandidates[] = {
    {1000905u, "Soul Knight Aura [Body]",          "pafx_soulknight_aura_switch_02"},
    {1002162u, "Grayscale Flame (Tintable) [Body]","fx_fire_c_tpl_fire1"},
    {1000196u, "Bloodlust Crimson Smoke [Body]",   "CC_BloodLust"},
    {1000656u, "Bear Crimson Aura [Body]",         "pafx_myurdin_bear_aura_switch01"},
    {1002348u, "Awakened Body Flame [Body]",       "fx_character_aura_a_awaken1"},
    {1001047u, "Sparse Rising Embers [Root]",      "fx_common_spark1_loop"},
    {1001239u, "Dark Smoke & Embers [Root]",       "fx_smoke_gimmick_a_smoke2"},
    {1002165u, "Fire Ring Sigil [Root]",           "fx_gimmick_aura_fure_ring"},
    {1000377u, "Ethereal Aura (Tintable) [Body]",  "CC_Ghost"},
    {1001146u, "Compact Black Smoke 1m [Root]",    "fx_fire_common_smoke_a_black_1m"},
    {1000170u, "Crimson Abyss Smoke [Body]",       "cdfx_cs_burn_abyss_002a_lkh_switch_01"},
    {1002379u, "Fire Ribbon Left Hand [L-Hand]",   "fx_aura_ribbon_a__ribbon23_hand_L"},
    {1002378u, "Fire Ribbon Right Hand [R-Hand]",  "fx_aura_ribbon_a__ribbon23_hand_R"},
    {0u,       "Disabled (None)",                  ""},
};

constexpr AuraCandidateEntry kWisdomCandidates[] = {
    {1000905u, "Soul Knight Aura [Body]",          "pafx_soulknight_aura_switch_02"},
    {1001552u, "Skull Knight Frost Body [Body]",   "fx_gimmick_charge_armor_Ice_2"},
    {1001610u, "Ice Lightning Arcs [Root]",        "fx_lightning_spark_loop_medium"},
    {1001509u, "Pale Frost Motes [Root]",          "fx_ice_smoke6"},
    {1001893u, "Subtle Static Sparks [Body]",      "fx_lightning_spark_b_spark1_switch"},
    {1000377u, "Ethereal Aura (Tintable) [Body]",  "CC_Ghost"},
    {1002162u, "Grayscale Flame (Tintable) [Body]","fx_fire_c_tpl_fire1"},
    {1001551u, "Frost Body Mist [Body]",           "fx_gimmick_charge_armor_Ice"},
    {1000592u, "Ethereal Ribbon Left [L-Hand]",    "fx_aura_ribbon_a_ribbon17_l_hand"},
    {1000579u, "Ethereal Ribbon Right [R-Hand]",   "fx_aura_ribbon_a_ribbon17_r_hand"},
    {0u,       "Disabled (None)",                  ""},
};

constexpr AuraCandidateEntry kGoodnessCandidates[] = {
    {1000905u, "Soul Knight Aura [Body]",          "pafx_soulknight_aura_switch_02"},
    {1002369u, "Swirling Gold Wind [Body]",        "fx_gpu_aura_c_gpu9"},
    {1000533u, "Ethereal Fairy Aura [Root]",       "pafx_m_forest_fairy_body_aura_001a_switch"},
    {1000377u, "Ethereal Aura (Tintable) [Body]",  "CC_Ghost"},
    {1002162u, "Grayscale Flame (Tintable) [Body]","fx_fire_c_tpl_fire1"},
    {1001464u, "Warm Firefly Motes [Root]",        "fx_gimmick_common_c_firefly_light2"},
    {1000999u, "Caliburn Gold Aura [Body]",        "cdfx_charactereffect_01a_caliburn_01"},
    {1002370u, "Common Wind Swirl [Body]",         "fx_common_aura_e_tpl_common12"},
    {1001047u, "Sparse Rising Motes [Root]",       "fx_common_spark1_loop"},
    {1000592u, "Ethereal Ribbon Left [L-Hand]",    "fx_aura_ribbon_a_ribbon17_l_hand"},
    {0u,       "Disabled (None)",                  ""},
};

constexpr AuraCandidateEntry kModestyCandidates[] = {
    {1000905u, "Soul Knight Aura [Body]",          "pafx_soulknight_aura_switch_02"},
    {1000242u, "Hexe Shadow Wisps [Body]",         "pafx_hexse_cast_switch"},
    {1000175u, "Violet Body Aura [Body]",          "cdfx_sc133002_body_gpu_01_lkh_switch_01"},
    {1000377u, "Ethereal Aura (Tintable) [Body]",  "CC_Ghost"},
    {1002162u, "Grayscale Flame (Tintable) [Body]","fx_fire_c_tpl_fire1"},
    {1001644u, "Dark Void Ground Mist [Root]",     "fx_darkaura_01"},
    {1001664u, "Dark King Halo [Body]",            "fx_darkking_exp_b_halo1"},
    {1000112u, "Violet Body Trail [Body]",         "cdfx_mc_bodytrail_001a_smh_switch_body"},
    {1001146u, "Compact Black Smoke 1m [Root]",    "fx_fire_common_smoke_a_black_1m"},
    {1000592u, "Ethereal Ribbon Left [L-Hand]",    "fx_aura_ribbon_a_ribbon17_l_hand"},
    {0u,       "Disabled (None)",                  ""},
};

constexpr AuraTintPreset kAuraTintPresets[] = {
    {kAuraTintNative, "Native (Untinted)"},
    {0xDC1C14u,       "Crimson Fire"},
    {0x38B8FFu,       "Ice Frost Blue"},
    {0xF0DC96u,       "Warm Ivory-Gold"},
    {0x9B2CE8u,       "Abyss Violet"},
    {0xE8F0FFu,       "Silver Mist"},
    {0xFF7A1Cu,       "Ember Orange"},
    {0xC82896u,       "Void Magenta"},
    {0x40E0D0u,       "Arcane Cyan"},
    {0xFFD452u,       "Radiant Gold"},
};

} // namespace

bool AuraLayerConfig::operator==(const AuraLayerConfig& o) const noexcept {
    return effect_key == o.effect_key &&
        anchor == o.anchor &&
        float_near(offset_x, o.offset_x) &&
        float_near(offset_y, o.offset_y) &&
        float_near(offset_z, o.offset_z) &&
        scale_pct == o.scale_pct &&
        tint_rgb == o.tint_rgb;
}

const char* aura_mode_name(AuraMode mode) noexcept {
    switch (mode) {
        case AuraMode::AlwaysOn: return "AlwaysOn";
        case AuraMode::CombatOnly: return "CombatOnly";
        case AuraMode::Off: break;
    }
    return "Off";
}

const wchar_t* aura_mode_label(AuraMode mode) noexcept {
    switch (mode) {
        case AuraMode::AlwaysOn: return L"Always On";
        case AuraMode::CombatOnly: return L"Combat Only";
        case AuraMode::Off: break;
    }
    return L"Off";
}

AuraMode parse_aura_mode(std::string_view raw, AuraMode fallback) noexcept {
    const std::string v = ascii_lower_trim(raw);
    if (v == "off" || v == "none" || v == "disabled" || v == "0") return AuraMode::Off;
    if (v == "alwayson" || v == "always_on" || v == "always" || v == "on" || v == "1") return AuraMode::AlwaysOn;
    if (v == "combatonly" || v == "combat_only" || v == "combat" || v == "2") return AuraMode::CombatOnly;
    return fallback;
}

const char* aura_anchor_name(AuraAnchor anchor) noexcept {
    switch (anchor) {
        case AuraAnchor::Ground: return "Ground";
        case AuraAnchor::Pelvis: return "Pelvis";
        case AuraAnchor::LowerSpine: return "LowerSpine";
        case AuraAnchor::GroundSigil: return "GroundSigil";
        case AuraAnchor::LeftHand: return "LeftHand";
        case AuraAnchor::RightHand: return "RightHand";
    }
    return "Ground";
}

const wchar_t* aura_anchor_label(AuraAnchor anchor) noexcept {
    switch (anchor) {
        case AuraAnchor::Ground: return L"Ground / Hem";
        case AuraAnchor::Pelvis: return L"Pelvis / Cloak";
        case AuraAnchor::LowerSpine: return L"Lower Spine";
        case AuraAnchor::GroundSigil: return L"Ground Sigil";
        case AuraAnchor::LeftHand: return L"Left Hand (Pulse)";
        case AuraAnchor::RightHand: return L"Right Hand (Pulse)";
    }
    return L"Ground / Hem";
}

AuraAnchor parse_aura_anchor(std::string_view raw, AuraAnchor fallback) noexcept {
    const std::string v = ascii_lower_trim(raw);
    if (v == "ground" || v == "hem" || v == "root" || v == "0") return AuraAnchor::Ground;
    if (v == "pelvis" || v == "waist" || v == "1") return AuraAnchor::Pelvis;
    if (v == "lowerspine" || v == "lower_spine" || v == "spine" || v == "2") return AuraAnchor::LowerSpine;
    if (v == "groundsigil" || v == "ground_sigil" || v == "sigil" || v == "3") return AuraAnchor::GroundSigil;
    if (v == "lefthand" || v == "left_hand" || v == "lhand" || v == "4") return AuraAnchor::LeftHand;
    if (v == "righthand" || v == "right_hand" || v == "rhand" || v == "5") return AuraAnchor::RightHand;
    return fallback;
}

bool is_hand_aura_anchor(AuraAnchor anchor) noexcept {
    return anchor == AuraAnchor::LeftHand || anchor == AuraAnchor::RightHand;
}

float aura_anchor_base_y(AuraAnchor anchor) noexcept {
    switch (anchor) {
        case AuraAnchor::Ground: return 0.00f;
        case AuraAnchor::Pelvis: return 0.10f;
        case AuraAnchor::LowerSpine: return 0.25f;
        case AuraAnchor::GroundSigil: return 0.00f;
        case AuraAnchor::LeftHand: return 0.00f;
        case AuraAnchor::RightHand: return 0.00f;
    }
    return 0.00f;
}

int witch_school_to_aura_index(WitchSchool school) noexcept {
    switch (school) {
        case WitchSchool::Power: return 0;
        case WitchSchool::Wisdom: return 1;
        case WitchSchool::Goodness: return 2;
        case WitchSchool::Modesty: return 3;
        case WitchSchool::None: break;
    }
    return -1;
}

WitchSchool aura_index_to_witch_school(int idx) noexcept {
    switch (idx) {
        case 0: return WitchSchool::Power;
        case 1: return WitchSchool::Wisdom;
        case 2: return WitchSchool::Goodness;
        case 3: return WitchSchool::Modesty;
        default: break;
    }
    return WitchSchool::None;
}

const char* aura_school_ini_prefix(int school_idx) noexcept {
    switch (school_idx) {
        case 0: return "Power";
        case 1: return "Wisdom";
        case 2: return "Goodness";
        case 3: return "Modesty";
        default: break;
    }
    return "Power";
}

const wchar_t* aura_school_short_label(int school_idx) noexcept {
    switch (school_idx) {
        case 0: return L"Power (Fire)";
        case 1: return L"Wisdom (Frost)";
        case 2: return L"Goodness (Wind)";
        case 3: return L"Modesty (Void)";
        default: break;
    }
    return L"Power (Fire)";
}

const wchar_t* aura_layer_short_label(int layer_idx) noexcept {
    switch (layer_idx) {
        case 0: return L"L1: Hem / Ground";
        case 1: return L"L2: Rising Motes";
        case 2: return L"L3: Sigil / Hand";
        default: break;
    }
    return L"L1: Hem / Ground";
}

AuraLayerConfig clamp_aura_layer_config(AuraLayerConfig cfg) noexcept {
    if (cfg.effect_key > 99999999u) {
        cfg.effect_key = 0u;
    }
    if (static_cast<uint8_t>(cfg.anchor) > static_cast<uint8_t>(AuraAnchor::RightHand)) {
        cfg.anchor = AuraAnchor::Ground;
    }
    if (!std::isfinite(cfg.offset_x)) cfg.offset_x = 0.0f;
    if (!std::isfinite(cfg.offset_y)) cfg.offset_y = 0.08f;
    if (!std::isfinite(cfg.offset_z)) cfg.offset_z = 0.0f;
    cfg.offset_x = std::clamp(cfg.offset_x, -1.00f, 1.00f);
    cfg.offset_y = std::clamp(cfg.offset_y, -0.50f, 1.50f);
    cfg.offset_z = std::clamp(cfg.offset_z, -1.00f, 1.00f);
    cfg.scale_pct = std::clamp(cfg.scale_pct, 5u, 200u);
    if (cfg.tint_rgb != kAuraTintNative) {
        cfg.tint_rgb &= 0x00FFFFFFu;
    }
    return cfg;
}

AuraLayerConfig default_aura_layer_config(WitchSchool school, size_t layer_idx) noexcept {
    AuraLayerConfig out{};
    // Clean low-anchored defaults:
    // - Layer 1 (Primary Body/Cloak Aura): 1000905 (pafx_soulknight_aura_switch_02) at 55% scale,
    //   natively recolored per Witch school via EffectSceneInstance::vt[+0x308]
    //   (_targetBaseColor + _targetEmissiveColor + _targetColorLerpRatio = 1.0).
    // - Layer 2 & Layer 3: disabled (0) by default so only the clean Soul Knight aura renders
    //   out of the box, with low-anchored geometry ready if the user enables extra layers in the Hub.
    if (layer_idx == 0u) {
        out.anchor = AuraAnchor::Ground;
        out.offset_x = 0.0f;
        out.offset_y = 0.06f;
        out.offset_z = -0.02f;
        out.scale_pct = 55u;
    } else if (layer_idx == 1u) {
        out.anchor = AuraAnchor::LowerSpine;
        out.offset_x = 0.0f;
        out.offset_y = 0.08f; // + 0.25m base = 0.33m
        out.offset_z = 0.0f;
        out.scale_pct = 45u;
    } else {
        out.anchor = AuraAnchor::GroundSigil;
        out.offset_x = 0.0f;
        out.offset_y = 0.03f;
        out.offset_z = 0.0f;
        out.scale_pct = 45u;
    }

    uint32_t school_tint = kAuraTintNative;
    switch (school) {
        case WitchSchool::Power:    school_tint = 0xDC1C14u; break; // Crimson Fire (Areciel)
        case WitchSchool::Wisdom:   school_tint = 0x38B8FFu; break; // Ice Frost Blue (Elowen)
        case WitchSchool::Goodness: school_tint = 0xFFD452u; break; // Radiant Gold (Bari)
        case WitchSchool::Modesty:  school_tint = 0x9B2CE8u; break; // Abyss Violet (Lyseleah)
        case WitchSchool::None:     school_tint = kAuraTintNative; break;
    }
    out.tint_rgb = school_tint;
    out.effect_key = (layer_idx == 0u && school != WitchSchool::None) ? 1000905u : 0u;
    return out;
}

AuraSchoolProfile default_aura_school_profile(WitchSchool school) noexcept {
    AuraSchoolProfile prof{};
    for (size_t i = 0; i < kAuraLayerCount; ++i) {
        prof.layers[i] = default_aura_layer_config(school, i);
    }
    return prof;
}

std::array<AuraSchoolProfile, kAuraSchoolCount> default_aura_profiles() noexcept {
    std::array<AuraSchoolProfile, kAuraSchoolCount> out{};
    out[0] = default_aura_school_profile(WitchSchool::Power);
    out[1] = default_aura_school_profile(WitchSchool::Wisdom);
    out[2] = default_aura_school_profile(WitchSchool::Goodness);
    out[3] = default_aura_school_profile(WitchSchool::Modesty);
    return out;
}

bool is_builtin_blacklisted_aura_key(uint32_t effect_key) noexcept {
    // Permanently blacklist chaotic, blinding lens-flare, screen-blocking storm, cube, non-aura, or world-lingering IDs:
    // - 1000097: infinite _switch_01 world linger
    // - 1000142: fx_tristar_a_ice_switch_01 (blinding white pillar / snowball confetti burst)
    // - 1000343: fx_fire_cast_a_cast2 (blinding cyan HD lens flare pafx_hd_lensflare_005a_gdh.dds)
    // - 1000370: pafx_tornado_snow_001a_switch_01 (huge screen-blocking gray storm wall)
    // - 1000371: pafx_tornado_ribbon_ing_001a_switch_02 (huge brown dust-storm tornado)
    // - 1000399: pafx_ground_water_k05_p10_L_switch_01 (ground water splash)
    // - 1000416: pafx_bug_jijengleaf_move_switch (leaf bug)
    // - 1000578: fx_glow_aura_b_aura1 (blinding p8fx_flare_001d_kjd.dds)
    // - 1000803: pafx_taichi_aura_switch_01 (darkens world and shoots bright comet beam)
    // - 1001054: cube confetti
    // - 1001353: Hexe crows + purple puddle
    // - 1001368/1001369: floating ground-candle orbs
    // - 1001377/1001438: abyss cube aura (cdfx_cube_01_lde.dds)
    // - 1001676: fx_lightning_cast_b_cast2 (blinding pafx_hd_lensflare_014a_gdh.dds)
    // - 1001939: fx_hand_cannon_casting_dokkan_small (hand cannon)
    // - 1001951: fx_body_lightning_loop_a_titan1 (massive blinding 5m Titan flash)
    // - 1002397: 4m opaque pitch-black cloud
    switch (effect_key) {
        case 1000023u: // CC_Burn (engulfing body fireball)
        case 1000026u: // CC_Burn_Big (engulfing body fireball)
        case 1000028u: // CC_Burn_Lv02 (engulfing body fireball)
        case 1000097u:
        case 1000142u:
        case 1000343u:
        case 1000370u:
        case 1000371u:
        case 1000399u:
        case 1000416u:
        case 1000578u:
        case 1000803u:
        case 1001054u:
        case 1001353u:
        case 1001368u:
        case 1001369u:
        case 1001377u:
        case 1001438u:
        case 1001676u:
        case 1001939u:
        case 1001951u:
        case 1002397u:
            return true;
        default:
            return false;
    }
}

bool is_aura_effect_blacklisted(uint32_t effect_key, const std::vector<uint32_t>& extra_blacklist) noexcept {
    if (effect_key == 0u) return false;
    if (is_builtin_blacklisted_aura_key(effect_key)) return true;
    for (uint32_t k : extra_blacklist) {
        if (k == effect_key) return true;
    }
    return false;
}

bool add_unique_aura_blacklist_key(std::vector<uint32_t>& blacklist, uint32_t effect_key) {
    if (effect_key == 0u || is_builtin_blacklisted_aura_key(effect_key)) {
        return false;
    }
    for (uint32_t k : blacklist) {
        if (k == effect_key) return false;
    }
    if (blacklist.size() >= 128u) {
        return false;
    }
    blacklist.push_back(effect_key);
    return true;
}

std::vector<uint32_t> parse_u32_csv(std::string_view csv) {
    std::vector<uint32_t> out;
    size_t pos = 0;
    while (pos <= csv.size()) {
        const size_t comma = csv.find(',', pos);
        const size_t end = (comma == std::string_view::npos) ? csv.size() : comma;
        std::string tok = ascii_lower_trim(csv.substr(pos, end - pos));
        if (!tok.empty() && std::isdigit(static_cast<unsigned char>(tok.front()))) {
            char* endp = nullptr;
            const unsigned long long v = std::strtoull(tok.c_str(), &endp, 10);
            if (endp != tok.c_str() && *endp == '\0' && v > 0ull && v <= 99999999ull) {
                add_unique_aura_blacklist_key(out, static_cast<uint32_t>(v));
            }
        }
        if (comma == std::string_view::npos) break;
        pos = comma + 1;
    }
    return out;
}

std::string format_u32_csv(const std::vector<uint32_t>& vals) {
    std::ostringstream oss;
    for (size_t i = 0; i < vals.size(); ++i) {
        if (i > 0u) oss << ",";
        oss << vals[i];
    }
    return oss.str();
}

const AuraCandidateEntry* aura_candidates_for_school(WitchSchool school, size_t& out_count) noexcept {
    switch (school) {
        case WitchSchool::Power:
            out_count = std::size(kPowerCandidates);
            return kPowerCandidates;
        case WitchSchool::Wisdom:
            out_count = std::size(kWisdomCandidates);
            return kWisdomCandidates;
        case WitchSchool::Goodness:
            out_count = std::size(kGoodnessCandidates);
            return kGoodnessCandidates;
        case WitchSchool::Modesty:
            out_count = std::size(kModestyCandidates);
            return kModestyCandidates;
        case WitchSchool::None:
            break;
    }
    out_count = std::size(kPowerCandidates);
    return kPowerCandidates;
}

const char* find_aura_candidate_label(WitchSchool school, uint32_t effect_key) noexcept {
    if (effect_key == 0u) return "Disabled (None)";
    size_t cnt = 0;
    const AuraCandidateEntry* list = aura_candidates_for_school(school, cnt);
    for (size_t i = 0; i < cnt; ++i) {
        if (list[i].effect_key == effect_key) {
            return list[i].label;
        }
    }
    // Also check the other schools' tables so cross-school curated IDs display friendly labels.
    for (int s = 0; s < static_cast<int>(kAuraSchoolCount); ++s) {
        const WitchSchool ws = aura_index_to_witch_school(s);
        if (ws == school) continue;
        size_t oc = 0;
        const AuraCandidateEntry* ol = aura_candidates_for_school(ws, oc);
        for (size_t i = 0; i < oc; ++i) {
            if (ol[i].effect_key == effect_key) {
                return ol[i].label;
            }
        }
    }
    return "Custom EffectInfo";
}

const char* find_aura_engine_name(uint32_t effect_key) noexcept {
    if (effect_key == 0u) return "";
    for (int s = 0; s < static_cast<int>(kAuraSchoolCount); ++s) {
        size_t cnt = 0;
        const AuraCandidateEntry* list = aura_candidates_for_school(aura_index_to_witch_school(s), cnt);
        for (size_t i = 0; i < cnt; ++i) {
            if (list[i].effect_key == effect_key && list[i].engine_name && list[i].engine_name[0] != '\0') {
                return list[i].engine_name;
            }
        }
    }
    return "";
}

std::string format_aura_tint_hex(uint32_t tint_rgb) {
    if (tint_rgb == kAuraTintNative) {
        return "Native";
    }
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "%06X", tint_rgb & 0x00FFFFFFu);
    return buf;
}

uint32_t parse_aura_tint_hex(std::string_view raw, uint32_t fallback) noexcept {
    std::string v = ascii_lower_trim(raw);
    if (v.empty() || v == "native" || v == "default" || v == "none" || v == "off") {
        return kAuraTintNative;
    }
    if (!v.empty() && v.front() == '#') {
        v.erase(v.begin());
    } else if (v.size() > 2u && v[0] == '0' && v[1] == 'x') {
        v.erase(0u, 2u);
    }
    if (v.size() != 6u) {
        return fallback;
    }
    uint32_t rgb = 0u;
    for (char c : v) {
        rgb <<= 4u;
        if (c >= '0' && c <= '9') rgb |= static_cast<uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f') rgb |= static_cast<uint32_t>(10 + (c - 'a'));
        else return fallback;
    }
    return rgb & 0x00FFFFFFu;
}

const char* find_aura_tint_label(uint32_t tint_rgb) noexcept {
    const uint32_t norm = (tint_rgb == kAuraTintNative) ? kAuraTintNative : (tint_rgb & 0x00FFFFFFu);
    for (const auto& p : kAuraTintPresets) {
        if (p.rgb == norm) {
            return p.label;
        }
    }
    return "Custom RGB";
}

uint32_t step_aura_tint_preset(uint32_t current_rgb, int delta) noexcept {
    constexpr size_t n = std::size(kAuraTintPresets);
    const uint32_t norm = (current_rgb == kAuraTintNative) ? kAuraTintNative : (current_rgb & 0x00FFFFFFu);
    const int step = (delta < 0) ? -1 : 1;
    int cur_idx = -1;
    for (size_t i = 0; i < n; ++i) {
        if (kAuraTintPresets[i].rgb == norm) {
            cur_idx = static_cast<int>(i);
            break;
        }
    }
    const int next_idx = (cur_idx < 0)
        ? ((step > 0) ? 1 : static_cast<int>(n) - 1)
        : ((cur_idx + step + static_cast<int>(n)) % static_cast<int>(n));
    return kAuraTintPresets[static_cast<size_t>(next_idx)].rgb;
}

CivilianFearRecoveryDecision evaluate_civilian_fear_recovery(
    bool has_fear_detect_reaction,
    bool ai_diag_valid,
    uint32_t ai_s1_hash,
    uint8_t sp_act_flag,
    bool in_active_combat) noexcept {
    CivilianFearRecoveryDecision out{};
    // Strict civilian panic/flee/cower states that always require recovery.
    const bool in_strict_panic_state =
        ai_diag_valid && (
            ai_s1_hash == 0x7F71DC2Cu ||
            ai_s1_hash == 0x4EA7F942u ||
            ai_s1_hash == 0xCFFF126Bu ||
            ai_s1_hash == 0x2FAC22ECu ||
            ai_s1_hash == 0xBA7DA7C7u ||
            ai_s1_hash == 0xB587081Cu ||
            ai_s1_hash == 0x0C38CD70u);
    // 0xFD1310D9 and spAct==2 are also observed during normal peaceful standing follow idle on Witch NPCs
    // (alongside 0xEA57D1F4). Only treat them as panic/stuck-draw-stance during active combat or fear reaction.
    const bool in_combat_panic_state =
        in_strict_panic_state ||
        (ai_diag_valid && ai_s1_hash == 0xFD1310D9u && (in_active_combat || has_fear_detect_reaction));
    const bool stuck_draw_stance =
        (sp_act_flag == 2u) && (in_active_combat || has_fear_detect_reaction || in_strict_panic_state);

    out.clear_detect_target = has_fear_detect_reaction || in_combat_panic_state || stuck_draw_stance;
    out.send_calm_follow = in_combat_panic_state || stuck_draw_stance;
    return out;
}

uint32_t step_aura_candidate_key(
    WitchSchool school,
    uint32_t current_key,
    int delta,
    const std::vector<uint32_t>& extra_blacklist) noexcept {
    size_t cnt = 0;
    const AuraCandidateEntry* list = aura_candidates_for_school(school, cnt);
    if (!list || cnt == 0u) return 0u;
    const int step = (delta < 0) ? -1 : 1;
    int cur_idx = -1;
    for (size_t i = 0; i < cnt; ++i) {
        if (list[i].effect_key == current_key) {
            cur_idx = static_cast<int>(i);
            break;
        }
    }
    int idx = (cur_idx < 0) ? ((step > 0) ? 0 : static_cast<int>(cnt) - 1) : cur_idx;
    for (size_t tries = 0; tries < cnt; ++tries) {
        if (cur_idx >= 0 || tries > 0u) {
            idx = (idx + step + static_cast<int>(cnt)) % static_cast<int>(cnt);
        }
        const uint32_t cand = list[static_cast<size_t>(idx)].effect_key;
        if (cand == 0u || !is_aura_effect_blacklisted(cand, extra_blacklist)) {
            return cand;
        }
    }
    return 0u;
}

uint32_t step_valid_effect_key(
    const std::vector<uint32_t>& sorted_valid_keys,
    uint32_t current_key,
    int delta,
    const std::vector<uint32_t>& extra_blacklist) noexcept {
    if (sorted_valid_keys.empty()) {
        return current_key;
    }
    const int n = static_cast<int>(sorted_valid_keys.size());
    const int step = (delta < 0) ? -1 : 1;
    int start_idx = 0;
    if (current_key == 0u) {
        start_idx = (step > 0) ? 0 : (n - 1);
    } else {
        auto it = std::lower_bound(sorted_valid_keys.begin(), sorted_valid_keys.end(), current_key);
        if (it == sorted_valid_keys.end()) {
            start_idx = (step > 0) ? 0 : (n - 1);
        } else if (*it == current_key) {
            start_idx = (static_cast<int>(it - sorted_valid_keys.begin()) + step + n) % n;
        } else {
            const int lb = static_cast<int>(it - sorted_valid_keys.begin());
            start_idx = (step > 0) ? (lb % n) : ((lb - 1 + n) % n);
        }
    }
    for (int tries = 0; tries < n; ++tries) {
        const int idx = (start_idx + tries * step + n * 2) % n;
        const uint32_t cand = sorted_valid_keys[static_cast<size_t>(idx)];
        if (cand != 0u && !is_aura_effect_blacklisted(cand, extra_blacklist)) {
            return cand;
        }
    }
    return 0u;
}

AuraLayerPlan evaluate_aura_layer_plan(const AuraEvalInput& in) noexcept {
    AuraLayerPlan out{};
    const bool hard_suppressed =
        !in.mod_enabled || !in.spouse_present ||
        in.suppressed_cutscene || in.suppressed_riding ||
        in.suppressed_romance || in.suppressed_wardrobe;
    out.suppressed = hard_suppressed;
    if (hard_suppressed) {
        return out;
    }

    const float global_mult = static_cast<float>(std::clamp(in.global_scale_pct, 25u, 200u)) * 0.01f;
    const float combat_boost = (in.in_combat || in.is_casting) ? 1.15f : 1.0f;

    auto populate_layer = [&](size_t li, const AuraLayerConfig& raw_lcfg, bool apply_combat_boost) {
        const AuraLayerConfig lcfg = clamp_aura_layer_config(raw_lcfg);
        if (lcfg.effect_key == 0u || is_aura_effect_blacklisted(lcfg.effect_key, in.extra_blacklist)) {
            return;
        }
        auto& dst = out.layers[li];
        dst.want_active = true;
        dst.effect_key = lcfg.effect_key;
        dst.anchor = lcfg.anchor;
        dst.is_hand_oneshot = is_hand_aura_anchor(lcfg.anchor);
        dst.offset_x = lcfg.offset_x;
        dst.offset_y = aura_anchor_base_y(lcfg.anchor) + lcfg.offset_y;
        dst.offset_z = lcfg.offset_z;
        const float base_sc = static_cast<float>(lcfg.scale_pct) * 0.01f * global_mult *
            (apply_combat_boost ? combat_boost : 1.0f);
        dst.effective_scale = std::clamp(base_sc, 0.05f, 2.50f);
        dst.tint_rgb = lcfg.tint_rgb;
        out.any_active = true;
    };

    if (in.tuner_preview_active) {
        const int sidx = witch_school_to_aura_index(in.tuner_school);
        if (sidx < 0 || sidx >= static_cast<int>(kAuraSchoolCount) || in.tuner_layer_idx >= kAuraLayerCount) {
            return out;
        }
        out.active_school = in.tuner_school;
        populate_layer(in.tuner_layer_idx, in.profiles[static_cast<size_t>(sidx)].layers[in.tuner_layer_idx], false);
        return out;
    }

    if (in.mode == AuraMode::Off) {
        return out;
    }
    const int sidx = witch_school_to_aura_index(in.effective_school);
    if (sidx < 0 || sidx >= static_cast<int>(kAuraSchoolCount)) {
        return out;
    }
    if (in.mode == AuraMode::CombatOnly && !in.in_combat && !in.is_casting) {
        return out;
    }

    out.active_school = in.effective_school;
    const auto& prof = in.profiles[static_cast<size_t>(sidx)];

    // Layer 1 (Hem / Ground Trail) and Layer 2 (Ambient Rising Particles).
    // If any layer is assigned a LeftHand/RightHand one-shot anchor, strictly gate it to
    // casting or stationary idle so free-world particles never trail behind while sprinting.
    for (size_t li = 0u; li < 2u; ++li) {
        const AuraLayerConfig& lc = prof.layers[li];
        if (!is_hand_aura_anchor(lc.anchor) || in.is_casting || in.is_stationary_idle) {
            populate_layer(li, lc, true);
        }
    }

    // Layer 3 (Hand / Ground Accent): active only during combat, casting, or stationary idle stance.
    // For optional LeftHand/RightHand one-shot anchors, restrict further to casting or stationary idle
    // so particles never trail in mid-air while sprinting or strafing.
    const AuraLayerConfig& l3 = prof.layers[2u];
    const bool l3_hand = is_hand_aura_anchor(l3.anchor);
    const bool l3_stance_ok = l3_hand
        ? (in.is_casting || in.is_stationary_idle)
        : (in.in_combat || in.is_casting || in.is_stationary_idle);
    if (l3_stance_ok) {
        populate_layer(2u, l3, true);
    }
    return out;
}

AuraSyncOps compute_aura_sync_ops(
    uint32_t current_host_key,
    uint32_t desired_host_key,
    const std::array<AuraAttachedLayerState, kAuraLayerCount>& attached,
    const AuraLayerPlan& plan,
    bool allow_live_tint_update) noexcept {
    AuraSyncOps ops{};

    if (current_host_key != 0u && current_host_key != desired_host_key) {
        ops.host_changed = true;
    }

    auto add_remove_key = [&](uint32_t k) {
        if (k == 0u) return;
        for (size_t i = 0; i < ops.remove_count; ++i) {
            if (ops.remove_keys[i] == k) return;
        }
        if (ops.remove_count < ops.remove_keys.size()) {
            ops.remove_keys[ops.remove_count++] = k;
        }
    };

    auto layer_geom_matches = [](const AuraAttachedLayerState& cur, const AuraLayerDesired& des) noexcept {
        if (!cur.attached || !des.want_active || des.is_hand_oneshot) return false;
        return cur.effect_key == des.effect_key &&
            cur.anchor == des.anchor &&
            float_near(cur.offset_x, des.offset_x) &&
            float_near(cur.offset_y, des.offset_y) &&
            float_near(cur.offset_z, des.offset_z) &&
            float_near(cur.effective_scale, des.effective_scale, 2e-3f);
    };

    // Pass 1: Determine which currently attached layers must be detached, changed, or tinted in-place.
    for (size_t i = 0; i < kAuraLayerCount; ++i) {
        const auto& cur = attached[i];
        const auto& des = plan.layers[i];
        const bool want_attached_now = (desired_host_key != 0u) && des.want_active && !des.is_hand_oneshot && des.effect_key != 0u;

        if (ops.host_changed) {
            if (cur.attached) {
                ops.detach_state_layer[i] = true;
                // Do not emit remove_keys against the new host when host changed; caller detaches old host.
            }
            if (want_attached_now) {
                ops.attach_layer[i] = true;
            }
            continue;
        }

        if (cur.attached) {
            if (!want_attached_now) {
                add_remove_key(cur.effect_key);
                ops.detach_state_layer[i] = true;
            } else if (!layer_geom_matches(cur, des)) {
                add_remove_key(cur.effect_key);
                ops.detach_state_layer[i] = true;
                ops.attach_layer[i] = true;
            } else if (cur.tint_rgb != des.tint_rgb) {
                if (allow_live_tint_update) {
                    // Only color changed on the exact same attached effect: update target material color
                    // live in-place without detaching or flickering the active EffectSceneInstance.
                    ops.update_tint_layer[i] = true;
                } else {
                    // Spawn-time fallback path requires detach + re-attach for the new tint to apply.
                    add_remove_key(cur.effect_key);
                    ops.detach_state_layer[i] = true;
                    ops.attach_layer[i] = true;
                }
            }
        } else if (want_attached_now) {
            ops.attach_layer[i] = true;
        }
    }

    // Pass 2 (Shared-key guard): Because FnClientRemoveEffect removes all instances matching
    // (effect_key, sub_id=0) on the host actor, any surviving attached layer that shares a key
    // scheduled for removal must be re-attached right after the removal pass.
    if (!ops.host_changed && ops.remove_count > 0u) {
        for (size_t i = 0; i < kAuraLayerCount; ++i) {
            const auto& cur = attached[i];
            const auto& des = plan.layers[i];
            if (!cur.attached || ops.detach_state_layer[i]) continue;
            const bool want_attached_now = (desired_host_key != 0u) && des.want_active && !des.is_hand_oneshot && des.effect_key != 0u;
            if (!want_attached_now) continue;
            for (size_t r = 0; r < ops.remove_count; ++r) {
                if (ops.remove_keys[r] == cur.effect_key) {
                    ops.detach_state_layer[i] = true;
                    ops.attach_layer[i] = true;
                    ops.update_tint_layer[i] = false;
                    break;
                }
            }
        }
    }

    return ops;
}

} // namespace nax::sj
