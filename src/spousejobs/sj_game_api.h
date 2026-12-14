#pragma once

#include "sj_banter.h"
#include "sj_config.h"
#include "sj_kiss.h"
#include "sj_mind.h"
#include "sj_model.h"
#include "sj_subtitle_overlay.h"
#include "sj_wardrobe.h"
#include "sj_wardrobe_overlay.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace nax::sj {

using SimulationTickFn = void(__fastcall*)(void* self, uint8_t active);

struct ResolvedSpouseSymbols {
    uintptr_t module_base = 0;
    uint32_t image_size = 0;
    uintptr_t code_base = 0;
    size_t code_size = 0;

    void** g_game_client = nullptr;
    void** g_client_net = nullptr;
    void** g_char_info_mgr = nullptr;
    void** g_interaction_info_mgr = nullptr;
    void** g_npc_info_mgr = nullptr;
    void** g_store_info_mgr = nullptr;

    uintptr_t fn_actor_read_lock = 0;
    uintptr_t fn_actor_write_lock = 0;
    uintptr_t fn_actor_write_unlock = 0;
    uintptr_t fn_get_living_together_entry = 0;
    uintptr_t fn_dyn_interaction_grow = 0;
    uintptr_t g_empty_pa_string_sentinel = 0;

    // Optional server-worker-shard symbols for Tier 1 dynamic interaction mirroring.
    void*** g_server_actor_mgr = nullptr;
    uintptr_t fn_find_actor_by_key = 0;
    uintptr_t fn_actor_ref_release = 0;
    uintptr_t actor_ref_dtor_vt = 0;
    uintptr_t fn_get_troc_handler_mgr = 0;
    uint32_t* g_troc_handler_table_ver = nullptr;
    uintptr_t fn_find_troc_handler = 0;
    void** g_server_net = nullptr;
    uintptr_t fn_alloc_server_timer_task = 0;
    uintptr_t fn_post_server_timer_packet = 0;

    // Optional romance / summon / affection-buff symbols (zero code patches).
    void** g_skill_info_mgr = nullptr;
    void** g_l10n_mgr = nullptr;
    uintptr_t fn_get_active_living_together_entry = 0;
    uintptr_t fn_spawn_or_unspawn_living_together_npc = 0;
    uintptr_t fn_apply_self_skill = 0;

    // Optional native voiced bark symbols (zero code patches).
    void** g_ai_dialog_type_mgr = nullptr;
    void** g_world_mgr = nullptr;
    uintptr_t fn_find_ai_dialog_entries = 0;
    uintptr_t fn_play_ai_dialog = 0;

    // Optional v1.5.0 Spouse Combat, Weapon Equip, and Riding Together symbols (zero code patches).
    void** g_item_info_mgr = nullptr;
    uintptr_t fn_clear_aggro_a = 0;
    uintptr_t fn_clear_aggro_b = 0;
    uintptr_t fn_copy_aggro = 0;
    void** g_vehicle_info_mgr = nullptr;
    uintptr_t fn_ride_on_init = 0;
    uintptr_t fn_ride_on_execute = 0;
    uintptr_t fn_vehicle_ride_off = 0;

    // v1.9.0 ClientField proximity list offsets, RideStatInfo lookup, and OnPartyJoin_Follow AI event symbols.
    uint32_t prox_entries_off = 0x2F8;
    uint32_t prox_count_off = 0x300;
    uint32_t prox_ready_off = 0x308;
    uintptr_t fn_get_actor_ride_stat_idx = 0;
    void** g_ride_stat_info_mgr = nullptr;
    uintptr_t fn_get_ride_stat_info = 0;
    uintptr_t g_ai_event_on_party_join_follow = 0;
    uintptr_t fn_make_ai_event_key = 0;
    uintptr_t fn_init_ai_event_payload = 0;
    uintptr_t fn_send_actor_ai_event = 0;

    // Optional v1.6.0 Spouse Wardrobe (AppearanceTableLoader + CharacterPartManager::changePartPrefabs, zero code patches).
    void** g_appearance_mgr = nullptr;
    uintptr_t fn_change_part_prefabs = 0;
    uintptr_t g_empty_part_opt_sentinel = 0;
    // Optional v1.9.12 ItemInfo -> Icon + Localized English Name -> PartPrefab enrichment (read-only InfoMgr tables).
    void** g_icon_info_mgr = nullptr;
    void** g_item_part_mgr = nullptr;

    // Optional v1.9.1 Marital condition vtables (ConditionData_CheckMaritalState / ConditionData_HasLivingTogether).
    uintptr_t vt_check_marital_state = 0;
    uintptr_t vt_has_living_together = 0;

