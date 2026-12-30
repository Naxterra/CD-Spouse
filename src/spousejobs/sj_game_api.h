#pragma once

#include "sj_banter.h"
#include "sj_config.h"
#include "sj_kiss.h"
#include "sj_loadout.h"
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
    uintptr_t ecode_base = 0;
    size_t ecode_size = 0;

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
    uintptr_t fn_add_aggro_list = 0;      // v2.0.1: ServerAggroActorComponent::addAggroList (0x0255F2B0 via fn_copy_aggro+0x2ED)
    uintptr_t fn_add_aggro_list_impl = 0; // v2.0.1: ServerAggroActorComponent::addAggroListImpl (0x0255F590 via fn_add_aggro_list+0x98)
    uintptr_t fn_collect_aggro_list = 0;  // v2.0.1: ServerAggroActorComponent::collectAggroList (0x02562670 via fn_copy_aggro+0xCE)
    uintptr_t fn_pa_pre_free = 0;        // v2.0.1: PA allocator thread-tag pre-free (0x01649010 via fn_copy_aggro+0x30A)
    uintptr_t fn_pa_free_a = 0;          // v2.0.1: PA allocator free branch A (0x04D2D1E0 via fn_copy_aggro+0x324)
    uintptr_t fn_pa_free_b = 0;          // v2.0.1: PA allocator free branch B (0x04D2D0E0 via fn_copy_aggro+0x32B)
    uintptr_t fn_clear_detect_target = 0;
    void** g_detect_reaction_info_mgr = nullptr;
    uintptr_t fn_get_detect_reaction_info = 0;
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
    uintptr_t fn_get_icon_info = 0;      // IconInfoManager::get(mgr, uint32_t idx) -> IconInfo* (lazy-loads on demand)
    void** g_item_part_mgr = nullptr;
    uintptr_t fn_get_item_part_info = 0; // ItemPartInfoManager::get(mgr, uint32_t idx) -> ItemPartInfo* (lazy-loads on demand)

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
    uintptr_t fn_npc_store_buy_sell_exec = 0; // v2.0.1: NpcStoreBuyView slot 118 (+0x3B0) Buy/Sell handler (0x00F46EE0)
    uintptr_t fn_get_stage_type_info = 0;     // v2.0.1: Stage TypeInfo getter called by GetStageFromCompB0 (0x00711100)
    uintptr_t fn_store_validate = 0;          // v2.0.1: vanilla client Buy/Sell validator (0x2532650)
    uintptr_t g_store_err_stage = 0;          // v2.0.1: runtime error-code global for stage mismatch (0x702FE78)
    uintptr_t g_store_err_field = 0;          // v2.0.1: runtime error-code global for invalid player field (0x702F764)
    static constexpr size_t kMaxFearAiEventDescs = 64;
    uintptr_t g_fear_ai_event_descs[kMaxFearAiEventDescs] = {}; // v2.0.1: Fear/Runaway/Danger/Warning/Alarm/Battle/Evade AI event descriptors
    uint32_t fear_ai_event_desc_count = 0;
    uintptr_t g_ac_ev_weapon_out = 0;          // v2.0.1: ActionChart OnWeaponOut event ID global (0x07032280)
    uintptr_t g_ac_ev_attack_shake_nearby = 0; // v2.0.1: ActionChart OnAttackShakeNearby event ID global (0x0703229C)
    uintptr_t fn_item_socket_on_open = 0;
    uintptr_t fn_is_ui_view_open = 0;
    uintptr_t fn_region_to_warehouse_key = 0; // v2.0.1: RegionKey -> WarehouseKey lookup (0x003EBB50 via 0x02F4E80A)

    // Optional v2.0.1 In-place LivingTogether Witch combat AI re-initialization and read-only buff inspection symbols (zero code patches).
    uintptr_t fn_initialize_ai = 0;         // 0x02381310: ServerAIActorComponent::initializeAI(ai_comp, uint8_t reinit, uint8_t flag)
    uintptr_t fn_get_active_buff_entry = 0;      // 0x02527670: ActiveBuffElem::getBuffObj(elem) -> BuffObj* (+0x08 = BuffType)
    uintptr_t fn_add_passive_skill_buff = 0;     // 0x0252B4F0: ServerBuffComponent::addPassiveSkillBuff (SkillInfo + 0x30)
    uintptr_t fn_remove_passive_skill_buff = 0;  // 0x0252B8D0: ServerBuffComponent::removePassiveSkillBuff
    uintptr_t fn_change_buff_level = 0;          // 0x021AD380: BuffLevelManager::changeBuffLevel (Buff 0x46 + Buff 0x47)
    uintptr_t fn_update_share_value = 0;         // 0x0238F870: ServerAIActorComponent::updateShareValue
    uintptr_t fn_is_weapon_out = 0;              // 0x023E6ED0: ServerEquipActorComponent::isWeaponOut
    uintptr_t fn_equip_default_items = 0;        // 0x02F3EB60: ServerEquipActorComponent::equipDefaultItems
    const uint32_t* g_passive_buff_default_tag = nullptr; // 0x07011CB8: default duration/tag dword for addPassiveSkillBuff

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
    void** g_stat_config_alt = nullptr;
    uintptr_t fn_get_current_stat = 0;
    uintptr_t fn_get_max_stat = 0;
    uintptr_t fn_get_actor_weather = 0;
    void** g_client_time_holder = nullptr;
    uintptr_t fn_get_ingame_time = 0;

    // Optional read-only GameState loading/menu suppression sensor (mode_mgr + 0x30, verified from 0x785328: 4=ingame-global).
    uint32_t ui_mode_current_offset = 0x30u;
    bool ui_mode_layout_verified = false;

    // Optional v2.0.1 Native Client VFX Spawner (EffectInfoManager + ClientSceneEffectCtrl, zero code patches).
    void** g_effect_info_mgr = nullptr;
    uintptr_t fn_get_effect_info_by_idx = 0;
    uintptr_t fn_effect_desc_ctor = 0;
    uintptr_t fn_effect_desc_init_from_info = 0;
    uintptr_t fn_apply_effect_modify_param = 0;
    const char* g_effect_empty_emitter_name = nullptr;
    uintptr_t fn_intern_indexed_string = 0;
    uintptr_t vt_material_param_color = 0;
    uintptr_t vt_material_param_float = 0;
    uint32_t sym_target_base_color = 0;
    uint32_t sym_target_emissive_color = 0;
    uint32_t sym_target_color_lerp_ratio = 0;
    bool target_color_syms_interned = false;
    bool target_color_syms_failed = false;
    uintptr_t fn_effect_desc_set_transform = 0;
    uintptr_t fn_effect_desc_dtor = 0;
    uintptr_t fn_client_add_effect_entry = 0;
    uintptr_t fn_client_remove_effect = 0;
    uintptr_t fn_effect_vec_grow_50 = 0;
    uintptr_t fn_effect_desc_move_ctor = 0;

    // Optional v2.0.1 Native CharacterScene .paa Animation Player (AnimationResourceManager + AnimationController, zero code patches).
    void** g_resource_root = nullptr;
    uintptr_t fn_make_pa_path = 0;
    uintptr_t fn_anim_mgr_load = 0;
    uintptr_t fn_pa_path_dtor = 0;
    uintptr_t fn_anim_res_add_load_ref = 0;
    uintptr_t fn_anim_res_remove_load_ref = 0;
    uintptr_t fn_play_anim_desc_ctor = 0;
    uintptr_t fn_char_scene_ensure_anim_ctrl = 0;
    uintptr_t fn_anim_ctrl_play = 0;
    uintptr_t fn_anim_sub210_play = 0;
    uintptr_t fn_counted_ptr_release = 0;

    // Optional v2.1.0 SpawnType = 1 Mercenary/Combat Witch Companion Pipeline (ServerField::spawnActors + fn_server_actor_despawn, zero code patches).
    uintptr_t fn_get_server_field = 0;
    uintptr_t fn_pa_alloc_a = 0;
    uintptr_t fn_pa_alloc_b = 0;
    uintptr_t fn_spawn_param_ctor = 0;
    uintptr_t fn_spawn_param_set_pos = 0;
    uintptr_t fn_spawn_param_set_char_key = 0;
    uintptr_t fn_out_actor_vec_init = 0;
    uintptr_t fn_out_actor_vec_dtor = 0;
    uintptr_t fn_actor_ref_dtor = 0;
    uintptr_t fn_server_actor_despawn = 0;
    const uint32_t* g_unspawn_reason_ptr = nullptr;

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

    bool can_override_effect_target_color() const noexcept {
        return !target_color_syms_failed &&
            fn_intern_indexed_string != 0u &&
            vt_material_param_color != 0u &&
            vt_material_param_float != 0u &&
            fn_actor_write_lock != 0u &&
            fn_actor_write_unlock != 0u &&
            code_base != 0u &&
            code_size != 0u &&
            module_base != 0u &&
            image_size != 0u;
    }

    bool can_spawn_client_vfx() const noexcept {
        return g_effect_info_mgr != nullptr &&
               fn_get_effect_info_by_idx != 0 &&
               fn_effect_desc_ctor != 0 &&
               fn_effect_desc_init_from_info != 0 &&
               fn_effect_desc_set_transform != 0 &&
               fn_effect_desc_dtor != 0 &&
               fn_effect_vec_grow_50 != 0 &&
               fn_effect_desc_move_ctor != 0 &&
               fn_actor_write_lock != 0 &&
               fn_actor_write_unlock != 0;
    }

    bool can_play_native_witch_anims() const noexcept {
        return g_resource_root != nullptr &&
               fn_make_pa_path != 0 &&
               fn_anim_mgr_load != 0 &&
               fn_pa_path_dtor != 0 &&
               fn_anim_res_add_load_ref != 0 &&
               fn_anim_res_remove_load_ref != 0 &&
               fn_play_anim_desc_ctor != 0 &&
               fn_char_scene_ensure_anim_ctrl != 0 &&
               fn_anim_ctrl_play != 0 &&
               fn_counted_ptr_release != 0;
    }

    bool can_spawn_witch_combat_ally() const noexcept {
        return can_summon_spouse() &&
               fn_get_server_field != 0 &&
               fn_pa_alloc_a != 0 &&
               fn_pa_alloc_b != 0 &&
               fn_spawn_param_ctor != 0 &&
               fn_spawn_param_set_pos != 0 &&
               fn_spawn_param_set_char_key != 0 &&
               fn_out_actor_vec_init != 0 &&
               fn_out_actor_vec_dtor != 0 &&
               fn_actor_ref_dtor != 0 &&
               fn_server_actor_despawn != 0 &&
               g_unspawn_reason_ptr != nullptr;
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

struct WitchCombatRuntimePatch {
    uint16_t faction_80 = kInvalidIndex16;         // CharacterInfo + 0x80 (_factionInfo: Faction_Graymane from combat Witch idx=9)
    uint16_t detect_reaction_60 = kInvalidIndex16; // CharacterInfo + 0x60 (_detectReactionInfo: 0=Battle from combat Witch idx=9)
    uint16_t action_chart_78 = kInvalidIndex16;    // CharacterInfo + 0x78 (0x0015 from combat Witch idx=9)
    uint16_t action_chart_7a = kInvalidIndex16;    // CharacterInfo + 0x7A (0x0037 from combat Witch idx=9)
    uint16_t action_chart_8c = kInvalidIndex16;    // CharacterInfo + 0x8C (0x0016 from combat Witch idx=9)
    uint16_t action_chart_98 = kInvalidIndex16;    // CharacterInfo + 0x98 (0x0039 from combat Witch idx=9)
    uint32_t ai_focus_hash_d8 = 0;                 // CharacterInfo + 0xD8 (_aiScriptPathFocusHash: 0x0ECFAD86 from combat Witch idx=9)
    uint32_t default_action_e0 = 0;                // CharacterInfo + 0xE0 (_defaultActionActionIndex: 0x4CB714A1 from combat Witch idx=9)
    uint32_t share_value_hash_fc = 0;              // CharacterInfo + 0xFC (_shareValueNameHash from combat Witch idx=9)
    uint64_t default_sv_ptr_228 = 0;               // CharacterInfo + 0x228 (_defaultShareValueIndex vector data from combat Witch idx=9)
    uint64_t default_sv_cnt_230 = 0;               // CharacterInfo + 0x230 (_defaultShareValueIndex count/cap from combat Witch idx=9)
    bool has_faction = false;
    bool has_witch_ai_preset = false;
    bool has_witch_action_charts = false;
    // Read-only diagnostic & equip profile snapshots from Witch idx=9.
    const uint8_t* ref_witch_char_info = nullptr;
    uint32_t ref_witch_ai_cc = 0;
    uint16_t ref_witch_socket_84 = kInvalidIndex16;      // CharacterInfo + 0x84 (_socketFileName, e.g. 0x001A)
    uint16_t ref_witch_equip_info_9e = kInvalidIndex16;  // CharacterInfo + 0x9E (_equipInfo, e.g. 0x0005)
    uint16_t ref_witch_weapon_260 = kInvalidIndex16;     // CharacterInfo + 0x260 (_characterWeaponType, e.g. 16)
    uint64_t ref_witch_equip_list_298_ptr = 0;           // CharacterInfo + 0x298 (Witch idx=9 native 2-item list)
    uint64_t ref_witch_equip_list_2a0_cnt = 0;           // CharacterInfo + 0x2A0 (count/cap)
    bool has_witch_equip_profile = false;
};

struct PatchedCharTableEntry {
    uint16_t char_idx = kInvalidIndex16;
    uint8_t* char_info_ptr = nullptr;
    CharInteractionVecPatch base_vec{}; // CharacterInfo + 0x208 (include_ext == 0)
    CharInteractionVecPatch ext_vec{};  // CharacterInfo + 0x218 (include_ext == 1, used by radial menu)
    bool has_ext_vec = false;
    bool is_job_catalog_npc = false;
    uint16_t injected_key = kInvalidIndex16;
    // v2.0.1+: Witch-family-safe CharacterInfo backup (+0x78, +0x7A, +0x80, +0x84, +0x8C, +0x98,
    // +0x9E, +0xD8, +0xE0, +0xFC, +0x1B0, +0x228/+0x230, +0x260, +0x298/+0x2A0; keeps +0x23, +0x60, and +0xCC vanilla).
    uint16_t orig_action_chart_78 = kInvalidIndex16;
    uint16_t orig_action_chart_7a = kInvalidIndex16;
    uint16_t orig_faction_80 = kInvalidIndex16;
    uint16_t orig_socket_84 = kInvalidIndex16;
    uint16_t orig_action_chart_8c = kInvalidIndex16;
    uint16_t orig_action_chart_98 = kInvalidIndex16;
    uint16_t orig_equip_info_9e = kInvalidIndex16;
    uint32_t orig_ai_focus_hash_d8 = 0;
    uint32_t orig_default_action_e0 = 0;
    uint32_t orig_share_value_hash_fc = 0;
    uint64_t orig_default_sv_ptr_228 = 0;
    uint64_t orig_default_sv_cnt_230 = 0;
    uint16_t orig_weapon_type_260 = kInvalidIndex16;
    uint64_t orig_equip_list_298_ptr = 0;
    uint64_t orig_equip_list_2a0_cnt = 0;
    uint16_t orig_det1b0 = 0;
    uint8_t orig_battle_order_23 = 3u;
    uint16_t orig_appearance_8e = kInvalidIndex16; // CharacterInfo + 0x8E (_appearanceName)
    void* orig_display_name_110 = nullptr;         // CharacterInfo + 0x110 (LocalString* displayName)
    bool has_combat_ai_backup = false;
    bool combat_ai_patched = false;
    // Retained 4-slot CharacterEquipmentData array for Gear tab weapon/offhand/armor/accessory equip (+0x298/+0x2A0).
    std::array<CharacterEquipmentData, kMaxCustomEquipItems> custom_equip_items{};
    uint32_t custom_equip_count = 0;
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
    void notify_process_detach_lockfree() noexcept;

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
    bool request_summon_spouse(bool auto_follow, uint64_t now_ms, bool is_auto_warp = false, bool silent_recovery = false);

    // Toggles native Party companion mode (follow + combat assist) on the player's spawned married spouse.
    bool request_toggle_spouse_follow(uint64_t now_ms);

    // v1.5.0+: Combat mode sync (Fight Together / Stay Out of Fights), Gear/Weapon equip, and Horse/Wyvern co-riding.
    void update_spouse_combat_and_mount(const SpouseJobsConfig& cfg, uint64_t now_ms);
    void update_witch_spell_vfx_tick(const SpouseJobsConfig& cfg, uint64_t now_ms);
    bool request_equip_spouse_item_idx(uint16_t item_idx, uint32_t item_key, uint64_t now_ms, bool force = false);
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
    bool is_logout_ui_mode() const noexcept { return last_ui_mode_ == 5u; }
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
    // Stable pointers to Witch store entries in patched_entries_ (populated once in build_static_catalog_once) for lock-free restore in notify_shutdown().
    std::array<PatchedCharTableEntry*, 8> witch_patched_ptrs_{};
    std::atomic<size_t> witch_patched_count_{0};
    // Dedicated native female combat NPC donor (2_phw skeleton) metadata for Option 2 SpawnType = 1 swap.
    uint8_t* combat_witch_char_info_ptr_ = nullptr;
    uint16_t combat_witch_char_idx_ = kInvalidIndex16;
    uint32_t combat_witch_char_key_ = 0u;
    uint16_t combat_witch_orig_appearance_8e_ = kInvalidIndex16;
    uint16_t combat_witch_orig_faction_80_ = kInvalidIndex16;
    void* combat_witch_orig_name_110_ = nullptr;
    uint16_t graymane_faction_80_ = kInvalidIndex16;
    std::string combat_witch_donor_name_;
    std::atomic<bool> combat_witch_appearance_mirrored_{false};
    WitchCombatSwapState witch_swap_state_{};
    WitchRangedAiState witch_ranged_ai_{};
    WitchAnimWorkflowState witch_anim_workflow_{};
    uint64_t last_witch_ai_tick_ms_ = 0u;
    uint32_t witch_offense_casts_in_fight_ = 0u;
    uint64_t last_witch_anim_log_ms_ = 0u;
    WitchAnimMode last_witch_anim_logged_mode_ = WitchAnimMode::Relaxed;
    float witch_anim_prev_pos_[3]{0.0f, 0.0f, 0.0f};
    uint64_t witch_anim_prev_pos_ms_ = 0u;
    bool witch_anim_has_prev_pos_ = false;
    float witch_anim_smooth_speed_mps_ = 0.0f;
    uint32_t witch_phase_step_seq_ = 0u;
    void step_witch_ranged_ai_fast(const SpouseJobsConfig& cfg, uint64_t now_ms);
    uint16_t witch_swap_spouse_char_idx_ = kInvalidIndex16;
    uint32_t combat_ally_wardrobe_applied_key_ = 0u;
    uint32_t combat_ally_gear_applied_key_ = 0u;
    bool witch_swap_saved_following_ = false;
    bool witch_swap_has_saved_pos_ = false;
    float witch_swap_saved_pos_[3]{0.0f, 0.0f, 0.0f};
    float witch_swap_saved_yaw_ = 0.0f;
    bool mirror_combat_witch_appearance(uint16_t spouse_char_idx) noexcept;
    void restore_combat_witch_appearance() noexcept;
    bool read_spouse_head_fwd_world(float& out_x, float& out_z) const noexcept;
    bool dispatch_witch_combat_ally_cmd(
        uint8_t sub_op,
        uint32_t self_actor_key,
        uint32_t self_session_id,
        uint16_t self_char_idx,
        uint32_t ally_actor_key,
        uint32_t spawn_char_key,
        const float spawn_pos[3],
        float spawn_yaw,
        const uint32_t* nearby_keys,
        uint8_t nearby_count,
        uint64_t now_ms) noexcept;
    void force_abort_witch_combat_swap(bool touch_server_actors, uint64_t now_ms, bool restore_lt = true) noexcept;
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
    bool kiss_whisper_fired_ = false;
    uint16_t calm_detect_reaction_idx_ = kInvalidIndex16;
    uint16_t calm_detect_reaction_key_ = kInvalidIndex16;
    bool calm_detect_probed_ = false;
    uint16_t ally_combat_buff_skill_idx_ = kInvalidIndex16; // Vanilla 'Passive_AllyGroup_NPCAlly' (0x2A ChangeFaction + 0x26 ChangeAllyGroup)
    uint32_t ally_combat_buff_skill_key_ = 0;               // SkillInfo + 0x00 key (e.g., 70023) for ctx16 in addPassiveSkillBuff
    uint16_t player_ally_buff_skill_idx_ = kInvalidIndex16; // Vanilla 'Passive_PlayerAlly' (0x27 PlayerAlly)
    uint32_t player_ally_buff_skill_key_ = 0;               // SkillInfo + 0x00 key (e.g., 70999) for ctx16 in addPassiveSkillBuff
    WitchCombatRuntimePatch witch_combat_patch_{};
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
    uint64_t last_equipped_gear_sig_ = 0;
    uint32_t failed_auto_equip_actor_key_ = 0;
    uint16_t failed_auto_equip_item_idx_ = kInvalidIndex16;
    uint32_t failed_auto_mount_spouse_key_ = 0;
    uint32_t failed_auto_mount_vehicle_key_ = 0;
    uint8_t auto_mount_fail_count_ = 0;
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
    uint64_t last_manual_summon_ms_ = 0;
    uint64_t pending_manual_summon_retry_ms_ = 0;
    uint8_t pending_manual_summon_retries_ = 0;
    bool pending_manual_summon_auto_follow_ = true;
    std::wstring logged_missing_voice_folder_;
    uint64_t last_follow_toggle_ms_ = 0;
    uint64_t last_open_shop_ms_ = 0;
    bool pending_open_shop_audit_ = false;
    uint64_t pending_open_shop_audit_after_ms_ = 0;
    bool spouse_following_ = false;
    uint64_t pending_gear_resummon_after_ms_ = 0;
    bool pending_gear_resummon_auto_follow_ = false;
    bool was_married_for_combat_ = false;
    bool logged_witch_startup_diag_ = false;
    bool sync_spouse_gear_char_info(const SpouseJobsConfig& cfg);
    bool request_despawn_spouse_for_gear_respawn(uint64_t now_ms);
    bool apply_gear_item_visual_parts(uint16_t item_idx, uint32_t item_key);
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
    bool spouse_shop_seen_store_mode_ = false;
    uint64_t spouse_shop_opened_ms_ = 0;
    bool spouse_shop_esc_was_down_ = false;
    bool spouse_shop_b_was_down_ = false;
    uint64_t spouse_shop_esc_pressed_ms_ = 0;
    bool spouse_shop_has_open_pos_ = false;
    float spouse_shop_open_x_ = 0.0f;
    float spouse_shop_open_y_ = 0.0f;
    float spouse_shop_open_z_ = 0.0f;
    int16_t spouse_shop_open_sx_ = 0;
    int16_t spouse_shop_open_sz_ = 0;
    bool last_open_shop_mode_ok_ = false;
    bool last_open_shop_view_ok_ = false;
    uint32_t spouse_shop_self_actor_key_ = 0;
    uint32_t spouse_shop_bound_actor_key_ = 0;
    bool spouse_shop_server_stage_bridged_ = false;
    uint64_t last_shop_server_bridge_refresh_ms_ = 0;
    bool dispatch_server_store_stage_bridge(uint32_t spouse_actor_key, bool enable, uint64_t now_ms) noexcept;
    void exit_spouse_shop_session(bool force_close_view, bool allow_direct_server_fallback = true) noexcept;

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

    bool gear_catalog_built_ = false;
    std::array<std::vector<GearUiItem>, kGearCategoryCount> gear_catalog_by_cat_{};
    void build_gear_catalog_once();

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
    uint32_t wardrobe_boots_reassert_actor_key_ = 0;
    uint64_t wardrobe_boots_reassert_due_ms_ = 0;
    bool wardrobe_reconcile_all_slots_ = false;
    bool wardrobe_outfits_dirty_for_ui_ = false;
    uint16_t wardrobe_last_spouse_char_idx_ = kInvalidIndex16;
    uint32_t wardrobe_last_spouse_actor_key_ = 0;
    NpcGender wardrobe_last_spouse_gender_ = NpcGender::Female;
    std::string wardrobe_last_spouse_name_;
    std::array<std::string, kWardrobeSlotCount> wardrobe_last_live_parts_{};
    uint64_t last_wardrobe_snapshot_ms_ = 0;
    SpouseWardrobeOverlay wardrobe_overlay_{};

    // v1.7.0+ Witch Spouse 4-Slot Elemental Spellbook (resolved dynamically from SkillInfoManager).
    struct WitchSchoolSpells {
        uint16_t single_skill_idx = kInvalidIndex16;
        uint32_t single_skill_key = 0;
        int64_t single_skill_dmg = 0;
        uint8_t single_exec_flags = 0; // bit0=b30(addPassiveSkillBuff), bit1=a0/c0(applySelfSkill)
        bool single_skill_is_override = false;
        std::string single_skill_name;
        uint16_t aoe_skill_idx = kInvalidIndex16;
        uint32_t aoe_skill_key = 0;
        int64_t aoe_skill_dmg = 0;
        uint8_t aoe_exec_flags = 0;    // bit0=b30(addPassiveSkillBuff), bit1=a0/c0(applySelfSkill)
        bool aoe_skill_is_override = false;
        std::string aoe_skill_name;
        uint16_t heal_skill_idx = kInvalidIndex16;
        uint32_t heal_skill_key = 0;
        std::string heal_skill_name;
        uint16_t buff_skill_idx = kInvalidIndex16;
        uint32_t buff_skill_key = 0;
        std::string buff_skill_name;
        uint16_t damage_skill_idx = kInvalidIndex16;
        uint32_t damage_skill_key = 0;
        std::string damage_skill_name;
    };
    std::array<WitchSchoolSpells, 5> witch_spells_{}; // indexed by WitchSchool (1..4)
    bool witch_spells_verified_with_hp_id_ = false;
    uint64_t last_witch_magic_ms_ = 0;
    uint64_t last_witch_magic_attempt_ms_ = 0;
    uint64_t last_witch_heal_ms_ = 0;
    uint32_t last_witch_seen_actor_key_ = 0;
    uint64_t last_witch_seen_ms_ = 0;
    uint64_t last_witch_buff_ms_ = 0;
    uint64_t last_witch_skip_log_ms_ = 0;
    bool witch_combat_stance_active_ = false;
    uint64_t witch_combat_stance_enter_ms_ = 0;
    uint64_t witch_combat_stance_exit_ms_ = 0;
    uint64_t last_witch_stance_publish_ms_ = 0;
    uint32_t witch_cast_style_seq_ = 0u;
    uint32_t witch_vfx_tag_seq_ = 1u;

    struct AuraRuntimeState {
        uint32_t host_actor_key = 0u;
        uint32_t motion_actor_key = 0u;
        std::array<AuraAttachedLayerState, kAuraLayerCount> attached{};
        std::array<uint64_t, kAuraLayerCount> applied_tint_sig{};
        std::array<uint32_t, kAuraLayerCount> applied_tint_rgb{};
        std::array<uint64_t, kAuraLayerCount> last_hand_pulse_ms{};
        std::array<uint64_t, kAuraLayerCount> last_tint_probe_ms{};
        std::array<uint32_t, kAuraLayerCount> tint_probe_log_budget{};
        bool has_motion_sample = false;
        float last_x = 0.0f;
        float last_y = 0.0f;
        float last_z = 0.0f;
        uint64_t last_motion_ms = 0u;
        uint64_t stationary_since_ms = 0u;
    };
    AuraRuntimeState aura_rt_{};
    bool aura_tuner_preview_active_ = false;
    WitchSchool aura_tuner_school_ = WitchSchool::Power;
    uint8_t aura_tuner_layer_idx_ = 0u;
    uint64_t romance_hug_suppress_until_ms_ = 0u;
    uint64_t wardrobe_swap_suppress_until_ms_ = 0u;
    bool valid_effect_keys_scanned_ = false;
    std::vector<uint32_t> valid_effect_keys_;

    void ensure_valid_effect_keys_scanned() noexcept;
    void detach_all_witch_auras(const uint8_t* spouse_client) noexcept;
    void update_witch_aura_tick(const SpouseJobsConfig& cfg, uint64_t now_ms) noexcept;

    struct TrackedClientVfx {
        bool active = false;
        uint32_t host_actor_key = 0u;
        uint32_t effect_key = 0u;
        uint32_t tag_id = 0u;
        uint64_t expire_ms = 0u;
    };
    static constexpr size_t kMaxTrackedClientVfx = 64u;
    std::array<TrackedClientVfx, kMaxTrackedClientVfx> tracked_client_vfx_{};
    void track_client_vfx_entry(
        const void* actor_mgr,
        const uint8_t* self_player,
        uint32_t self_actor_key,
        uint32_t host_key,
        uint32_t eff_key,
        uint32_t tag_id,
        uint64_t expire_ms) noexcept;

    struct PendingWitchSpellCast {
        bool active = false;
        bool conjure_spawned = false;
        bool release_fired = false;
        bool impact_fired = false;
        bool prefer_support = false;
        bool heal_spouse = false;
        bool blessing_enabled = false;
        WitchSchool school = WitchSchool::None;
        WitchSpellKind kind = WitchSpellKind::None;
        WitchCastStyle style = WitchCastStyle::ArcaneLance;
        WitchSpellVfxSet vfx{};
        uint16_t offense_skill_idx = kInvalidIndex16;
        uint16_t blessing_skill_idx = kInvalidIndex16;
        uint16_t damage_skill_idx = kInvalidIndex16;
        uint32_t offense_skill_key = 0u;
        uint32_t damage_skill_key = 0u;
        uint8_t offense_exec_flags = 0u;
        uint8_t bonus_elemental_pulses = 0u;
        uint8_t max_aoe_targets = 4u;
        uint8_t ward_kind = 0u;
        uint32_t spouse_actor_key = 0u;
        uint32_t primary_target_key = 0u;
        uint64_t start_ms = 0u;
        uint32_t prepare_ms = 750u;
        uint32_t travel_ms = 450u;
        uint64_t last_conjure_refresh_ms = 0u;
        uint64_t last_proj_step_ms = 0u;
        float launch_pos[3]{0.0f, 0.0f, 0.0f};
        float target_pos[3]{0.0f, 0.0f, 0.0f};
        uint32_t conjure_tag_primary = 0u;
        uint32_t conjure_tag_secondary = 0u;
        std::array<uint32_t, 3> proj_ring_tags{};
        uint32_t proj_ring_cursor = 0u;
        uint16_t conjure_ok_cnt = 0u;
        uint16_t proj_ok_cnt = 0u;
        uint16_t impact_ok_cnt = 0u;
        uint16_t conjure_eff_idx = kInvalidIndex16;
        uint16_t proj_eff_idx = kInvalidIndex16;
        uint16_t impact_eff_idx = kInvalidIndex16;
        uint8_t last_vfx_fail_stage = 0u;
        uint8_t native_prep_clip = 0u;
        uint8_t native_ing_clip = 1u;
        uint8_t native_rel_clip = 2u;
        uint8_t native_end_clip = 3u;
        bool native_prep_played = false;
        bool native_ing_played = false;
        bool native_rel_played = false;
        bool native_end_attempted = false;
        bool native_end_played = false;
        uint64_t native_end_played_ms = 0u;
        uint64_t release_fired_ms = 0u;
        uint64_t impact_fired_ms = 0u;
    };
    PendingWitchSpellCast active_witch_spell_{};
    uint64_t spouse_far_since_ms_ = 0u;
    uint64_t last_auto_warp_ms_ = 0u;
    uint64_t last_fresh_summon_ms_ = 0u;
    float last_auto_warp_dist_m_ = -1.0f;
    uint8_t auto_catchup_consecutive_warps_ = 0u;
    uint64_t auto_catchup_respawn_due_ms_ = 0u;
    uint64_t auto_catchup_backoff_until_ms_ = 0u;
    bool auto_catchup_had_recent_respawn_ = false;
    uint64_t last_loadout_aura_ms_ = 0u;
    uint64_t last_loadout_regen_ms_ = 0u;

    bool dispatch_server_face_spouse_yaw(uint32_t spouse_actor_key, float target_yaw, uint64_t now_ms) noexcept;
    bool dispatch_server_phase_step_spouse(
        uint32_t spouse_actor_key, float dx_m, float dy_m, float dz_m, float target_yaw, uint64_t now_ms) noexcept;
    void cleanup_expired_client_vfx(
        const void* actor_mgr,
        const uint8_t* self_player,
        uint32_t self_actor_key,
        uint64_t now_ms,
        bool force_all) noexcept;
    void cancel_active_witch_spell(
        const void* actor_mgr,
        const uint8_t* self_player,
        uint32_t self_actor_key,
        uint64_t now_ms) noexcept;
    void step_active_witch_spell_vfx(
        const SpouseJobsConfig& cfg,
        const void* actor_mgr,
        const uint8_t* self_player,
        uint32_t self_actor_key,
        uint32_t self_session_id,
        uint8_t* const* actors,
        uint32_t actor_cnt,
        const uint8_t* spouse_client,
        uint32_t spouse_actor_key,
        uint64_t now_ms);
    bool dispatch_witch_spell_server_hit(
        const PendingWitchSpellCast& cast,
        const void* actor_mgr,
        const uint8_t* self_player,
        uint32_t self_actor_key,
        uint32_t self_session_id,
        uint64_t now_ms,
        bool update_attempt_ts = true);
    void clear_witch_combat_anim_state() noexcept;
    void resolve_witch_magic_skills(const SpouseJobsConfig& cfg);
    void resolve_calm_detect_reaction_idx();
    bool request_cast_witch_magic(const SpouseJobsConfig& cfg, WitchSchool school, uint64_t now_ms, bool prefer_support = false);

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
    void stop_lip_kiss_and_restore_hooks(bool traverse_actors = true) noexcept;

    // v1.13.0 Companion Mind runtime state.
    mutable std::mutex mind_mutex_;
    std::wstring mind_ini_path_;
    SpouseMindEngine mind_engine_{};
    SpouseEmotion last_mind_emotion_ = SpouseEmotion::Calm;
    uint16_t last_mind_spouse_char_idx_ = kInvalidIndex16;
    std::string last_mind_decision_reason_;
    uint64_t last_mind_hud_push_ms_ = 0;
    uint64_t last_mind_aggro_probe_ms_ = 0;
    uint64_t last_panic_clear_log_ms_ = 0;
    uint64_t last_fear_detect_log_ms_ = 0;
    uint32_t last_logged_unblocked_ai_seen_ = 0;
    uint32_t last_unblocked_ai_seen_actor_key_ = 0;
    uint64_t last_ai_fear_intercept_log_ms_ = 0;
    uint32_t pending_ai_fear_intercept_count_ = 0;
    uint32_t last_ai_fear_intercept_actor_key_ = 0;
    uint64_t last_combat_probe_diag_log_ms_ = 0;
    uint64_t last_fear_restore_req_ms_ = 0;
    uint64_t mind_hold_back_until_ms_ = 0;
    bool has_seen_combat_mode_ = false;
    SpouseCombatMode last_seen_combat_mode_ = SpouseCombatMode::Fight;
    bool logged_mind_sensors_once_ = false;
    bool cutscene_suppressed_ = false;
    bool pause_menu_active_ = false;
    uint64_t cutscene_ended_ms_ = 0;
    uint64_t last_sim_tick_val_ = 0;
    uint64_t last_sim_tick_change_ms_ = 0;
    uint8_t last_ui_mode_ = 0xFFu;
    uint32_t last_cutscene_id_ = 0;
    uint16_t last_quest_dialog_idx_ = kInvalidIndex16;
    WitchSchoolOverride last_cfg_witch_school_override_ = WitchSchoolOverride::Auto;
    uint16_t last_active_player_char_idx_ = kInvalidIndex16;
    mutable uint16_t last_gender_probe_char_idx_ = kInvalidIndex16;
    mutable NpcGender last_gender_probe_value_ = NpcGender::Unknown;
    WitchSchool lookup_witch_school(uint16_t char_idx) const noexcept;
    WitchSchool lookup_effective_witch_school(uint16_t char_idx, const SpouseJobsConfig& cfg) const noexcept;
    WitchSchool lookup_effective_witch_school(uint16_t char_idx) const noexcept;
    bool can_play_native_witch_2phw_anim(uint16_t char_idx) const noexcept;
    bool is_civilian_job_spouse(uint16_t char_idx) const noexcept;
    bool is_unarmed_civilian_spouse(uint16_t char_idx, uint32_t spouse_actor_key, const SpouseJobsConfig& cfg) const noexcept;
    bool request_restore_civilian_fear_detect(uint64_t now_ms) noexcept;
    void record_mind_event_for_active_spouse(MindEvent ev, uint64_t now_ms) noexcept;
    void log_companion_mind_diagnostics(const SpouseJobsConfig& cfg) noexcept;
};

} // namespace nax::sj
