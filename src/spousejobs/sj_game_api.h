#pragma once

#include "sj_config.h"
#include "sj_model.h"

#include <atomic>
#include <cstdint>
#include <memory>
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
};

struct PatchedCharTableEntry {
    uint16_t char_idx = kInvalidIndex16;
    uint8_t* char_info_ptr = nullptr;
    uint16_t* orig_ptr = nullptr;
    uint32_t orig_count = 0;
    uint32_t orig_cap = 0;
    uint16_t* active_ptr = nullptr;
    uint32_t active_count = 0;
    uint32_t active_cap = 0;
    uint16_t injected_key = kInvalidIndex16;
    bool uses_foreign_buffer = false;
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
    void drain_server_feedback() noexcept;

    // Reconciles romance interaction list, affection buff skill index, and zero-code-patch DoStepReq vtable hook.
    void sync_romance_settings(const SpouseJobsConfig& cfg);

    // Dispatches a server-shard command to summon the player's married spouse to the player's location
    // (and optionally join her into the player's native Party for follow + combat assist).
    bool request_summon_spouse(bool auto_follow, uint64_t now_ms);

    // Toggles native Party companion mode (follow + combat assist) on the player's spawned married spouse.
    bool request_toggle_spouse_follow(uint64_t now_ms);

    // Dynamically updates singular gender-neutral NPC chat prompts in g_l10n_mgr's heap string pool
    // to match the closest living NPC's gender (CharacterInfo + 0x53: 1=Male, 2=Female), restoring originals on disable/exit.
    void update_npc_pronouns(const SpouseJobsConfig& cfg, uint64_t now_ms);
    void restore_npc_pronouns() noexcept;

    // Diagnostic status log for nearby married spouses and patched job counts.
    void dump_diagnostics(const SpouseJobsConfig& cfg);

    const ResolvedSpouseSymbols& symbols() const noexcept { return syms_; }

private:
    bool build_static_catalog_once();
    bool build_pronoun_slots_once();
    void apply_npc_pronoun_gender(NpcGender target_gender) noexcept;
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

    std::unordered_map<uint32_t, uint64_t> server_dispatch_cooldown_ms_;
    std::unordered_set<uint32_t> client_appended_actors_;
    std::unordered_set<uint32_t> server_mirrored_actors_;
    std::unordered_map<uint32_t, uint64_t> actor_injected_sig_;

    std::vector<RomanceInteractionEntry> vanilla_romance_interactions_;
    std::vector<RomanceInteractionEntry> companion_order_interactions_;
    std::vector<RomanceInteractionEntry> active_romance_interactions_;
    uint16_t affection_buff_skill_idx_ = kInvalidIndex16;
    std::string affection_buff_skill_name_;
    uint64_t last_summon_ms_ = 0;
    uint64_t last_follow_toggle_ms_ = 0;
    bool spouse_following_ = false;

    struct GenderedPromptSlot {
        uint32_t offset = 0;
        std::string orig;
        std::string male;
        std::string female;
    };
    char* l10n_pool_buf_ = nullptr;
    uint32_t l10n_pool_size_ = 0;
    bool pronoun_slots_attempted_ = false;
    NpcGender active_prompt_gender_ = NpcGender::Unknown;
    std::vector<GenderedPromptSlot> pronoun_slots_;
};

} // namespace nax::sj