    // Optional v1.9.5+ Native Store & Witch Workshop UI opening symbols (UIMode + OpenUIFromItem +0xA60 + ActivateView +0xA58 + StageChartUIControl +0xA48, zero code patches).
    void** g_ui_mgr = nullptr;
    void** g_ui_mode_holder = nullptr;
    uintptr_t fn_set_ui_mode = 0;
    uintptr_t fn_open_ui_from_item = 0;
    uintptr_t fn_activate_ui_view_notify = 0;
    uintptr_t fn_ui_open_event_notify = 0;
    uintptr_t fn_store_open_thunk = 0;
    uintptr_t fn_npc_buy_store_on_open = 0;
    uintptr_t fn_npc_sell_store_on_open = 0;
    uintptr_t fn_item_socket_on_open = 0;
    uintptr_t fn_is_ui_view_open = 0;

    // Optional v1.9.3 LoadingManager state layout (verified +0x254, terminal=25 in v2.07.01).
    uint32_t loading_state_offset = 0x254u;
    uint8_t loading_terminal_state = 25u;

    // Optional v1.10.0 Real Lip-to-Lip Kiss PoseModifier + Skeleton Bone API (zero code patches).
    uintptr_t fn_find_bone_by_hash = 0;
    uintptr_t fn_get_bone_ptr = 0;
    uintptr_t fn_get_bone_transform = 0;
    uintptr_t fn_set_bone_transform = 0;
    uintptr_t vt_pose_modifier_lookat = 0;
    uintptr_t vt_pose_modifier_eyeblink = 0;
    uint32_t scene_pose_mod_mgr_offset = 0u;

    // Optional v1.13.0 Companion Mind read-only world/HP sensors (zero code patches).
    uintptr_t g_time_offset = 0;
    uintptr_t fn_get_tick_time = 0;
    void** g_stat_config = nullptr;
    uintptr_t fn_get_current_stat = 0;
    uintptr_t fn_get_max_stat = 0;
    uintptr_t fn_get_actor_weather = 0;
    void** g_client_time_holder = nullptr;
    uintptr_t fn_get_ingame_time = 0;

    // Optional read-only GameState loading/menu suppression sensor (mode_mgr + 0x30, verified from 0x785328: 4=ingame-global).
    uint32_t ui_mode_current_offset = 0x30u;
    bool ui_mode_layout_verified = false;

    bool can_patch_char_tables() const noexcept {
        return g_game_client != nullptr &&
               g_char_info_mgr != nullptr &&
               g_interaction_info_mgr != nullptr &&
               g_npc_info_mgr != nullptr &&
               g_store_info_mgr != nullptr;
    }

    bool can_run_live_dynamic_guard() const noexcept {
        return can_patch_char_tables() &&
               g_client_net != nullptr &&
               fn_actor_read_lock != 0 &&
               fn_actor_write_lock != 0 &&
               fn_actor_write_unlock != 0 &&
               fn_get_living_together_entry != 0 &&
               fn_dyn_interaction_grow != 0 &&
               g_empty_pa_string_sentinel != 0;
    }

    bool can_dispatch_server_dynamic_guard() const noexcept {
        return can_run_live_dynamic_guard() &&
               g_server_actor_mgr != nullptr &&
               fn_find_actor_by_key != 0 &&
               fn_actor_ref_release != 0 &&
               actor_ref_dtor_vt != 0 &&
               fn_get_troc_handler_mgr != 0 &&
               g_troc_handler_table_ver != nullptr &&
               fn_find_troc_handler != 0 &&
               g_server_net != nullptr &&
               fn_alloc_server_timer_task != 0 &&
               fn_post_server_timer_packet != 0;
    }

    bool can_summon_spouse() const noexcept {
        return can_dispatch_server_dynamic_guard() &&
               fn_get_active_living_together_entry != 0 &&
               fn_spawn_or_unspawn_living_together_npc != 0;
    }

    bool can_apply_affection_buff() const noexcept {
        return can_dispatch_server_dynamic_guard() &&
               g_skill_info_mgr != nullptr &&
               fn_get_active_living_together_entry != 0 &&
               fn_apply_self_skill != 0;
    }

    bool can_play_native_voice_barks() const noexcept {
        return g_game_client != nullptr &&
               g_ai_dialog_type_mgr != nullptr &&
               g_world_mgr != nullptr &&
               fn_find_ai_dialog_entries != 0 &&
               fn_play_ai_dialog != 0;
    }

