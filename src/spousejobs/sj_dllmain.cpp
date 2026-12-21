#include "sj_config.h"
#include "sj_game_api.h"

#include "../common/hotkey_chord.h"
#include "../common/logger.h"
#include "../common/ui_sound.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cwctype>
#include <string>
#include <vector>

namespace {

HMODULE g_self_module = nullptr;
std::atomic<bool> g_stop_requested{false};
std::atomic<nax::sj::SimulationTickFn> g_orig_tick_fn{nullptr};

std::wstring g_ini_path;
FILETIME g_ini_mtime{};
nax::sj::SpouseJobsConfig g_cfg{};
// Immortal heap singleton so ~SpouseJobsBridge() never calls WaitForSingleObject or destroys mutexes under Windows Loader Lock.
nax::sj::SpouseJobsBridge& g_bridge = *new nax::sj::SpouseJobsBridge();

uint64_t g_last_reload_check_ms = 0;
uint64_t g_last_catalog_attempt_ms = 0;
uint64_t g_last_guard_ms = 0;
bool g_in_tick = false;
bool g_tables_reconciled = false;
bool g_prev_menu_down = false;
bool g_prev_toggle_down = false;
bool g_prev_dump_down = false;
bool g_prev_summon_down = false;
bool g_prev_follow_down = false;
bool g_prev_banter_down = false;
bool g_prev_combat_mode_down = false;
bool g_prev_equip_weapon_down = false;
bool g_prev_ride_down = false;
bool g_prev_wardrobe_down = false;
bool g_prev_open_shop_down = false;
bool g_prev_kiss_down = false;
bool g_prev_esc_down = false;

int g_capture_active_slot = -1;
bool g_capture_prev_down[256] = {};
uint64_t g_post_capture_cooldown_until_ms = 0;

std::wstring to_lower_w(std::wstring s) {
    for (wchar_t& c : s) {
        c = static_cast<wchar_t>(std::towlower(c));
    }
    return s;
}

std::wstring get_module_path(HMODULE mod) {
    std::vector<wchar_t> buf(MAX_PATH);
    for (;;) {
        const DWORD len = GetModuleFileNameW(mod, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) return {};
        if (len < buf.size() - 1) return std::wstring(buf.data(), len);
        if (buf.size() >= 32768) return {};
        buf.resize(buf.size() * 2);
    }
}

std::wstring get_module_dir(HMODULE mod) {
    const std::wstring path = get_module_path(mod);
    if (path.empty()) return L".";
    const size_t slash = path.find_last_of(L"\\/");
    return (slash != std::wstring::npos) ? path.substr(0, slash) : L".";
}

bool is_game_host_process() {
    const std::wstring exe = to_lower_w(get_module_path(nullptr));
    const size_t slash = exe.find_last_of(L"\\/");
    const std::wstring base = (slash != std::wstring::npos) ? exe.substr(slash + 1) : exe;
    return base == L"crimsondesert.exe";
}

bool get_file_mtime(const std::wstring& path, FILETIME& out_ft) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
        return false;
    }
    out_ft = fad.ftLastWriteTime;
    return true;
}

bool is_current_process_foreground() noexcept {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

struct EnumMainWinCtx {
    DWORD pid = 0;
    bool found = false;
};

BOOL CALLBACK enum_main_game_win_proc(HWND hwnd, LPARAM lp) noexcept {
    auto* ctx = reinterpret_cast<EnumMainWinCtx*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != ctx->pid || !IsWindowVisible(hwnd)) {
        return TRUE;
    }
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((ex & WS_EX_TOOLWINDOW) != 0) {
        return TRUE;
    }
    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) {
        return TRUE;
    }
    if ((rc.right - rc.left) >= 320 && (rc.bottom - rc.top) >= 200) {
        ctx->found = true;
        return FALSE;
    }
    return TRUE;
}

