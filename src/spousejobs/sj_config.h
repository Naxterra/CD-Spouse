#pragma once

#include <cstdint>
#include <string>

namespace nax::sj {

struct SpouseJobsConfig {
    bool enabled = true;
    bool preserve_witches = true;
    bool preserve_all_job_npcs = true;
    bool live_dynamic_guard = true;
    bool audio_feedback = true;
    bool enable_romance_interactions = true;
    bool enable_companion_orders = true;
    bool fix_npc_pronouns = true;
    bool auto_follow_on_summon = true;
    bool enable_affection_buff = true;
    uint32_t affection_buff_skill_key = 10030u;
    uint32_t affection_buff_cooldown_seconds = 5u;
    std::string extra_spouse_interactions;
    bool enable_banter = true;
    bool enable_native_voice_barks = true;
    bool enable_custom_banter = true;
    uint32_t banter_cooldown_seconds = 25u;
    uint32_t idle_banter_interval_seconds = 90u;
    uint32_t banter_subtitle_duration_seconds = 6u;
    uint32_t banter_subtitle_opacity = 225u;
    uint32_t banter_subtitle_bottom_offset_px = 110u;
    uint32_t hotkey_toggle = 0;        // None by default (no collision with sibling plugins)
    uint32_t hotkey_dump = 0;          // None by default
    uint32_t hotkey_summon = 0;        // None by default (no collision with sibling plugins)
    uint32_t hotkey_toggle_follow = 0; // None by default (toggles native Party Follow & Combat companion mode)
    uint32_t hotkey_banter = 0;        // None by default (triggers on-demand spouse banter)
};

enum class ConfigLoadStatus {
    Loaded,
    Created,
    FailedToWriteDefault,
};

SpouseJobsConfig default_config() noexcept;
SpouseJobsConfig clamp_config(SpouseJobsConfig cfg) noexcept;
SpouseJobsConfig parse_config_text(const std::string& text);
std::string serialize_config(const SpouseJobsConfig& cfg);

ConfigLoadStatus load_or_create_config_file(const std::wstring& path, SpouseJobsConfig& out_cfg);
bool reload_config_file(const std::wstring& path, SpouseJobsConfig& out_cfg);
bool save_config_file(const std::wstring& path, const SpouseJobsConfig& cfg);

uint32_t parse_hotkey_value(const std::string& raw, uint32_t fallback) noexcept;
std::string hotkey_name(uint32_t vk);
bool is_supported_hotkey(uint32_t vk) noexcept;

} // namespace nax::sj