    bool can_equip_spouse_weapon() const noexcept {
        return can_dispatch_server_dynamic_guard() &&
               fn_get_active_living_together_entry != 0 &&
               g_item_info_mgr != nullptr;
    }

    bool can_control_spouse_combat() const noexcept {
        return can_dispatch_server_dynamic_guard() &&
               fn_get_active_living_together_entry != 0 &&
               fn_clear_aggro_a != 0 &&
               fn_clear_aggro_b != 0 &&
               fn_copy_aggro != 0;
    }

    bool can_ride_together() const noexcept {
        return can_dispatch_server_dynamic_guard() &&
               fn_get_active_living_together_entry != 0 &&
               g_vehicle_info_mgr != nullptr &&
               g_ride_stat_info_mgr != nullptr &&
               fn_get_actor_ride_stat_idx != 0 &&
               fn_get_ride_stat_info != 0;
    }

    bool can_customize_spouse_wardrobe() const noexcept {
        return g_game_client != nullptr &&
               g_char_info_mgr != nullptr &&
               g_appearance_mgr != nullptr &&
               fn_change_part_prefabs != 0 &&
               g_empty_pa_string_sentinel != 0 &&
               g_empty_part_opt_sentinel != 0 &&
               fn_actor_read_lock != 0 &&
               fn_get_living_together_entry != 0;
    }

    bool can_open_spouse_shop() const noexcept {
        return g_game_client != nullptr &&
               g_ui_mgr != nullptr &&
               g_ui_mode_holder != nullptr &&
               fn_set_ui_mode != 0 &&
               fn_open_ui_from_item != 0 &&
               fn_ui_open_event_notify != 0 &&
               fn_store_open_thunk != 0 &&
               fn_npc_buy_store_on_open != 0 &&
               fn_actor_read_lock != 0 &&
               fn_get_living_together_entry != 0;
    }

    bool can_open_spouse_sell_shop() const noexcept {
        return can_open_spouse_shop() && fn_npc_sell_store_on_open != 0;
    }

    bool can_open_witch_workshop() const noexcept {
        return can_open_spouse_shop() && fn_item_socket_on_open != 0;
    }

    bool can_run_real_lip_kiss() const noexcept {
        return g_game_client != nullptr &&
               fn_actor_read_lock != 0 &&
               fn_get_living_together_entry != 0 &&
               fn_find_bone_by_hash != 0 &&
               fn_get_bone_ptr != 0 &&
               fn_get_bone_transform != 0 &&
               fn_set_bone_transform != 0 &&
               vt_pose_modifier_lookat != 0 &&
               vt_pose_modifier_eyeblink != 0 &&
               scene_pose_mod_mgr_offset >= 0x100u &&
               scene_pose_mod_mgr_offset <= 0x1000u;
    }

    bool can_read_actor_hp() const noexcept {
        return g_time_offset != 0 &&
               fn_get_tick_time != 0 &&
               g_stat_config != nullptr &&
               fn_get_current_stat != 0 &&
               fn_get_max_stat != 0 &&
               fn_actor_read_lock != 0;
    }

    bool can_read_actor_weather() const noexcept {
        return fn_get_actor_weather != 0;
    }

    bool can_read_ingame_time() const noexcept {
        return g_client_time_holder != nullptr && fn_get_ingame_time != 0;
    }

    bool can_detect_cutscene() const noexcept {
        return g_ui_mode_holder != nullptr && ui_mode_layout_verified;
    }
};

enum class SpouseServiceKind : uint8_t {
    BuyShop = 0,
    SellShop = 1,
    SocketAdd = 2,
    SocketEquip = 3,
    SocketUnequip = 4,
};

struct PatchedVehicleSeatEntry {
    uint16_t vehicle_idx = kInvalidIndex16;
    uint8_t* vehicle_info_ptr = nullptr;
    uint8_t* orig_ptr = nullptr;
    uint32_t orig_count = 0;
    uint32_t orig_cap = 0;
    uint8_t* active_ptr = nullptr;
    uint32_t active_cap = 0;
    bool uses_foreign_buffer = false;
    bool is_patched = false;
};

struct PatchedRideStatEntry {
    uint16_t ride_stat_idx = kInvalidIndex16;
    uint8_t* ride_stat_ptr = nullptr;
    uint8_t orig_max_seats = 1;
    bool is_patched = false;
};

struct CharInteractionVecPatch {
    uint16_t* orig_ptr = nullptr;
    uint32_t orig_count = 0;
    uint32_t orig_cap = 0;
    uint16_t* active_ptr = nullptr;
    uint32_t active_count = 0;
    uint32_t active_cap = 0;
    uint64_t applied_sig = 0;
    bool uses_foreign_buffer = false;
    bool is_patched = false;
};

