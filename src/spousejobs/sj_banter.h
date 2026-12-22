#pragma once

#include "sj_mind.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace nax::sj {

enum class BanterEvent : uint8_t {
    Summon = 0,
    FollowStart = 1,
    FollowStop = 2,
    AffectionHug = 3,
    AffectionKiss = 4,
    Greeting = 5,
    IdleFollow = 6,
    IdleHome = 7,
    ManualBanter = 8,
    CombatStart = 9,
    CombatVictory = 10,
    PlayerLowHp = 11,
    WardrobeChange = 12,
    RideStart = 13,
    WeatherHarsh = 14,
    Nightfall = 15,
    ShopTease = 16,
    AutonomousAction = 17,
    Jealousy = 18,
    KissWhisper = 19,
    Count = 20,
};

const char* banter_event_key(BanterEvent ev) noexcept;
bool parse_banter_event_key(std::string_view key, BanterEvent& out_ev) noexcept;
bool parse_banter_event_and_mood_key(
    std::string_view key,
    BanterEvent& out_ev,
    SpouseEmotion& out_emotion,
    bool& out_has_mood) noexcept;
bool is_interactive_banter_event(BanterEvent ev) noexcept;

// Returns true for Crimson Desert GameState values at mode_mgr + 0x30 (verified from jump table 0x785328)
// that represent non-gameplay loading/menu/logout transitions (0=loading, 1=title, 2=characterselect,
// 3=gamedataloading, 5=logout), while keeping 4 (ingame-global), 6 (clientgameplaytemp), and 0xFF unsuppressed.
inline bool is_cutscene_suppressing_ui_mode(uint8_t ui_mode) noexcept {
    return ui_mode < 4u || ui_mode == 5u;
}

// Returns true while a cutscene/dialogue is active or inside its post-cutscene fade-in grace window.
inline bool is_cutscene_suppressed_window(
    bool active_now,
    uint64_t now_ms,
    uint64_t ended_ms,
    uint64_t grace_ms) noexcept {
    if (active_now) {
        return true;
    }
    if (ended_ms == 0 || grace_ms == 0 || now_ms < ended_ms) {
        return false;
    }
    return (now_ms - ended_ms) < grace_ms;
}

// Classifies an engine AIDialogTypeInfo name into a preferred BanterEvent bucket (or Count for general fallback).
BanterEvent classify_native_dialog_type_name(std::string_view type_name) noexcept;

struct BanterSection {
    std::vector<std::string> lines[static_cast<size_t>(BanterEvent::Count)];
    std::vector<std::string> mood_lines[static_cast<size_t>(BanterEvent::Count)][static_cast<size_t>(SpouseEmotion::Count)];
};

struct BanterPack {
    std::unordered_map<std::string, BanterSection> sections; // lowercased section name -> lines
};

struct BanterSelection {
    std::string text;
    BanterEvent effective_event = BanterEvent::Count;
    SpouseEmotion used_emotion = SpouseEmotion::Calm;
    bool used_mood_variant = false;
    size_t line_index = 0;
    bool valid = false;
};

BanterPack build_default_banter_pack();
std::string default_banter_ini_text();
BanterPack parse_banter_ini(const std::string& text);
// Fills missing default/witch event and mood pools in memory without touching disk or overriding user lines.
void merge_missing_default_banter_lines(BanterPack& pack);

// Loads NaxSpouseBanter.ini if present; otherwise creates it with the default pack.
bool load_or_create_banter_pack(const std::wstring& path, BanterPack& out_pack, bool& out_created);
bool reload_banter_pack(const std::wstring& path, BanterPack& out_pack);

// Selects a non-repeating line from the pack, checking:
// 1) [CharIdx_<char_idx>]
// 2) [Character_<spouse_name>]
// 3) [Witch] (when is_witch_spouse == true)
// 4) [Default]
// For each section tier, prefers mood-specific lines (<Event>.<Emotion>) before falling back to unsuffixed <Event>.
// Falls back to IdleFollow/IdleHome/Greeting for ManualBanter if no explicit ManualBanter lines exist.
class BanterScheduler {
public:
    BanterScheduler() noexcept { reset(); }

    void reset() noexcept;
    void set_pack(BanterPack pack);

    bool can_trigger(BanterEvent ev, uint64_t now_ms, uint32_t cooldown_sec) const noexcept;
    bool is_idle_due(uint64_t now_ms, uint32_t idle_interval_sec) const noexcept;

    BanterSelection pick_line(
        BanterEvent ev,
        uint16_t char_idx,
        std::string_view spouse_name,
        bool is_witch_spouse,
        bool is_following,
        uint64_t seed,
        SpouseEmotion emotion = SpouseEmotion::Calm,
        bool use_mood_variants = true) noexcept;

    void mark_triggered(BanterEvent ev, uint64_t now_ms) noexcept;

    // Computes a natural reading duration in milliseconds based on base duration and text length.
    static uint32_t compute_display_duration_ms(std::string_view text, uint32_t base_seconds) noexcept;

    const BanterPack& pack() const noexcept { return pack_; }

private:
    const std::vector<std::string>* resolve_pool(
        BanterEvent ev,
        uint16_t char_idx,
        std::string_view spouse_name,
        bool is_witch_spouse,
        SpouseEmotion emotion,
        bool use_mood_variants,
        bool& out_used_mood) const noexcept;

    BanterPack pack_{};
    uint64_t last_any_banter_ms_ = 0;
    uint64_t last_idle_banter_ms_ = 0;
    std::array<size_t, static_cast<size_t>(BanterEvent::Count)> last_index_by_event_{};
};

} // namespace nax::sj
