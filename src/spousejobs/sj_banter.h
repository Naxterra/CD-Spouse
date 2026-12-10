#pragma once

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
    Count = 9,
};

const char* banter_event_key(BanterEvent ev) noexcept;
bool parse_banter_event_key(std::string_view key, BanterEvent& out_ev) noexcept;
bool is_interactive_banter_event(BanterEvent ev) noexcept;

// Classifies an engine AIDialogTypeInfo name into a preferred BanterEvent bucket (or Count for general fallback).
BanterEvent classify_native_dialog_type_name(std::string_view type_name) noexcept;

struct BanterSection {
    std::vector<std::string> lines[static_cast<size_t>(BanterEvent::Count)];
};

struct BanterPack {
    std::unordered_map<std::string, BanterSection> sections; // lowercased section name -> lines
};

struct BanterSelection {
    std::string text;
    size_t line_index = 0;
    bool valid = false;
};

BanterPack build_default_banter_pack();
std::string default_banter_ini_text();
BanterPack parse_banter_ini(const std::string& text);

// Loads NaxSpouseBanter.ini if present; otherwise creates it with the default pack.
bool load_or_create_banter_pack(const std::wstring& path, BanterPack& out_pack, bool& out_created);
bool reload_banter_pack(const std::wstring& path, BanterPack& out_pack);

// Selects a non-repeating line from the pack, checking:
// 1) [CharIdx_<char_idx>]
// 2) [Character_<spouse_name>]
// 3) [Witch] (when is_witch_spouse == true)
// 4) [Default]
// Falls back to IdleFollow/IdleHome/Greeting for ManualBanter if no explicit ManualBanter lines exist.
class BanterScheduler {
public:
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
        uint64_t seed) noexcept;

    void mark_triggered(BanterEvent ev, uint64_t now_ms) noexcept;

    // Computes a natural reading duration in milliseconds based on base duration and text length.
    static uint32_t compute_display_duration_ms(std::string_view text, uint32_t base_seconds) noexcept;

    const BanterPack& pack() const noexcept { return pack_; }

private:
    const std::vector<std::string>* resolve_pool(
        BanterEvent ev,
        uint16_t char_idx,
        std::string_view spouse_name,
        bool is_witch_spouse) const noexcept;

    BanterPack pack_{};
    uint64_t last_any_banter_ms_ = 0;
    uint64_t last_idle_banter_ms_ = 0;
    size_t last_index_by_event_[static_cast<size_t>(BanterEvent::Count)] = {
        SIZE_MAX, SIZE_MAX, SIZE_MAX, SIZE_MAX, SIZE_MAX, SIZE_MAX, SIZE_MAX, SIZE_MAX, SIZE_MAX
    };
};

} // namespace nax::sj