struct PatchedCharTableEntry {
    uint16_t char_idx = kInvalidIndex16;
    uint8_t* char_info_ptr = nullptr;
    CharInteractionVecPatch base_vec{}; // CharacterInfo + 0x208 (include_ext == 0)
    CharInteractionVecPatch ext_vec{};  // CharacterInfo + 0x218 (include_ext == 1, used by radial menu)
    bool has_ext_vec = false;
    bool is_job_catalog_npc = false;
    uint16_t injected_key = kInvalidIndex16;
};

struct PatchedConditionEntry {
    uint8_t* bypass_flag_ptr = nullptr; // ConditionEntry + 0x18 (checked at 0x027762D6)
    uint8_t orig_val = 0;
    bool is_patched = false;
};

struct ReconcileSummary {
    size_t total_marriageable_job_npcs = 0;
    size_t witch_store_npcs = 0;
    size_t patched_count = 0;
    size_t already_had_job_count = 0;
    size_t skipped_capacity_count = 0;
    size_t restored_count = 0;
};

class SpouseJobsBridge {
public:
    bool initialize(uintptr_t module_base);
    void notify_shutdown() noexcept;

    bool ensure_tick_vtable_hook(SimulationTickFn hook_fn, std::atomic<SimulationTickFn>& out_orig_fn);
    bool update_world_readiness(uint64_t now_ms, bool& out_world_ready, bool& out_is_loading, bool& out_left_world_cleanly) noexcept;

    // Scans CharacterInfo/NpcInfo/StoreInfo/InteractionInfo once (when counts stabilize) and reconciles Tier 3 CharacterInfo + 0x208.
    // allow_pointer_restore must only be true when no world actors are active (outside live world).
    bool reconcile_character_tables(const SpouseJobsConfig& cfg, bool allow_pointer_restore, ReconcileSummary& out_summary);
    void restore_all_character_tables_quiesced() noexcept;

    // Periodic Tier 1 live guard for spawned married LivingTogether spouse actors.
    void run_live_dynamic_guard(const SpouseJobsConfig& cfg, uint64_t now_ms);
    void drain_server_feedback(const SpouseJobsConfig& cfg, uint64_t now_ms) noexcept;

    // Banter subsystem: native vanilla voiced barks + custom Panam-style subtitle lines.
    void init_banter(const std::wstring& banter_ini_path);
    void shutdown_banter_ui() noexcept;
    void reload_banter_if_changed(uint64_t now_ms);
    void update_banter(const SpouseJobsConfig& cfg, uint64_t now_ms);
    bool trigger_manual_banter(const SpouseJobsConfig& cfg, uint64_t now_ms);
    void clear_banter_overlay() noexcept;

    // Reconciles romance interaction list, affection buff skill index, and zero-code-patch DoStepReq vtable hook.
    void sync_romance_settings(const SpouseJobsConfig& cfg);

    // Dispatches a server-shard command to summon the player's married spouse to the player's location
    // (and optionally join her into the player's native Party for follow + combat assist).
    bool request_summon_spouse(bool auto_follow, uint64_t now_ms);

    // Toggles native Party companion mode (follow + combat assist) on the player's spawned married spouse.
    bool request_toggle_spouse_follow(uint64_t now_ms);

    // v1.5.0: Combat mode sync (Fight Together / Stay Out of Fights), INI weapon equip, and Horse/Wyvern co-riding.
    void update_spouse_combat_and_mount(const SpouseJobsConfig& cfg, uint64_t now_ms);
    bool request_equip_spouse_weapon(const SpouseJobsConfig& cfg, uint64_t now_ms, bool force = false);
    bool request_sync_spouse_combat(const SpouseJobsConfig& cfg, uint64_t now_ms);
    bool request_toggle_spouse_ride(uint64_t now_ms);

    // v1.9.5+: Opens Crimson Desert's native Store (Buy / Sell) or Witch Workshop (Abyss Gear Socket Add / Embed / Extract) UI directly.
    bool request_open_spouse_shop(const SpouseJobsConfig& cfg, uint64_t now_ms);
    bool request_open_spouse_service(SpouseServiceKind kind, const SpouseJobsConfig& cfg, uint64_t now_ms);

    // v1.10.0: Real Lip-to-Lip Kiss (zero-code-patch IPoseModifier vtable hook + world-space skeletal solver).
    bool request_kiss_spouse(const SpouseJobsConfig& cfg, uint64_t now_ms);
    void update_lip_kiss(const SpouseJobsConfig& cfg, uint64_t now_ms) noexcept;
    bool is_lip_kiss_active() const noexcept;