bool has_visible_game_main_window() noexcept {
    EnumMainWinCtx ctx{};
    ctx.pid = GetCurrentProcessId();
    EnumWindows(&enum_main_game_win_proc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.found;
}

void sync_hotkeys() noexcept {
    g_prev_menu_down = nax::hk::is_chord_vk_down_async(g_cfg.hotkey_menu);
    g_prev_toggle_down = nax::hk::is_chord_vk_down_async(g_cfg.hotkey_toggle);
    g_prev_dump_down = nax::hk::is_chord_vk_down_async(g_cfg.hotkey_dump);
    g_prev_summon_down = nax::hk::is_chord_vk_down_async(g_cfg.hotkey_summon);
    g_prev_follow_down = nax::hk::is_chord_vk_down_async(g_cfg.hotkey_toggle_follow);
    g_prev_banter_down = nax::hk::is_chord_vk_down_async(g_cfg.hotkey_banter);
    g_prev_combat_mode_down = nax::hk::is_chord_vk_down_async(g_cfg.hotkey_toggle_combat_mode);
    g_prev_equip_weapon_down = nax::hk::is_chord_vk_down_async(g_cfg.hotkey_equip_weapon);
    g_prev_ride_down = nax::hk::is_chord_vk_down_async(g_cfg.hotkey_toggle_ride);
    g_prev_wardrobe_down = nax::hk::is_chord_vk_down_async(g_cfg.hotkey_wardrobe);
    g_prev_open_shop_down = nax::hk::is_chord_vk_down_async(g_cfg.hotkey_open_shop);
    g_prev_kiss_down = nax::hk::is_chord_vk_down_async(g_cfg.hotkey_kiss);
    g_prev_esc_down = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
}

bool poll_hub_hotkey_capture(uint64_t now_ms, bool& out_config_changed) noexcept {
    out_config_changed = false;
    const int cap_slot = g_bridge.is_wardrobe_overlay_visible() ? g_bridge.hub_capture_hotkey_slot() : -1;
    if (cap_slot < 0) {
        g_capture_active_slot = -1;
        return false;
    }
    if (g_capture_active_slot != cap_slot) {
        g_capture_active_slot = cap_slot;
        for (int vk = 1; vk < 255; ++vk) {
            g_capture_prev_down[vk] = (GetAsyncKeyState(vk) & 0x8000) != 0;
        }
        g_bridge.set_hub_live_capture_mods(nax::hk::current_async_modifiers());
        return true;
    }

    const uint32_t live_mods = nax::hk::current_async_modifiers();
    g_bridge.set_hub_live_capture_mods(live_mods);

    auto rising = [](int vk) -> bool {
        const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        const bool fired = down && !g_capture_prev_down[vk];
        g_capture_prev_down[vk] = down;
        return fired;
    };

    if (rising(VK_ESCAPE)) {
        g_bridge.finish_hub_hotkey_capture();
        g_capture_active_slot = -1;
        g_post_capture_cooldown_until_ms = now_ms + 250u;
        sync_hotkeys();
        return true;
    }

    if (live_mods == 0u && (rising(VK_BACK) || rising(VK_DELETE))) {
        if (nax::sj::assign_hub_hotkey_slot(g_cfg, cap_slot, 0u)) {
            out_config_changed = true;
        }
        g_bridge.finish_hub_hotkey_capture();
        g_capture_active_slot = -1;
        g_post_capture_cooldown_until_ms = now_ms + 250u;
        sync_hotkeys();
        return true;
    }

    for (int vk = 1; vk < 255; ++vk) {
        if (vk == VK_ESCAPE || vk == VK_BACK || (vk == VK_DELETE && live_mods == 0u) ||
            vk == VK_LBUTTON || vk == VK_RBUTTON || nax::hk::is_modifier_vk(static_cast<uint32_t>(vk))) {
            g_capture_prev_down[vk] = (GetAsyncKeyState(vk) & 0x8000) != 0;
            continue;
        }
        if (rising(vk)) {
            const uint32_t chord = nax::hk::make_chord(static_cast<uint32_t>(vk), live_mods);
            if (nax::sj::is_supported_hotkey(chord)) {
                if (nax::sj::assign_hub_hotkey_slot(g_cfg, cap_slot, chord)) {
                    out_config_changed = true;
                    g_bridge.finish_hub_hotkey_capture();
                    g_capture_active_slot = -1;
                    g_post_capture_cooldown_until_ms = now_ms + 250u;
                    sync_hotkeys();
                    if (g_cfg.audio_feedback) {
                        nax::play_ui_sound_async(nax::UiSoundKind::ToggleOn);
                    }
                    return true;
                }
                if (g_cfg.audio_feedback) {
                    nax::play_ui_sound_async(nax::UiSoundKind::ToggleOff);
                }
                return true;
            }
        }
    }
    return true;
}

bool consume_rising_edge(uint32_t chord, bool& prev_down) noexcept {
    return nax::hk::consume_chord_rising_edge_async(chord, prev_down);
}

bool maybe_hot_reload_config(uint64_t now_ms) {
    if (now_ms >= g_last_reload_check_ms && (now_ms - g_last_reload_check_ms) < 500) {
        return false;
    }
    g_last_reload_check_ms = now_ms;

    FILETIME ft{};
    if (!get_file_mtime(g_ini_path, ft)) return false;
    if (ft.dwLowDateTime == g_ini_mtime.dwLowDateTime && ft.dwHighDateTime == g_ini_mtime.dwHighDateTime) {
        return false;
    }

    nax::sj::SpouseJobsConfig reloaded = g_cfg;
    if (!nax::sj::reload_config_file(g_ini_path, reloaded)) {
        return false;
    }
    g_ini_mtime = ft;
    g_cfg = reloaded;
    sync_hotkeys();
    nax::Logger::instance().info(
        "Hot-reloaded NaxSpouseJobs.ini: Enabled=%d Witches=%d AllJobs=%d LiveGuard=%d Romance=%d FixPronouns=%d AffectionBuff=%d BuffSkill=%u SummonKey=%s",
        g_cfg.enabled ? 1 : 0,
        g_cfg.preserve_witches ? 1 : 0,
        g_cfg.preserve_all_job_npcs ? 1 : 0,
        g_cfg.live_dynamic_guard ? 1 : 0,
        g_cfg.enable_romance_interactions ? 1 : 0,
        g_cfg.fix_npc_pronouns ? 1 : 0,
        g_cfg.enable_affection_buff ? 1 : 0,
        g_cfg.affection_buff_skill_key,
        nax::sj::hotkey_name(g_cfg.hotkey_summon).c_str());
    return true;
}

struct ReentrancyGuard {
    bool& flag;
    explicit ReentrancyGuard(bool& f) : flag(f) { flag = true; }
    ~ReentrancyGuard() { flag = false; }
};

void __fastcall nax_sj_simulation_tick_hook(void* self, uint8_t active) {
    if (auto orig = g_orig_tick_fn.load(std::memory_order_acquire)) {
        orig(self, active);
    }

    if (g_stop_requested.load(std::memory_order_acquire) || g_in_tick) {
        return;
    }
    ReentrancyGuard guard(g_in_tick);

    const uint64_t now_ms = GetTickCount64();

    // 1. Hot-reload INI changes off the heavy path and reconcile CharacterInfo fallback tables when changed.
    bool needs_reconcile = !g_tables_reconciled;
    if (maybe_hot_reload_config(now_ms)) {
        needs_reconcile = true;
        g_bridge.push_hub_config_snapshot(g_cfg, true);
    }

    // 2. Drain any server-shard dynamic guard feedback.
    g_bridge.drain_server_feedback(g_cfg, now_ms);

    // 3. Process optional hotkeys while foreground (exact modifier match per bound chord).
    bool menu_pressed = false;
    bool summon_pressed = false;
    bool follow_pressed = false;
    bool banter_pressed = false;
    bool combat_mode_pressed = false;
    bool equip_weapon_pressed = false;
    bool ride_pressed = false;
    bool wardrobe_pressed = false;
    bool open_shop_pressed = false;
    bool open_sell_pressed = false;
    bool open_socket_add_pressed = false;
    bool open_socket_equip_pressed = false;
    bool open_socket_unequip_pressed = false;
    bool kiss_pressed = false;
    bool dump_pressed = false;
    if (is_current_process_foreground()) {
        bool capture_saved_cfg = false;
        const bool capturing = poll_hub_hotkey_capture(now_ms, capture_saved_cfg);
        if (capture_saved_cfg) {
            if (nax::sj::save_config_file(g_ini_path, g_cfg)) {
                get_file_mtime(g_ini_path, g_ini_mtime);
            }
            g_bridge.push_hub_config_snapshot(g_cfg, true);
        }
        const bool typing_search = g_bridge.is_wardrobe_overlay_visible() && g_bridge.is_wardrobe_search_focused();
        if (capturing || typing_search || now_ms < g_post_capture_cooldown_until_ms) {
            sync_hotkeys();
            g_prev_esc_down = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
        } else {
            if (consume_rising_edge(g_cfg.hotkey_menu, g_prev_menu_down)) {
                menu_pressed = true;
            }
            if (consume_rising_edge(g_cfg.hotkey_toggle, g_prev_toggle_down)) {
                g_cfg.enabled = !g_cfg.enabled;
                needs_reconcile = true;
                if (nax::sj::save_config_file(g_ini_path, g_cfg)) {
                    get_file_mtime(g_ini_path, g_ini_mtime);
                }
                g_bridge.push_hub_config_snapshot(g_cfg, true);
                if (g_cfg.audio_feedback) {
                    nax::play_ui_sound_async(g_cfg.enabled ? nax::UiSoundKind::ToggleOn : nax::UiSoundKind::ToggleOff);
                }
            }
            if (consume_rising_edge(g_cfg.hotkey_dump, g_prev_dump_down)) {
                dump_pressed = true;
            }
            if (consume_rising_edge(g_cfg.hotkey_summon, g_prev_summon_down)) {
                summon_pressed = true;
            }
            if (consume_rising_edge(g_cfg.hotkey_toggle_follow, g_prev_follow_down)) {
                follow_pressed = true;
            }
            if (consume_rising_edge(g_cfg.hotkey_banter, g_prev_banter_down)) {
                banter_pressed = true;
            }
            if (consume_rising_edge(g_cfg.hotkey_toggle_combat_mode, g_prev_combat_mode_down)) {
                combat_mode_pressed = true;
            }
            if (consume_rising_edge(g_cfg.hotkey_equip_weapon, g_prev_equip_weapon_down)) {
                equip_weapon_pressed = true;
            }
            if (consume_rising_edge(g_cfg.hotkey_toggle_ride, g_prev_ride_down)) {
                ride_pressed = true;
            }
            if (consume_rising_edge(g_cfg.hotkey_wardrobe, g_prev_wardrobe_down)) {
                wardrobe_pressed = true;
            }
            if (consume_rising_edge(g_cfg.hotkey_open_shop, g_prev_open_shop_down)) {
                open_shop_pressed = true;
            }
            if (consume_rising_edge(g_cfg.hotkey_kiss, g_prev_kiss_down)) {
                kiss_pressed = true;
            }
            const bool esc_down = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
            if (esc_down && !g_prev_esc_down && g_bridge.is_wardrobe_overlay_visible()) {
                g_bridge.hide_wardrobe_overlay();
            }
            g_prev_esc_down = esc_down;
        }
    } else {
        if (g_capture_active_slot >= 0) {
            g_bridge.finish_hub_hotkey_capture();
            g_capture_active_slot = -1;
        }
        sync_hotkeys();
    }

    // 4. Track world readiness and cleanly restore foreign CharacterInfo buffers when returning to main menu / exiting.
    bool world_ready = false;
    bool is_loading = false;
    bool left_world_cleanly = false;
    const bool in_world = g_bridge.update_world_readiness(now_ms, world_ready, is_loading, left_world_cleanly);
    if (left_world_cleanly) {
        g_bridge.restore_all_character_tables_quiesced();
        g_tables_reconciled = false;
    }

    // 5. Reconcile CharacterInfo + 0x208 static job interactions during save loading or while in-world
    // (never re-patching on the title/main menu so clean game exit always tears down original engine pointers).
    if (needs_reconcile && !left_world_cleanly && (is_loading || in_world)) {
        const bool throttle_ok = g_tables_reconciled ||
            g_last_catalog_attempt_ms == 0 ||
            (now_ms >= g_last_catalog_attempt_ms && (now_ms - g_last_catalog_attempt_ms) >= 1000u);
        if (throttle_ok) {
            g_last_catalog_attempt_ms = now_ms;
            nax::sj::ReconcileSummary summary{};
            if (g_bridge.reconcile_character_tables(g_cfg, !in_world, summary)) {
                g_bridge.sync_romance_settings(g_cfg);
                g_tables_reconciled = true;
            }
        }
    }

    // 6. Run periodic Tier 1 live guard, Summon/Follow/Banter hotkeys, and ambient banter only while world is settled.
    if (!world_ready || active == 0) {
        g_bridge.clear_banter_overlay();
        g_bridge.hide_wardrobe_overlay();
        return;
    }
    static uint64_t g_last_cutscene_poll_ms = 0;
    if (g_last_cutscene_poll_ms == 0 || (now_ms >= g_last_cutscene_poll_ms && (now_ms - g_last_cutscene_poll_ms) >= 100u)) {
        g_last_cutscene_poll_ms = now_ms;
        g_bridge.update_cutscene_suppression(now_ms);
    }
    if (g_bridge.is_logout_ui_mode()) {
        g_bridge.clear_banter_overlay();
        g_bridge.hide_wardrobe_overlay();
        return;
    }
    if (menu_pressed) {
        g_bridge.toggle_hub_overlay(g_cfg);
        if (g_cfg.audio_feedback) {
            nax::play_ui_sound_async(nax::UiSoundKind::ActionSweep);
        }
    }
    if (wardrobe_pressed) {
        g_bridge.toggle_wardrobe_overlay(g_cfg);
        if (g_cfg.audio_feedback) {
            nax::play_ui_sound_async(nax::UiSoundKind::ActionSweep);
        }
    }

    static uint64_t g_last_wardrobe_ms = 0;
    if (g_last_wardrobe_ms == 0 || (now_ms >= g_last_wardrobe_ms && (now_ms - g_last_wardrobe_ms) >= 50u)) {
        g_last_wardrobe_ms = now_ms;
        bool hub_cfg_changed = false;
        const bool prev_combat_enabled = g_cfg.enable_spouse_combat;
        const auto prev_combat_mode = g_cfg.spouse_combat_mode;
        const bool prev_sync_aggro = g_cfg.sync_player_aggro_in_fight_mode;
        std::vector<nax::sj::HubActionId> hub_actions;
        g_bridge.update_wardrobe(g_cfg, now_ms, hub_cfg_changed, hub_actions);
        if (hub_cfg_changed) {
            if (nax::sj::save_config_file(g_ini_path, g_cfg)) {
                get_file_mtime(g_ini_path, g_ini_mtime);
            }
            sync_hotkeys();
            nax::sj::ReconcileSummary summary{};
            if (g_bridge.reconcile_character_tables(g_cfg, false, summary)) {
                g_bridge.sync_romance_settings(g_cfg);
            }
            if (g_cfg.enabled &&
                (prev_combat_enabled != g_cfg.enable_spouse_combat ||
                 prev_combat_mode != g_cfg.spouse_combat_mode ||
                 prev_sync_aggro != g_cfg.sync_player_aggro_in_fight_mode)) {
                g_bridge.request_sync_spouse_combat(g_cfg, now_ms);
            }
            g_bridge.push_hub_config_snapshot(g_cfg, true);
        }
        for (const auto act : hub_actions) {
            switch (act) {
                case nax::sj::HubActionId::SummonSpouse: summon_pressed = true; break;
                case nax::sj::HubActionId::ToggleFollow: follow_pressed = true; break;
                case nax::sj::HubActionId::ToggleCombatMode: combat_mode_pressed = true; break;
                case nax::sj::HubActionId::ToggleRide: ride_pressed = true; break;
                case nax::sj::HubActionId::TriggerBanter: banter_pressed = true; break;
                case nax::sj::HubActionId::EquipWeapon: equip_weapon_pressed = true; break;
                case nax::sj::HubActionId::DumpStatus: dump_pressed = true; break;
                case nax::sj::HubActionId::OpenSpouseShop: open_shop_pressed = true; break;
                case nax::sj::HubActionId::OpenSpouseSellShop: open_sell_pressed = true; break;
                case nax::sj::HubActionId::OpenWitchSocketAdd: open_socket_add_pressed = true; break;
                case nax::sj::HubActionId::OpenWitchSocketEquip: open_socket_equip_pressed = true; break;
                case nax::sj::HubActionId::OpenWitchSocketUnequip: open_socket_unequip_pressed = true; break;
                case nax::sj::HubActionId::KissSpouse: kiss_pressed = true; break;
            }
        }
    }

    if (dump_pressed) {
        g_bridge.dump_diagnostics(g_cfg);
        if (g_cfg.audio_feedback) {
            nax::play_ui_sound_async(nax::UiSoundKind::ActionSweep);
        }
    }
    if (summon_pressed && g_cfg.enabled) {
        if (g_bridge.request_summon_spouse(g_cfg.auto_follow_on_summon, now_ms) && g_cfg.audio_feedback) {
            nax::play_ui_sound_async(nax::UiSoundKind::ActionSweep);
        }
    }
    if (follow_pressed && g_cfg.enabled) {
        if (g_bridge.request_toggle_spouse_follow(now_ms) && g_cfg.audio_feedback) {
            nax::play_ui_sound_async(nax::UiSoundKind::ToggleOn);
        }
    }
    if (banter_pressed && g_cfg.enabled) {
        g_bridge.trigger_manual_banter(g_cfg, now_ms);
    }
    if (combat_mode_pressed && g_cfg.enabled && g_cfg.enable_spouse_combat) {
        g_cfg.spouse_combat_mode = (g_cfg.spouse_combat_mode == nax::sj::SpouseCombatMode::Fight)
            ? nax::sj::SpouseCombatMode::Passive
            : nax::sj::SpouseCombatMode::Fight;
        if (nax::sj::save_config_file(g_ini_path, g_cfg)) {
            get_file_mtime(g_ini_path, g_ini_mtime);
        }
        nax::sj::ReconcileSummary summary{};
        if (g_bridge.reconcile_character_tables(g_cfg, false, summary)) {
            g_bridge.sync_romance_settings(g_cfg);
        }
        nax::Logger::instance().info("ToggleSpouseCombatMode: switched to %s.",
            g_cfg.spouse_combat_mode == nax::sj::SpouseCombatMode::Passive ? "Passive (Stay Out of Fights)" : "Fight (Fight Together)");
        g_bridge.request_sync_spouse_combat(g_cfg, now_ms);
        g_bridge.push_hub_config_snapshot(g_cfg, true);
        if (g_cfg.audio_feedback) {
            nax::play_ui_sound_async(g_cfg.spouse_combat_mode == nax::sj::SpouseCombatMode::Fight
                ? nax::UiSoundKind::ToggleOn : nax::UiSoundKind::ToggleOff);
        }
    }
    if (equip_weapon_pressed && g_cfg.enabled && g_cfg.enable_spouse_combat) {
        if (g_bridge.request_equip_spouse_weapon(g_cfg, now_ms, true) && g_cfg.audio_feedback) {
            nax::play_ui_sound_async(nax::UiSoundKind::ActionSweep);
        }
    }
    if (ride_pressed && g_cfg.enabled && g_cfg.enable_ride_together) {
        if (g_bridge.request_toggle_spouse_ride(now_ms) && g_cfg.audio_feedback) {
            nax::play_ui_sound_async(nax::UiSoundKind::ToggleOn);
        }
    }
    if (open_shop_pressed && g_cfg.enabled) {
        if (g_bridge.request_open_spouse_service(nax::sj::SpouseServiceKind::BuyShop, g_cfg, now_ms) && g_cfg.audio_feedback) {
            nax::play_ui_sound_async(nax::UiSoundKind::ActionSweep);
        }
    }
    if (open_sell_pressed && g_cfg.enabled) {
        if (g_bridge.request_open_spouse_service(nax::sj::SpouseServiceKind::SellShop, g_cfg, now_ms) && g_cfg.audio_feedback) {
            nax::play_ui_sound_async(nax::UiSoundKind::ActionSweep);
        }
    }
    if (open_socket_add_pressed && g_cfg.enabled) {
        if (g_bridge.request_open_spouse_service(nax::sj::SpouseServiceKind::SocketAdd, g_cfg, now_ms) && g_cfg.audio_feedback) {
            nax::play_ui_sound_async(nax::UiSoundKind::ActionSweep);
        }
    }
    if (open_socket_equip_pressed && g_cfg.enabled) {
        if (g_bridge.request_open_spouse_service(nax::sj::SpouseServiceKind::SocketEquip, g_cfg, now_ms) && g_cfg.audio_feedback) {
            nax::play_ui_sound_async(nax::UiSoundKind::ActionSweep);
        }
    }
    if (open_socket_unequip_pressed && g_cfg.enabled) {
        if (g_bridge.request_open_spouse_service(nax::sj::SpouseServiceKind::SocketUnequip, g_cfg, now_ms) && g_cfg.audio_feedback) {
            nax::play_ui_sound_async(nax::UiSoundKind::ActionSweep);
        }
    }
    if (kiss_pressed && g_cfg.enabled && g_cfg.enable_real_lip_kiss && !g_bridge.is_cutscene_suppressed_now()) {
        if (g_bridge.request_kiss_spouse(g_cfg, now_ms) && g_cfg.audio_feedback) {
            nax::play_ui_sound_async(nax::UiSoundKind::ActionSweep);
        }
    }
    if (!g_bridge.is_cutscene_suppressed_now()) {
        g_bridge.update_lip_kiss(g_cfg, now_ms);
    }
    g_bridge.update_witch_spell_vfx_tick(g_cfg, now_ms);
    static uint64_t g_last_pronoun_ms = 0;
    if (g_last_pronoun_ms == 0 || (now_ms >= g_last_pronoun_ms && (now_ms - g_last_pronoun_ms) >= 200u)) {
        g_last_pronoun_ms = now_ms;
        g_bridge.update_npc_pronouns(g_cfg, now_ms);
    }
    if (g_last_guard_ms == 0 || (now_ms - g_last_guard_ms) >= 1000u) {
        g_last_guard_ms = now_ms;
        g_bridge.run_live_dynamic_guard(g_cfg, now_ms);
        g_bridge.update_spouse_combat_and_mount(g_cfg, now_ms);
        g_bridge.update_mind(g_cfg, now_ms);
        g_bridge.update_banter(g_cfg, now_ms);
    }
}

DWORD WINAPI bootstrap_thread(LPVOID param) {
    HMODULE thread_ref = reinterpret_cast<HMODULE>(param);

    if (!is_game_host_process()) {
        if (thread_ref) {
            FreeLibraryAndExitThread(thread_ref, 0);
        }
        return 0;
    }

    const std::wstring dir = get_module_dir(g_self_module);
    g_ini_path = dir + L"\\NaxSpouseJobs.ini";
    const std::wstring log_path = dir + L"\\NaxSpouseJobs.log";

    nax::Logger::instance().init(log_path, "Nax-SpouseJobs");
    nax::Logger::instance().info("Nax-SpouseJobs v2.1.0 initializing inside CrimsonDesert.exe (PID=%lu)...",
        GetCurrentProcessId());

    const auto cfg_status = nax::sj::load_or_create_config_file(g_ini_path, g_cfg);
    if (cfg_status == nax::sj::ConfigLoadStatus::Loaded || cfg_status == nax::sj::ConfigLoadStatus::Created) {
        get_file_mtime(g_ini_path, g_ini_mtime);
    }
    nax::Logger::instance().info(
        "Config ready: Enabled=%d PreserveWitches=%d PreserveAllJobNpcs=%d LiveDynamicGuard=%d Romance=%d AffectionBuff=%d BuffSkill=%u ToggleKey=%s DumpKey=%s SummonKey=%s",
        g_cfg.enabled ? 1 : 0,
        g_cfg.preserve_witches ? 1 : 0,
        g_cfg.preserve_all_job_npcs ? 1 : 0,
        g_cfg.live_dynamic_guard ? 1 : 0,
        g_cfg.enable_romance_interactions ? 1 : 0,
        g_cfg.enable_affection_buff ? 1 : 0,
        g_cfg.affection_buff_skill_key,
        nax::sj::hotkey_name(g_cfg.hotkey_toggle).c_str(),
        nax::sj::hotkey_name(g_cfg.hotkey_dump).c_str(),
        nax::sj::hotkey_name(g_cfg.hotkey_summon).c_str());

    // Grace delay so DRM startup and sibling ASI plugins settle cleanly.
    for (int i = 0; i < 25 && !g_stop_requested.load(std::memory_order_acquire); ++i) {
        Sleep(100);
    }
    if (g_stop_requested.load(std::memory_order_acquire)) {
        g_bridge.flush_mind_state(GetTickCount64(), true);
    g_bridge.shutdown_wardrobe_ui();
    g_bridge.shutdown_banter_ui();
    nax::Logger::instance().shutdown();
        if (thread_ref) {
            FreeLibraryAndExitThread(thread_ref, 0);
        }
        return 0;
    }

    const uintptr_t exe_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!g_bridge.initialize(exe_base)) {
        nax::Logger::instance().error("Symbol resolution failed; Nax-SpouseJobs remains idle.");
        g_bridge.flush_mind_state(GetTickCount64(), true);
    g_bridge.shutdown_wardrobe_ui();
    g_bridge.shutdown_banter_ui();
    nax::Logger::instance().shutdown();
        if (thread_ref) {
            FreeLibraryAndExitThread(thread_ref, 0);
        }
        return 0;
    }

    // Pin module before installing the simulation-thread heap vtable hook.
    HMODULE pinned_mod = nullptr;
    if (!GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(&nax_sj_simulation_tick_hook),
            &pinned_mod)) {
        nax::Logger::instance().error("Failed to pin NaxSpouseJobs.asi before hooking (err=%lu).", GetLastError());
        g_bridge.flush_mind_state(GetTickCount64(), true);
    g_bridge.shutdown_wardrobe_ui();
    g_bridge.shutdown_banter_ui();
    nax::Logger::instance().shutdown();
        if (thread_ref) {
            FreeLibraryAndExitThread(thread_ref, 0);
        }
        return 0;
    }

    sync_hotkeys();
    g_bridge.init_banter(dir + L"\\NaxSpouseBanter.ini");
    g_bridge.init_wardrobe(dir + L"\\NaxSpouseOutfits.ini");
    g_bridge.init_mind(dir + L"\\NaxSpouseMind.ini");

    bool logged_ready = false;
    bool seen_game_hwnd = false;
    bool tearing_down_on_window_close = false;
    while (!g_stop_requested.load(std::memory_order_acquire)) {
        if (!logged_ready) {
            if (g_bridge.ensure_tick_vtable_hook(&nax_sj_simulation_tick_hook, g_orig_tick_fn)) {
                logged_ready = true;
                nax::Logger::instance().info("Nax-SpouseJobs active (zero code patches).");
                nax::Logger::instance().flush();
            } else {
                nax::Logger::instance().flush_if_dirty();
                Sleep(250);
                continue;
            }
        }
        const bool has_win = has_visible_game_main_window();
        if (has_win) {
            seen_game_hwnd = true;
        } else if (seen_game_hwnd) {
            nax::Logger::instance().info("Main game window closed; shutting down overlay threads cleanly.");
            nax::Logger::instance().flush();
            g_stop_requested.store(true, std::memory_order_release);
            g_bridge.notify_shutdown();
            tearing_down_on_window_close = true;
            break;
        }
        nax::Logger::instance().flush_if_dirty();
        Sleep(1000);
    }

    g_bridge.flush_mind_state(GetTickCount64(), true);
    g_bridge.shutdown_wardrobe_ui();
    g_bridge.shutdown_banter_ui();
    nax::Logger::instance().shutdown();
    if (!tearing_down_on_window_close && thread_ref) {
        FreeLibraryAndExitThread(thread_ref, 0);
    }
    return 0;
}

} // namespace

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID lpv_reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self_module = mod;
        DisableThreadLibraryCalls(mod);

        HMODULE thread_ref = nullptr;
        if (GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                reinterpret_cast<LPCWSTR>(&DllMain),
                &thread_ref)) {
            HANDLE h = CreateThread(nullptr, 0, bootstrap_thread, thread_ref, 0, nullptr);
            if (h) {
                CloseHandle(h);
            }
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        g_stop_requested.store(true, std::memory_order_release);
        if (lpv_reserved != nullptr) {
            // Process is terminating under Windows Loader Lock after other threads may have been halted mid-lock;
            // perform only lock-free atomic disarms so ExitProcess can never hang on spinlocks or audio teardown.
            g_bridge.notify_process_detach_lockfree();
            return TRUE;
        }
        g_bridge.notify_shutdown();
    }
    return TRUE;
}