    // v1.13.0: Companion Mind (emotions, procedural expressions, world reactions, and autonomous Utility AI).
    void init_mind(const std::wstring& mind_ini_path);
    void update_mind(const SpouseJobsConfig& cfg, uint64_t now_ms);
    void flush_mind_state(uint64_t now_ms, bool force = false);

    // v1.13.1: Read-only cutscene and NPC dialogue suppression (silences banter, voice, subtitles, and expressions).
    void update_cutscene_suppression(uint64_t now_ms) noexcept;
    bool is_cutscene_suppressed_now() const noexcept { return cutscene_suppressed_; }
    bool is_cutscene_or_dialogue_suppressed(uint64_t now_ms, bool include_post_grace = true) const noexcept;

    // v1.6.0+: Unified Dark-Mode Hub & Live Spouse Wardrobe (zero code patches).
    void init_wardrobe(const std::wstring& outfits_ini_path);
    void shutdown_wardrobe_ui() noexcept;
    void toggle_hub_overlay(const SpouseJobsConfig& cfg);
    void toggle_wardrobe_overlay(const SpouseJobsConfig& cfg);
    void hide_wardrobe_overlay() noexcept;
    bool is_wardrobe_overlay_visible() const noexcept { return wardrobe_overlay_.is_visible(); }
    bool is_wardrobe_search_focused() const noexcept { return wardrobe_overlay_.is_search_focused(); }
    int hub_capture_hotkey_slot() const noexcept { return wardrobe_overlay_.capture_hotkey_slot(); }
    void finish_hub_hotkey_capture() noexcept { wardrobe_overlay_.finish_hotkey_capture(); }
    void set_hub_live_capture_mods(uint32_t mods) noexcept { wardrobe_overlay_.set_live_capture_mods(mods); }
    void push_hub_config_snapshot(const SpouseJobsConfig& cfg, bool world_ready);
    void update_wardrobe(
        SpouseJobsConfig& cfg,
        uint64_t now_ms,
        bool& out_config_changed,
        std::vector<HubActionId>& out_actions);

    // Dynamically updates singular gender-neutral NPC chat prompts in g_l10n_mgr's heap string pool
    // to match the closest living NPC's gender (CharacterInfo + 0x53: 1=Male, 2=Female), restoring originals on disable/exit.
    void update_npc_pronouns(const SpouseJobsConfig& cfg, uint64_t now_ms);
    void restore_npc_pronouns() noexcept;

    // Diagnostic status log for nearby married spouses and patched job counts.
    void dump_diagnostics(const SpouseJobsConfig& cfg);

    const ResolvedSpouseSymbols& symbols() const noexcept { return syms_; }

private:
    bool build_static_catalog_once();
    bool build_wardrobe_catalog_once();
    void reload_wardrobe_outfits_if_changed(uint64_t now_ms);
    void publish_wardrobe_snapshot(const SpouseJobsConfig& cfg, bool world_ready);
    bool apply_wardrobe_slot_to_part_mgr(
        void* part_mgr,
        uint16_t spouse_char_idx,
        WardrobeSlot slot,
        const WardrobeSlotChoice& choice);
    void snapshot_spouse_vanilla_parts_once(void* part_mgr, uint16_t spouse_char_idx);
    void reconcile_vehicle_seats(const SpouseJobsConfig& cfg, bool allow_pointer_restore);
    void restore_all_vehicle_seats_quiesced() noexcept;
    void reconcile_marital_shop_conditions(const SpouseJobsConfig& cfg);
    void restore_all_marital_conditions() noexcept;
    void reconcile_radial_kiss_interaction(const SpouseJobsConfig& cfg, bool allow_pointer_restore);
    void restore_radial_kiss_group_quiesced() noexcept;
    void restore_radial_kiss_label() noexcept;
    bool apply_char_vec_keys(
        uint8_t* char_info_ptr,
        size_t vec_offset,
        CharInteractionVecPatch& vec,
        const uint16_t* desired_keys,
        size_t desired_count,
        bool dedup_job_family,
        bool& out_already_present);
    bool restore_char_vec(
        uint8_t* char_info_ptr,
        size_t vec_offset,
        CharInteractionVecPatch& vec,
        bool allow_pointer_restore) noexcept;
    bool ensure_married_spouse_char_table_extras(
        uint16_t char_idx,
        const uint16_t* desired_keys,
        size_t desired_count);
    bool record_and_bypass_condition(uint8_t* cond_entry_ptr);
    uint16_t resolve_item_idx_by_key(uint32_t item_key);
    uint16_t resolve_vehicle_idx_for_actor(const uint8_t* vehicle_actor) const noexcept;
    bool build_pronoun_slots_once();
    void apply_npc_pronoun_gender(NpcGender target_gender) noexcept;
    void probe_spouse_native_dialog_types_once(const void* self_player, const void* spouse_actor, uint16_t spouse_char_idx);
    bool fire_spouse_banter(BanterEvent ev, const SpouseJobsConfig& cfg, uint64_t now_ms, bool force_ignore_cooldown = false);
    bool init_server_handler_once() noexcept;
    bool ensure_do_step_vtable_hook_once() noexcept;
    bool dispatch_server_dynamic_append(uint32_t self_actor_key, uint32_t self_session_id,
        uint32_t target_actor_key, uint16_t expected_char_idx,
        const uint16_t* inject_keys, size_t inject_count, bool allow_seed_from_char_info, uint64_t now_ms);
    void reset_world_session_state() noexcept;

    ResolvedSpouseSymbols syms_{};
    void* hooked_tick_obj_ = nullptr;
    uintptr_t* hooked_vtable_ptr_ = nullptr;
    std::vector<std::unique_ptr<uintptr_t[]>> retired_vtables_;

    uint64_t world_ready_since_ms_ = 0;
    bool was_in_world_ = false;
    bool catalog_built_ = false;
    bool logged_missing_job_keys_ = false;
    uint32_t stable_ii_count_ = 0;
    uint32_t stable_char_count_ = 0;
    uint32_t stable_npc_count_ = 0;
    uint32_t stable_store_count_ = 0;
    ResolvedJobInteractions job_keys_{};
    std::vector<CharacterJobRecord> catalog_;
    std::unordered_map<uint16_t, size_t> catalog_by_char_idx_;
    std::unordered_map<uint16_t, PatchedCharTableEntry> patched_entries_;
    // Retain every allocated uint16_t interaction buffer for process lifetime so concurrent readers never hit freed memory.
    std::vector<std::unique_ptr<uint16_t[]>> retired_interaction_buffers_;
    std::vector<PatchedConditionEntry> patched_conditions_;
    std::unordered_map<uint8_t*, size_t> patched_conditions_by_ptr_;
    uint8_t* radial_kiss_group_ptr_ = nullptr;
    CharInteractionVecPatch radial_kiss_group_vec_{};
    bool radial_kiss_group_initialized_ = false;
    bool logged_cheekkiss_conds_ = false;
    uint8_t* radial_kiss_info_ptr_ = nullptr;
    void* radial_kiss_orig_loc30_ = nullptr;
    void* radial_kiss_orig_loc70_ = nullptr;
    bool radial_kiss_label_patched_ = false;
    bool logged_radial_kiss_eval_ = false;
    std::unordered_map<uint16_t, uint64_t> married_char_table_sig_;

    // v1.5.0 Tier 3 VehicleInfo passenger-seat augmentation (zero code patches; retired buffers kept alive for process lifetime).
    std::unordered_map<uint16_t, PatchedVehicleSeatEntry> patched_vehicle_seats_;
    std::unordered_map<uint16_t, PatchedRideStatEntry> patched_ride_stats_;
    std::unordered_map<uint32_t, uint16_t> vehicle_idx_by_key_;
    std::vector<std::unique_ptr<uint8_t[]>> retired_vehicle_seat_buffers_;
    uint32_t cached_weapon_item_key_ = 0;
    uint16_t cached_weapon_item_idx_ = kInvalidIndex16;
    uint32_t last_equipped_actor_key_ = 0;
    uint16_t last_equipped_item_idx_ = kInvalidIndex16;
    uint32_t failed_auto_equip_actor_key_ = 0;
    uint16_t failed_auto_equip_item_idx_ = kInvalidIndex16;
    uint32_t failed_auto_mount_spouse_key_ = 0;
    uint32_t failed_auto_mount_vehicle_key_ = 0;
    uint32_t auto_mounted_spouse_key_ = 0;
    uint32_t auto_mounted_vehicle_key_ = 0;
    uint64_t last_weapon_equip_ms_ = 0;
    uint64_t last_combat_sync_ms_ = 0;
    uint64_t last_ride_cmd_ms_ = 0;
    uint32_t spouse_mounted_vehicle_key_ = 0;

    std::unordered_map<uint32_t, uint64_t> server_dispatch_cooldown_ms_;
    std::unordered_set<uint32_t> client_appended_actors_;
    std::unordered_set<uint32_t> server_mirrored_actors_;
    std::unordered_map<uint32_t, uint64_t> actor_injected_sig_;

    std::vector<RomanceInteractionEntry> vanilla_romance_interactions_;
    std::vector<RomanceInteractionEntry> companion_order_interactions_;
    std::vector<RomanceInteractionEntry> active_romance_interactions_;
    uint16_t generic_talk_interaction_idx_ = kInvalidIndex16;
    uint16_t affection_buff_skill_idx_ = kInvalidIndex16;
    std::string affection_buff_skill_name_;
    uint64_t last_summon_ms_ = 0;
    uint64_t last_follow_toggle_ms_ = 0;
    uint64_t last_open_shop_ms_ = 0;
    bool pending_open_shop_audit_ = false;
    uint64_t pending_open_shop_audit_after_ms_ = 0;
    bool spouse_following_ = false;
    struct NativeServiceUiTarget {
        bool discovered = false;
        std::string root_name;
        std::string child_name;
    };
    NativeServiceUiTarget service_ui_targets_[3]{}; // 0=BuyStore, 1=SellStore, 2=ItemSocket
    SpouseServiceKind active_service_kind_ = SpouseServiceKind::BuyShop;
    uintptr_t active_service_vt498_ = 0;
    std::string active_service_root_name_;
    std::string active_service_child_name_;
    bool spouse_shop_session_active_ = false;
    bool spouse_shop_seen_open_ = false;
    uint64_t spouse_shop_opened_ms_ = 0;
    bool spouse_shop_esc_was_down_ = false;
    uint64_t spouse_shop_esc_pressed_ms_ = 0;
    bool last_open_shop_mode_ok_ = false;
    bool last_open_shop_view_ok_ = false;
    uint32_t spouse_shop_self_actor_key_ = 0;
    void exit_spouse_shop_session(bool force_close_view) noexcept;

    struct GenderedPromptSlot {
        uint32_t offset = 0;
        std::string orig;
        std::string male;
        std::string female;
    };
    struct CheekKissPromptSlot {
        uint32_t offset = 0;
        std::string orig;
        std::string replacement;
    };
    char* l10n_pool_buf_ = nullptr;
    uint32_t l10n_pool_size_ = 0;
    bool pronoun_slots_attempted_ = false;
    NpcGender active_prompt_gender_ = NpcGender::Unknown;
    std::vector<GenderedPromptSlot> pronoun_slots_;
    std::vector<CheekKissPromptSlot> cheek_kiss_prompt_slots_;
    bool cheek_kiss_prompts_relabeled_ = false;
    void apply_cheek_kiss_prompt_relabel(bool relabel) noexcept;

    // Banter state (simulation thread + click-through layered subtitle overlay).
    struct NativeDialogTypePool {
        std::vector<uint16_t> by_event[static_cast<size_t>(BanterEvent::Count)];
        std::vector<uint16_t> all_available;
        uint16_t probed_char_idx = kInvalidIndex16;
        uint32_t last_entry_cursor = 0;
    };
    std::wstring banter_ini_path_;
    std::wstring voices_dir_;
    FILETIME banter_ini_mtime_{};
    uint64_t last_banter_reload_check_ms_ = 0;
    BanterScheduler banter_scheduler_{};
    BanterSubtitleOverlay banter_overlay_{};
    NativeDialogTypePool native_dialog_pool_{};
    bool spouse_was_near_for_greeting_ = false;
    bool pending_summon_banter_ = false;
    uint64_t pending_summon_banter_after_ms_ = 0;
    bool pending_kiss_banter_ = false;
    uint64_t pending_kiss_banter_after_ms_ = 0;
    uint64_t banter_rng_counter_ = 1;

    // v1.6.0 Spouse Wardrobe state (simulation thread + Dark-Mode interactive overlay).
    std::wstring wardrobe_ini_path_;
    FILETIME wardrobe_ini_mtime_{};
    uint64_t last_wardrobe_reload_check_ms_ = 0;
    bool wardrobe_catalog_built_ = false;
    std::vector<WardrobePartItem> wardrobe_catalog_;
    std::unordered_map<std::string, size_t> wardrobe_by_name_;
    WardrobeOutfitStore wardrobe_outfits_{};
    // Maps spouse char_idx -> per-slot vanilla PartPrefab names snapshotted before any custom swap.
    std::unordered_map<uint16_t, std::array<std::vector<std::string>, kWardrobeSlotCount>> vanilla_parts_by_char_idx_;
    // Maps spouse char_idx -> (engine part_slot_id -> vanilla PartPrefab names), capturing unclassified unique NPC meshes too.
    std::unordered_map<uint16_t, std::unordered_map<uint32_t, std::vector<std::string>>> vanilla_parts_by_slot_id_;
    // Tracks which engine part_slot_ids were stripped by each UI WardrobeSlot so Reset Slot / Reset All always restores them even after HideSlot.
    std::unordered_map<uint16_t, std::array<std::vector<uint32_t>, kWardrobeSlotCount>> overridden_slot_ids_by_char_idx_;
    // Maps every PartPrefab name in AppearanceTableLoader (including unclassified unique NPC meshes) -> {pa_str, slot_ids}.
    struct RawCatalogPartRef {
        void* pa_str = nullptr;
        std::array<uint32_t, kMaxPartEngineSlots> engine_slot_ids{};
        uint8_t engine_slot_id_count = 0;
    };
    std::unordered_map<std::string, RawCatalogPartRef> all_catalog_parts_by_name_;
    bool interaction_check_probed_ = false;
    uint32_t wardrobe_auto_applied_actor_key_ = 0;
    bool wardrobe_reconcile_all_slots_ = false;
    bool wardrobe_outfits_dirty_for_ui_ = false;
    uint16_t wardrobe_last_spouse_char_idx_ = kInvalidIndex16;
    uint32_t wardrobe_last_spouse_actor_key_ = 0;
    NpcGender wardrobe_last_spouse_gender_ = NpcGender::Female;
    std::string wardrobe_last_spouse_name_;
    std::array<std::string, kWardrobeSlotCount> wardrobe_last_live_parts_{};
    uint64_t last_wardrobe_snapshot_ms_ = 0;
    SpouseWardrobeOverlay wardrobe_overlay_{};

    // v1.7.0 Witch Spouse Elemental Combat Magic state (resolved dynamically from SkillInfoManager).
    struct WitchSchoolSpells {
        uint16_t offense_skill_idx = kInvalidIndex16;
        uint32_t offense_skill_key = 0;
        std::string offense_skill_name;
        uint16_t blessing_skill_idx = kInvalidIndex16;
        uint32_t blessing_skill_key = 0;
        std::string blessing_skill_name;
    };
    std::array<WitchSchoolSpells, 5> witch_spells_{}; // indexed by WitchSchool (1..4)
    uint64_t last_witch_magic_ms_ = 0;
    void resolve_witch_magic_skills(const SpouseJobsConfig& cfg);
    bool request_cast_witch_magic(const SpouseJobsConfig& cfg, WitchSchool school, uint64_t now_ms);

    // v1.10.0 Real Lip-to-Lip Kiss runtime state.
    uint64_t last_kiss_request_ms_ = 0;
    uint64_t last_kiss_hook_sync_ms_ = 0;
    bool kiss_ui_was_active_ = false;
    void start_lip_kiss_sequence(
        KissSequenceMode mode,
        uint32_t spouse_actor_key,
        float duration_sec,
        float head_tilt_deg,
        uint64_t now_ms) noexcept;
    void stop_lip_kiss_and_restore_hooks() noexcept;

    // v1.13.0 Companion Mind runtime state.
    mutable std::mutex mind_mutex_;
    std::wstring mind_ini_path_;
    SpouseMindEngine mind_engine_{};
    SpouseEmotion last_mind_emotion_ = SpouseEmotion::Calm;
    uint16_t last_mind_spouse_char_idx_ = kInvalidIndex16;
    std::string last_mind_decision_reason_;
    uint64_t last_mind_hud_push_ms_ = 0;
    uint64_t last_mind_aggro_probe_ms_ = 0;
    uint64_t mind_hold_back_until_ms_ = 0;
    bool has_seen_combat_mode_ = false;
    SpouseCombatMode last_seen_combat_mode_ = SpouseCombatMode::Fight;
    bool logged_mind_sensors_once_ = false;
    bool cutscene_suppressed_ = false;
    uint64_t cutscene_ended_ms_ = 0;
    uint8_t last_ui_mode_ = 0xFFu;
    uint32_t last_cutscene_id_ = 0;
    uint16_t last_quest_dialog_idx_ = kInvalidIndex16;
    WitchSchool lookup_witch_school(uint16_t char_idx) const noexcept;
    void record_mind_event_for_active_spouse(MindEvent ev, uint64_t now_ms) noexcept;
    void log_companion_mind_diagnostics(const SpouseJobsConfig& cfg) noexcept;
};

} // namespace nax::sj
