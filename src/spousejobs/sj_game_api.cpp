#include "sj_game_api.h"
#include "sj_voice_player.h"

#include "../common/aob_scanner.h"
#include "../common/logger.h"

#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace nax::sj {

namespace {

constexpr uint16_t kOpcodePickUpItemOnceTimer = 0x080E;
constexpr uint16_t kOpcodeInteractionDoStepReq = 0x0B3D;
constexpr size_t kCharInfoNpcIdxOffset = 0xA4;
constexpr size_t kCharInfoInteractionsPtrOffset = 0x208;
constexpr size_t kCharInfoInteractionsCountOffset = 0x210;
constexpr size_t kCharInfoInteractionsCapOffset = 0x214;
constexpr size_t kCharInfoExtInteractionsPtrOffset = 0x218;
constexpr size_t kCharInfoInteractEntriesPtrOffset = 0x2E0;
constexpr size_t kInteractionInfoCondsPtrOffset = 0xA0;
constexpr size_t kInteractionInfoCondsCountOffset = 0xA8;
constexpr size_t kCharInteractEntryCondsPtrOffset = 0x50;
constexpr size_t kCharInteractEntryCondsCountOffset = 0x58;

SpouseVoicePlayer& spouse_voice_player() noexcept {
    static SpouseVoicePlayer* player = new SpouseVoicePlayer();
    return *player;
}
constexpr size_t kConditionEntryStride = 0x20;
constexpr size_t kConditionEntryBypassOffset = 0x18;
constexpr size_t kVehicleInfoSeatsPtrOffset = 0x90;
constexpr size_t kVehicleInfoSeatsCountOffset = 0x98;
constexpr size_t kVehicleInfoSeatsCapOffset = 0x9C;
constexpr size_t kVehicleSeatStride = 0xB0;
constexpr uint32_t kMaxSaneVehicleSeats = 16;
constexpr uint8_t kActorTypeGimmick = 7;
constexpr size_t kInfoEntryStride = 0x30;
constexpr size_t kDynamicInteractionStride = 0x38;
constexpr size_t kMaxServerHandlerSize = 0x40;
constexpr size_t kServerHandlerVtableSlots = 8;
constexpr uint64_t kPostLoadSettleMs = 2000;
constexpr uint32_t kMaxLoadedActors = 8192;
constexpr uint64_t kServerDynamicCooldownMs = 3000;
constexpr uint64_t kServerCmdSlotTimeoutMs = 3000;
constexpr uint64_t kSummonSpouseCooldownMs = 2000;
constexpr size_t kMaxTrackedAffectionKeys = 64;

// ClientActorManager + 0x118 per-frame tick helper vtable slot (+0x188 / 8 = 49).
constexpr size_t kTickObjOffset = 0x118;
constexpr size_t kTickVtableSlot = 0x188 / sizeof(uintptr_t); // 49
constexpr size_t kMaxVtableSlots = 512;
constexpr uintptr_t kVtableChainMagic = 0x4E4158565443484BULL; // "NAXVTCHK"
constexpr size_t kMaxVtableChainEntries = 8;

using FnGetTrocHandlerMgr = void*(__fastcall*)();
using FnFindTrocHandler = void*(__fastcall*)(void* mgr_unused, uint16_t opcode, uint32_t table_ver);
using FnAllocServerTimerTask = void*(__fastcall*)(void* unused, uint32_t payload_size);
using FnPostServerTimerPacket = void(__fastcall*)(void* server_net, void* task, void* handler, uint8_t force_queue);
using FnActorReadLock = void(__fastcall*)(void* lock_out, void* actor_lock_ptr);
using FnActorWriteLock = void*(__fastcall*)(void* guard_out, void* actor_lock_ptr, uint8_t priority_flag);
using FnActorWriteUnlock = void(__fastcall*)(void* guard);
using FnGetLivingTogetherEntry = const uint8_t*(__fastcall*)(const void* misc_comp, uint16_t player_char_idx, const uint32_t* npc_id_ptr);
using FnGetActiveLivingTogetherEntry = const uint8_t*(__fastcall*)(const void* misc_comp, uint16_t player_char_idx);
using FnSpawnOrUnspawnLivingTogetherNpc = void(__fastcall*)(void* misc_comp, uint32_t* out_err, uint8_t is_spawn, uint16_t player_char_idx, uint8_t unspawn_flag);
using FnApplySelfSkill = void(__fastcall*)(void* skill_comp, uint32_t* out_err, const uint16_t* skill_idx, uint8_t apply_buff, uint8_t apply_to_self, uint8_t sync_to_client);
using FnTrocHandlerExec = uint32_t*(__fastcall*)(void* handler, uint32_t* out_err, const void* ctx);
using FnDynInteractionGrow = void(__fastcall*)(void* dyn_array, uint32_t min_capacity);
using FnFindActorByKey = void(__fastcall*)(void* server_actor_mgr, void* actor_ref_out, uint32_t actor_key);
using FnActorRefRelease = void(__fastcall*)(void* actor_ref);
using FnClearAggroStep = void(__fastcall*)(void* aggro_comp, uint8_t reason);
using FnCopyAggro = void(__fastcall*)(void* dst_aggro_comp, void* src_actor, uint8_t reason);
using FnRideOnInit = void(__fastcall*)(void* ctx_out, void* rider_actor, void* vehicle_actor,
    const uint16_t* vehicle_info_idx, uint32_t seat_idx, uint64_t arg5, uint32_t arg6);
using FnRideOnExecute = uint32_t*(__fastcall*)(void* ctx, uint32_t* out_err);
using FnVehicleRideOff = void(__fastcall*)(void* vehicle_comp, uint32_t* out_err, const uint32_t* rider_actor_key, uint32_t flags);
using FnGetActorRideStatIdx = uint16_t*(__fastcall*)(const void* vehicle_actor, uint16_t* out_idx);
using FnGetRideStatInfo = uint8_t*(__fastcall*)(void* ride_stat_mgr, uint32_t idx);
using FnVehicleRideOn = uint32_t*(__fastcall*)(void* veh_ride_comp, uint32_t* out_err, void* rider_actor, uint8_t seat_idx, uint8_t flag);
using FnVehicleCompleteRideOn = uint32_t*(__fastcall*)(void* veh_ride_comp, uint32_t* out_err, void* rider_actor, uint8_t seat_idx);
using FnMakeAiEventKey = void*(__fastcall*)(void* out_key12, const void* static_desc);
using FnInitAiEventPayload = void*(__fastcall*)(void* out_payload, const void* key12);
using FnSendActorAiEvent = uint32_t*(__fastcall*)(void* server_actor, uint32_t* out_err, uint32_t priority, const void* payload, const uint8_t* zero_flag_ptr);

struct EngineInteractionCheckResult {
    uint8_t state = 2u;
    uint8_t pad1[3] = {};
    uint32_t err_code = 0u;
    int32_t failed_cond_idx = -1;
    uint8_t cond_source = 0u;
    uint8_t pad2[3] = {};
};
static_assert(sizeof(EngineInteractionCheckResult) == 0x10, "EngineInteractionCheckResult must be 16 bytes");

// v1.9.5 Native Store UI opening via UIRequestOpenUIEvent::notify (0x0074B530 on v2.07.01, zero code patches).
// Uses immortal refcount=-1 PaStringNodes inside a process-lifetime ring buffer so async UI thread consumption never hits stack UAF.
struct NativePaStringNode {
    const char* data = nullptr; // +0x00
    uint64_t reserved = 0;      // +0x08
    int32_t refcount = -1;      // +0x10: negative = immortal static string (0x0074B5C7 / 0x003F8E31 skip inc/dec/free)
    int32_t pad = 0;            // +0x14
};
static_assert(offsetof(NativePaStringNode, refcount) == 0x10, "NativePaStringNode::refcount must be at +0x10");

struct NativePaString {
    NativePaStringNode* node = nullptr;
};

struct NativeOpenUIValue {
    uint8_t val_type = 4u; // +0x00: 4 = string (matched at 0x00711F75)
    uint8_t pad[7] = {};
    NativePaString str{};  // +0x08: decimal ASCII actor_key parsed by 0x016FE4A0 + strtoul
};
static_assert(sizeof(NativeOpenUIValue) == 0x10, "NativeOpenUIValue must be 16 bytes");

struct NativeOpenUIParam {
    uint8_t param_type = 5u; // +0x00: 5 = actor key list (matched at 0x010C2120)
    uint8_t pad[7] = {};
    NativeOpenUIValue* data = nullptr; // +0x08
    uint32_t count = 0;                // +0x10
    uint32_t capacity = 0;             // +0x14
};
static_assert(sizeof(NativeOpenUIParam) == 0x18, "NativeOpenUIParam must be 24 bytes");

struct NativeOpenUIArgs {
    uint8_t op_code = 9u;              // +0x00: 9 = Open Store (0x010C2217 -> vt[+0x498] NpcBuyStore2::onOpen)
    uint8_t pad[7] = {};
    NativeOpenUIParam* data = nullptr; // +0x08
    uint32_t count = 0;                // +0x10
    uint32_t capacity = 0;             // +0x14
};
static_assert(sizeof(NativeOpenUIArgs) == 0x18, "NativeOpenUIArgs must be 24 bytes");

using FnUiOpenEventNotify = void(__fastcall*)(
    void* event_channel,
    uint32_t self_actor_key,
    const NativePaString* root_view_name,
    const NativePaString* child_control_name,
    const uint64_t* stage_uid_ptr,
    const NativeOpenUIArgs* open_args);

struct NativeOpenUiFromItemPayload {
    uint64_t pad0 = 0;
    uint8_t ui_mode = 5u;    // +0x08: 5 = Store (stored at receiver[+0xD0] by 0x010C33D0)
    uint8_t open_flag = 1u;  // +0x09: must be non-zero for 0x007806E0 to dispatch
    uint8_t pad1[6] = {};
    NativePaString view_name{}; // +0x10: root view name ("NpcStoreBuyView")
};
static_assert(offsetof(NativeOpenUiFromItemPayload, ui_mode) == 0x08, "NativeOpenUiFromItemPayload::ui_mode must be at +0x08");
static_assert(offsetof(NativeOpenUiFromItemPayload, open_flag) == 0x09, "NativeOpenUiFromItemPayload::open_flag must be at +0x09");
static_assert(offsetof(NativeOpenUiFromItemPayload, view_name) == 0x10, "NativeOpenUiFromItemPayload::view_name must be at +0x10");

using FnSetUiMode = void(__fastcall*)(void* ui_mode_mgr, uint8_t ui_mode, uint8_t enter);
using FnOpenUiFromItem = void(__fastcall*)(const NativeOpenUiFromItemPayload* payload, void* ui_event_dispatcher);
using FnActivateUiViewNotify = void(__fastcall*)(
    void* channel_a58,
    const NativePaString* root_view_name,
    uint8_t open_flag,
    uint16_t stage_idx);

using FnIsUiViewOpen = bool(__fastcall*)(void* view_stack_mgr, void* view_node);

struct ImmortalOpenShopSlot {
    char root_buf[128]{};
    char child_buf[128]{};
    char actor_buf[32]{};
    char key_buf[32]{};
    char val_buf[32]{};
    NativePaStringNode root_node{};
    NativePaStringNode child_node{};
    NativePaStringNode actor_node{};
    NativePaStringNode key_node{};
    NativePaStringNode val_node{};
};
constexpr size_t kImmortalOpenShopRingSize = 16u;
static ImmortalOpenShopSlot g_open_shop_ring[kImmortalOpenShopRingSize]{};
static uint32_t g_open_shop_ring_cursor = 0u;

bool seh_copy_printable_ascii_cstr(const char* s, char* out_buf, size_t out_cap) noexcept {
    if (!out_buf || out_cap < 2u) return false;
    out_buf[0] = '\0';
    __try {
        if (!s || reinterpret_cast<uintptr_t>(s) < 0x10000u) return false;
        size_t len = 0;
        while (len + 1u < out_cap) {
            const unsigned char ch = static_cast<unsigned char>(s[len]);
            if (ch == 0u) break;
            if (ch < 0x20u || ch >= 0x7Fu) return false;
            out_buf[len] = static_cast<char>(ch);
            ++len;
        }
        if (len == 0 || (len + 1u == out_cap && s[len] != '\0')) {
            out_buf[0] = '\0';
            return false;
        }
        out_buf[len] = '\0';
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_buf[0] = '\0';
        return false;
    }
}

void extract_view_stem_inplace(char* buf) noexcept {
    if (!buf || !buf[0]) return;
    char* last_slash = nullptr;
    for (char* p = buf; *p; ++p) {
        if (*p == '/' || *p == '\\') {
            last_slash = p;
        }
    }
    if (last_slash) {
        const size_t rem = std::strlen(last_slash + 1);
        std::memmove(buf, last_slash + 1, rem + 1u);
    }
    char* last_dot = nullptr;
    for (char* p = buf; *p; ++p) {
        if (*p == '.') {
            last_dot = p;
        }
    }
    if (last_dot && last_dot > buf) {
        *last_dot = '\0';
    }
}

bool seh_read_pa_or_cstr(const void* slot_ptr, char* out_buf, size_t out_cap) noexcept {
    if (!out_buf || out_cap < 2u) return false;
    out_buf[0] = '\0';
    __try {
        if (!slot_ptr) return false;
        const void* p1 = *reinterpret_cast<void* const*>(slot_ptr);
        if (!p1 || reinterpret_cast<uintptr_t>(p1) < 0x10000u) return false;
        if (seh_copy_printable_ascii_cstr(reinterpret_cast<const char*>(p1), out_buf, out_cap)) {
            return true;
        }
        const void* p2 = *reinterpret_cast<void* const*>(p1);
        if (!p2 || reinterpret_cast<uintptr_t>(p2) < 0x10000u) return false;
        return seh_copy_printable_ascii_cstr(reinterpret_cast<const char*>(p2), out_buf, out_cap);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_buf[0] = '\0';
        return false;
    }
}

bool seh_read_u16_val(const void* ptr, uint16_t& out_val) noexcept {
    out_val = kInvalidIndex16;
    __try {
        if (!ptr) return false;
        out_val = *reinterpret_cast<const uint16_t*>(ptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_val = kInvalidIndex16;
        return false;
    }
}

bool seh_read_u32_val(const void* ptr, uint32_t& out_val) noexcept {
    out_val = 0;
    __try {
        if (!ptr) return false;
        out_val = *reinterpret_cast<const uint32_t*>(ptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_val = 0;
        return false;
    }
}

bool seh_read_ui_event_dispatcher(const ResolvedSpouseSymbols& syms, void*& out_disp) noexcept {
    out_disp = nullptr;
    __try {
        if (!syms.g_ui_mgr) return false;
        const auto* ui_mgr = reinterpret_cast<const uint8_t*>(*syms.g_ui_mgr);
        if (!ui_mgr) return false;
        out_disp = *reinterpret_cast<void* const*>(ui_mgr + 0xB0);
        return out_disp != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_disp = nullptr;
        return false;
    }
}

bool seh_read_ui_store_channel(const ResolvedSpouseSymbols& syms, void*& out_channel) noexcept {
    out_channel = nullptr;
    void* disp = nullptr;
    if (!seh_read_ui_event_dispatcher(syms, disp) || !disp) return false;
    __try {
        out_channel = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(disp) + 0xA48);
        return out_channel != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_set_ui_mode(const ResolvedSpouseSymbols& syms, uint8_t ui_mode, bool enter) noexcept {
    if (!syms.g_ui_mode_holder || syms.fn_set_ui_mode == 0) return false;
    __try {
        const auto* holder = reinterpret_cast<const uint8_t*>(*syms.g_ui_mode_holder);
        if (!holder) return false;
        void* mode_mgr = *reinterpret_cast<void* const*>(holder + 0x20);
        if (!mode_mgr) return false;
        reinterpret_cast<FnSetUiMode>(syms.fn_set_ui_mode)(mode_mgr, ui_mode, enter ? 1u : 0u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_dispatch_open_ui_from_item(
    const ResolvedSpouseSymbols& syms,
    const std::string& root_view_name,
    uint8_t ui_mode) noexcept {
    if (syms.fn_open_ui_from_item == 0 || root_view_name.empty() ||
        root_view_name.size() >= sizeof(ImmortalOpenShopSlot::root_buf)) {
        return false;
    }
    void* disp = nullptr;
    if (!seh_read_ui_event_dispatcher(syms, disp) || !disp) return false;

    auto& slot = g_open_shop_ring[g_open_shop_ring_cursor++ & (kImmortalOpenShopRingSize - 1u)];
    std::memcpy(slot.root_buf, root_view_name.c_str(), root_view_name.size() + 1u);
    slot.root_node = NativePaStringNode{slot.root_buf, 0u, -1, 0};

    NativeOpenUiFromItemPayload payload{};
    payload.ui_mode = ui_mode;
    payload.open_flag = 1u;
    payload.view_name = NativePaString{&slot.root_node};

    __try {
        reinterpret_cast<FnOpenUiFromItem>(syms.fn_open_ui_from_item)(&payload, disp);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_dispatch_activate_ui_view(
    const ResolvedSpouseSymbols& syms,
    const std::string& root_view_name,
    bool open_flag,
    uint16_t stage_idx = kInvalidIndex16) noexcept {
    if (syms.fn_activate_ui_view_notify == 0 || root_view_name.empty() ||
        root_view_name.size() >= sizeof(ImmortalOpenShopSlot::root_buf)) {
        return false;
    }
    void* disp = nullptr;
    if (!seh_read_ui_event_dispatcher(syms, disp) || !disp) return false;

    auto& slot = g_open_shop_ring[g_open_shop_ring_cursor++ & (kImmortalOpenShopRingSize - 1u)];
    std::memcpy(slot.root_buf, root_view_name.c_str(), root_view_name.size() + 1u);
    slot.root_node = NativePaStringNode{slot.root_buf, 0u, -1, 0};
    NativePaString root_str{&slot.root_node};

    __try {
        void* ch_a58 = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(disp) + 0xA58);
        if (!ch_a58) return false;
        reinterpret_cast<FnActivateUiViewNotify>(syms.fn_activate_ui_view_notify)(
            ch_a58, &root_str, open_flag ? 1u : 0u, stage_idx);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_resolve_store_view_objects(
    const uint8_t* receiver,
    uint8_t*& out_view_node,
    void*& out_view_ctrl,
    void*& out_view_stack_mgr) noexcept {
    out_view_node = nullptr;
    out_view_ctrl = nullptr;
    out_view_stack_mgr = nullptr;
    __try {
        if (!receiver) return false;
        const auto* owner = *reinterpret_cast<const uint8_t* const*>(receiver + 0x08);
        if (!owner) return false;
        const uint16_t view_idx = *reinterpret_cast<const uint16_t*>(owner + 0x8A);
        if (view_idx == kInvalidIndex16) return false;
        const auto* sub58 = *reinterpret_cast<const uint8_t* const*>(owner + 0x58);
        if (!sub58) return false;
        const auto* subb0 = *reinterpret_cast<const uint8_t* const*>(sub58 + 0xB0);
        if (!subb0) return false;
        const auto* vec_b8 = *reinterpret_cast<const uint8_t* const*>(subb0 + 0xB8);
        if (!vec_b8) return false;
        const uint32_t cnt = *reinterpret_cast<const uint32_t*>(vec_b8 + 0x08);
        if (view_idx >= cnt) return false;
        auto* const* arr = *reinterpret_cast<uint8_t* const* const*>(vec_b8);
        if (!arr) return false;
        uint8_t* view_node = arr[view_idx];
        if (!view_node) return false;
        out_view_node = view_node;
        const auto* holder = *reinterpret_cast<const uint8_t* const*>(view_node + 0xA0);
        if (holder && reinterpret_cast<uintptr_t>(holder) >= 0x10000u) {
            out_view_ctrl = *reinterpret_cast<void* const*>(holder + 0x28);
        }
        const auto* ctx = *reinterpret_cast<const uint8_t* const*>(view_node + 0x58);
        if (ctx && reinterpret_cast<uintptr_t>(ctx) >= 0x10000u) {
            out_view_stack_mgr = *reinterpret_cast<void* const*>(ctx + 0x312C8u);
        }
        return out_view_ctrl != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_view_node = nullptr;
        out_view_ctrl = nullptr;
        out_view_stack_mgr = nullptr;
        return false;
    }
}

bool seh_read_store_receiver_root_name(const uint8_t* receiver, char* out_buf, size_t out_cap) noexcept {
    if (!out_buf || out_cap < 2u) return false;
    out_buf[0] = '\0';
    __try {
        if (!receiver) return false;
        const auto* owner = *reinterpret_cast<const uint8_t* const*>(receiver + 0x08);
        if (!owner) return false;
        const uint16_t view_idx = *reinterpret_cast<const uint16_t*>(owner + 0x8A);
        if (view_idx == kInvalidIndex16) return false;
        const auto* sub58 = *reinterpret_cast<const uint8_t* const*>(owner + 0x58);
        if (!sub58) return false;
        const auto* subb0 = *reinterpret_cast<const uint8_t* const*>(sub58 + 0xB0);
        if (!subb0) return false;
        const auto* vec_b8 = *reinterpret_cast<const uint8_t* const*>(subb0 + 0xB8);
        if (!vec_b8) return false;
        const uint32_t cnt = *reinterpret_cast<const uint32_t*>(vec_b8 + 0x08);
        if (view_idx >= cnt) return false;
        const auto* arr = *reinterpret_cast<const uint8_t* const* const*>(vec_b8);
        if (!arr) return false;
        const uint8_t* view_obj = arr[view_idx];
        if (!view_obj) return false;

        const char* cached = *reinterpret_cast<const char* const*>(view_obj + 0x108);
        if (cached && seh_copy_printable_ascii_cstr(cached, out_buf, out_cap)) {
            return true;
        }
        if (seh_read_pa_or_cstr(view_obj + 0x60, out_buf, out_cap)) {
            extract_view_stem_inplace(out_buf);
            return out_buf[0] != '\0';
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_buf[0] = '\0';
        return false;
    }
}

bool seh_discover_ui_target_by_vt498(
    const ResolvedSpouseSymbols& syms,
    uintptr_t target_vt498,
    char* out_root_buf,
    size_t out_root_cap,
    char* out_child_buf,
    size_t out_child_cap,
    uint32_t& out_handler_count,
    uint32_t& out_store_receivers) noexcept {
    if (!out_root_buf || out_root_cap < 2u || !out_child_buf || out_child_cap < 2u || target_vt498 == 0) return false;
    out_root_buf[0] = '\0';
    out_child_buf[0] = '\0';
    out_handler_count = 0;
    out_store_receivers = 0;
    void* channel = nullptr;
    if (!seh_read_ui_store_channel(syms, channel) || !channel) {
        return false;
    }
    __try {
        const auto* ch = reinterpret_cast<const uint8_t*>(channel);
        const auto* handlers = *reinterpret_cast<const uint8_t* const*>(ch + 0x40);
        const uint32_t hcount = *reinterpret_cast<const uint32_t*>(ch + 0x48);
        out_handler_count = hcount;
        if (!handlers || hcount == 0 || hcount > 4096u) {
            return false;
        }
        for (uint32_t i = 0; i < hcount; ++i) {
            const uint8_t* h = handlers + static_cast<size_t>(i) * 0x20u;
            const auto* receiver = *reinterpret_cast<const uint8_t* const*>(h + 0x00);
            const uintptr_t cb = *reinterpret_cast<const uintptr_t*>(h + 0x08);
            if (!receiver || cb != syms.fn_store_open_thunk) {
                continue;
            }
            ++out_store_receivers;
            const uint32_t bucket_cnt = *reinterpret_cast<const uint32_t*>(receiver + 0x80);
            const uint32_t entry_cnt = *reinterpret_cast<const uint32_t*>(receiver + 0x84);
            const auto* buckets = *reinterpret_cast<const uint8_t* const*>(receiver + 0x90);
            const auto* entries = *reinterpret_cast<const uint8_t* const* const*>(receiver + 0x98);
            if (!buckets || !entries || bucket_cnt == 0 || bucket_cnt > 4096u || entry_cnt == 0 || entry_cnt > 4096u) {
                continue;
            }
            for (uint32_t b = 0; b < bucket_cnt; ++b) {
                const uint8_t* bkt = buckets + static_cast<size_t>(b) * 0x100u;
                const uint32_t blen = *reinterpret_cast<const uint32_t*>(bkt);
                if (blen == 0 || blen > 31u) continue;
                for (uint32_t j = 0; j < blen; ++j) {
                    const uint32_t eidx = *reinterpret_cast<const uint32_t*>(bkt + 8u + static_cast<size_t>(j) * 8u + 4u);
                    if (eidx >= entry_cnt + 256u) continue;
                    const uint8_t* entry = entries[eidx];
                    if (!entry) continue;
                    const auto* child_panel = *reinterpret_cast<const uint8_t* const*>(entry + 0x10);
                    if (!child_panel) continue;
                    const auto* vt = *reinterpret_cast<const uintptr_t* const*>(child_panel);
                    if (!vt || reinterpret_cast<uintptr_t>(vt) < 0x10000u) continue;
                    if (vt[0x498 / 8] == target_vt498) {
                        if (seh_read_store_receiver_root_name(receiver, out_root_buf, out_root_cap) &&
                            seh_read_pa_or_cstr(entry + 0x08, out_child_buf, out_child_cap)) {
                            return true;
                        }
                    }
                }
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_root_buf[0] = '\0';
        out_child_buf[0] = '\0';
        return false;
    }
}

struct BuyStorePanelAudit {
    uint32_t actor_key = 0;
    uint16_t char_idx = kInvalidIndex16;
    uint8_t socket_mode = 0xFFu;
    uint8_t panel_vis = 0;
    uint8_t panel_hid = 0;
    uint8_t root_active = 0;
    uint8_t root_mode = 0;
    uint16_t view_flags_27c = 0;
    bool view_open = false;
};

bool seh_read_service_panel_audit(
    const ResolvedSpouseSymbols& syms,
    uintptr_t target_vt498,
    BuyStorePanelAudit& out_audit) noexcept {
    out_audit = {};
    if (target_vt498 == 0) return false;
    void* channel = nullptr;
    if (!seh_read_ui_store_channel(syms, channel) || !channel) {
        return false;
    }
    __try {
        const auto* ch = reinterpret_cast<const uint8_t*>(channel);
        const auto* handlers = *reinterpret_cast<const uint8_t* const*>(ch + 0x40);
        const uint32_t hcount = *reinterpret_cast<const uint32_t*>(ch + 0x48);
        if (!handlers || hcount == 0 || hcount > 4096u) {
            return false;
        }
        for (uint32_t i = 0; i < hcount; ++i) {
            const uint8_t* h = handlers + static_cast<size_t>(i) * 0x20u;
            const auto* receiver = *reinterpret_cast<const uint8_t* const*>(h + 0x00);
            const uintptr_t cb = *reinterpret_cast<const uintptr_t*>(h + 0x08);
            if (!receiver || cb != syms.fn_store_open_thunk) {
                continue;
            }
            const uint32_t bucket_cnt = *reinterpret_cast<const uint32_t*>(receiver + 0x80);
            const uint32_t entry_cnt = *reinterpret_cast<const uint32_t*>(receiver + 0x84);
            const auto* buckets = *reinterpret_cast<const uint8_t* const*>(receiver + 0x90);
            const auto* entries = *reinterpret_cast<const uint8_t* const* const*>(receiver + 0x98);
            if (!buckets || !entries || bucket_cnt == 0 || bucket_cnt > 4096u || entry_cnt == 0 || entry_cnt > 4096u) {
                continue;
            }
            for (uint32_t b = 0; b < bucket_cnt; ++b) {
                const uint8_t* bkt = buckets + static_cast<size_t>(b) * 0x100u;
                const uint32_t blen = *reinterpret_cast<const uint32_t*>(bkt);
                if (blen == 0 || blen > 31u) continue;
                for (uint32_t j = 0; j < blen; ++j) {
                    const uint32_t eidx = *reinterpret_cast<const uint32_t*>(bkt + 8u + static_cast<size_t>(j) * 8u + 4u);
                    if (eidx >= entry_cnt + 256u) continue;
                    const uint8_t* entry = entries[eidx];
                    if (!entry) continue;
                    const auto* child_panel = *reinterpret_cast<const uint8_t* const*>(entry + 0x10);
                    if (!child_panel) continue;
                    const auto* vt = *reinterpret_cast<const uintptr_t* const*>(child_panel);
                    if (!vt || reinterpret_cast<uintptr_t>(vt) < 0x10000u) continue;
                    if (vt[0x498 / 8] == target_vt498) {
                        if (target_vt498 == syms.fn_npc_buy_store_on_open) {
                            out_audit.actor_key = *reinterpret_cast<const uint32_t*>(child_panel + 0x2F0u);
                            out_audit.char_idx = *reinterpret_cast<const uint16_t*>(child_panel + 0x2F4u);
                        } else if (target_vt498 == syms.fn_npc_sell_store_on_open) {
                            out_audit.char_idx = *reinterpret_cast<const uint16_t*>(child_panel + 0x1C8u);
                            out_audit.actor_key = *reinterpret_cast<const uint32_t*>(child_panel + 0x1CCu);
                        } else if (target_vt498 == syms.fn_item_socket_on_open) {
                            out_audit.char_idx = *reinterpret_cast<const uint16_t*>(child_panel + 0x418u);
                            out_audit.socket_mode = *(child_panel + 0x270u);
                        }
                        out_audit.panel_vis = *(child_panel + 0xB9u);
                        out_audit.panel_hid = *(child_panel + 0xBDu);
                        out_audit.root_active = *(receiver + 0x130u);
                        out_audit.root_mode = *(receiver + 0xD0u);
                        uint8_t* vnode = nullptr;
                        void* vctrl = nullptr;
                        void* vstack = nullptr;
                        if (seh_resolve_store_view_objects(receiver, vnode, vctrl, vstack)) {
                            if (vctrl) {
                                out_audit.view_flags_27c = *reinterpret_cast<const uint16_t*>(
                                    reinterpret_cast<const uint8_t*>(vctrl) + 0x27Cu);
                            }
                            if (syms.fn_is_ui_view_open != 0 && vstack && vnode) {
                                out_audit.view_open = reinterpret_cast<FnIsUiViewOpen>(syms.fn_is_ui_view_open)(vstack, vnode);
                            }
                        }
                        return true;
                    }
                }
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_dispatch_open_service_ui(
    const ResolvedSpouseSymbols& syms,
    uint32_t self_actor_key,
    uint32_t spouse_actor_key,
    const std::string& root_view_name,
    const std::string& child_control_name,
    const char* socket_type_cstr) noexcept {
    void* channel = nullptr;
    if (!seh_read_ui_store_channel(syms, channel) || !channel || syms.fn_ui_open_event_notify == 0) {
        return false;
    }
    if (root_view_name.empty() || root_view_name.size() >= sizeof(ImmortalOpenShopSlot::root_buf) ||
        child_control_name.empty() || child_control_name.size() >= sizeof(ImmortalOpenShopSlot::child_buf)) {
        return false;
    }
    auto& slot = g_open_shop_ring[g_open_shop_ring_cursor++ & (kImmortalOpenShopRingSize - 1u)];
    std::memcpy(slot.root_buf, root_view_name.c_str(), root_view_name.size() + 1u);
    std::memcpy(slot.child_buf, child_control_name.c_str(), child_control_name.size() + 1u);
    std::snprintf(slot.actor_buf, sizeof(slot.actor_buf), "%u", spouse_actor_key);
    slot.root_node = NativePaStringNode{slot.root_buf, 0u, -1, 0};
    slot.child_node = NativePaStringNode{slot.child_buf, 0u, -1, 0};
    slot.actor_node = NativePaStringNode{slot.actor_buf, 0u, -1, 0};

    NativePaString root_str{&slot.root_node};
    NativePaString child_str{&slot.child_node};
    NativeOpenUIValue actor_val{};
    actor_val.val_type = 4u;
    actor_val.str = NativePaString{&slot.actor_node};
    NativeOpenUIParam actor_param{};
    actor_param.param_type = 5u;
    actor_param.data = &actor_val;
    actor_param.count = 1u;
    actor_param.capacity = 1u;
    // Step 1: op_code = 9 invokes vt[+0x498] (NpcBuyStore2 / NpcSellStore / ItemSocket::setTargetActor),
    // binding the married spouse actor_key and char_idx.
    NativeOpenUIArgs bind_args{};
    bind_args.op_code = 9u;
    bind_args.data = &actor_param;
    bind_args.count = 1u;
    bind_args.capacity = 1u;

    // Optional Step 2 (Witch Workshop / ItemSocket): op_code = 0x13 with param_type = 0x0A
    // ("SocketType" = "Add" | "Equip" | "Unequip") invokes ItemSocket::vt[+0x490] to select mode and rebuild tabs.
    NativeOpenUIValue sock_vals[2]{};
    NativeOpenUIParam sock_param{};
    NativeOpenUIArgs sock_args{};
    const bool send_socket_mode = (socket_type_cstr != nullptr && socket_type_cstr[0] != '\0');
    if (send_socket_mode) {
        std::snprintf(slot.key_buf, sizeof(slot.key_buf), "%s", "SocketType");
        std::snprintf(slot.val_buf, sizeof(slot.val_buf), "%s", socket_type_cstr);
        slot.key_node = NativePaStringNode{slot.key_buf, 0u, -1, 0};
        slot.val_node = NativePaStringNode{slot.val_buf, 0u, -1, 0};
        sock_vals[0].val_type = 3u;
        sock_vals[0].str = NativePaString{&slot.key_node};
        sock_vals[1].val_type = 5u;
        sock_vals[1].str = NativePaString{&slot.val_node};
        sock_param.param_type = 0x0Au;
        sock_param.data = sock_vals;
        sock_param.count = 2u;
        sock_param.capacity = 2u;
        sock_args.op_code = 0x13u;
        sock_args.data = &sock_param;
        sock_args.count = 1u;
        sock_args.capacity = 1u;
    }

    // Step 3: op_code = 16 (0x10) invokes UIGamePlayControlRoot::show (vt[+0x20]) on the UI thread queue.
    NativeOpenUIArgs show_args{};
    show_args.op_code = 16u;
    show_args.data = nullptr;
    show_args.count = 0u;
    show_args.capacity = 0u;
    uint64_t zero_stage_uid = 0u;

    __try {
        auto notify = reinterpret_cast<FnUiOpenEventNotify>(syms.fn_ui_open_event_notify);
        notify(channel, self_actor_key, &root_str, &child_str, &zero_stage_uid, &bind_args);
        if (send_socket_mode) {
            notify(channel, self_actor_key, &root_str, &child_str, &zero_stage_uid, &sock_args);
        }
        notify(channel, self_actor_key, &root_str, &child_str, &zero_stage_uid, &show_args);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_dispatch_hide_store_ui(
    const ResolvedSpouseSymbols& syms,
    uint32_t self_actor_key,
    const std::string& root_view_name,
    const std::string& child_control_name) noexcept {
    void* channel = nullptr;
    if (!seh_read_ui_store_channel(syms, channel) || !channel || syms.fn_ui_open_event_notify == 0) {
        return false;
    }
    if (root_view_name.empty() || root_view_name.size() >= sizeof(ImmortalOpenShopSlot::root_buf) ||
        child_control_name.empty() || child_control_name.size() >= sizeof(ImmortalOpenShopSlot::child_buf)) {
        return false;
    }
    auto& slot = g_open_shop_ring[g_open_shop_ring_cursor++ & (kImmortalOpenShopRingSize - 1u)];
    std::memcpy(slot.root_buf, root_view_name.c_str(), root_view_name.size() + 1u);
    std::memcpy(slot.child_buf, child_control_name.c_str(), child_control_name.size() + 1u);
    slot.root_node = NativePaStringNode{slot.root_buf, 0u, -1, 0};
    slot.child_node = NativePaStringNode{slot.child_buf, 0u, -1, 0};

    NativePaString root_str{&slot.root_node};
    NativePaString child_str{&slot.child_node};
    NativeOpenUIArgs hide_args{};
    hide_args.op_code = 17u; // 0x11 = UIGamePlayControlRoot::hide (vt[+0x28])
    uint64_t zero_stage_uid = 0u;
    __try {
        reinterpret_cast<FnUiOpenEventNotify>(syms.fn_ui_open_event_notify)(
            channel, self_actor_key, &root_str, &child_str, &zero_stage_uid, &hide_args);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// v1.6.0 Native CharacterPartManager::changePartPrefabs (verified at 0x30F6280, 0x30FED57, 0x30FEA90 on v1.0.0.4014).
struct EngineRemovePartEntry {
    void* part_name_pa_str = nullptr; // +0x00: engine-owned PAStringPayload*
    uint64_t pad = 0;                 // +0x08
};
static_assert(sizeof(EngineRemovePartEntry) == 0x10, "EngineRemovePartEntry must match 0x10-byte stride");

struct EngineAddPartEntry {
    void* part_name_pa_str = nullptr; // +0x00: engine-owned PAStringPayload*
    uint8_t flag_08 = 0x00;           // +0x08
    uint8_t flag_09 = 0xFF;           // +0x09 (0xFF00 word init at 0x30FED61)
    uint8_t flag_0a = 0x00;           // +0x0A
    uint8_t pad_0b = 0x00;            // +0x0B
    uint32_t field_0c = 0;            // +0x0C
    void* ref_10 = nullptr;           // +0x10
    void* ref_18 = nullptr;           // +0x18
    uint64_t vec_20[2] = {0, 0};      // +0x20..+0x2F
    uint64_t vec_30[2] = {0, 0};      // +0x30..+0x3F
    void* str_40 = nullptr;           // +0x40: g_empty_pa_string_sentinel
    uint8_t flags_48[3] = {0, 0, 0};  // +0x48..+0x4A
    uint8_t pad_4b[5] = {};           // +0x4B..+0x4F
    uint64_t vec_50[2] = {0, 0};      // +0x50..+0x5F
    void* ref_60 = nullptr;           // +0x60
    void* opt_vt_68 = nullptr;        // +0x68: g_empty_part_opt_sentinel
    int32_t opt_id_70 = -1;           // +0x70: -1
    int32_t pad_74 = 0;               // +0x74
};
static_assert(sizeof(EngineAddPartEntry) == 0x78, "EngineAddPartEntry must match 0x78-byte stride");

struct EnginePartSpan {
    const void* data = nullptr;
    uint32_t count = 0;
    uint32_t pad = 0;
};
using FnChangePartPrefabs = void(__fastcall*)(
    void* part_mgr,
    const EnginePartSpan* remove_parts,
    const EnginePartSpan* add_parts,
    uint8_t flag);

// Native voiced AI dialog lookup & playback (verified in CrimsonDesert.exe v1.0.0.3999: 0x291EA80 and 0x6416C0).
struct AiDialogEntryVec {
    const uint8_t* data;
    uint32_t count;
    uint32_t pad;
};
struct AiDialogSpeakerInner {
    void* data;
    uint32_t count;
    uint32_t pad;
};
struct AiDialogSpeakerOuter {
    AiDialogSpeakerInner* first;
    uint64_t second;
};
using FnFindAiDialogEntries = const AiDialogEntryVec*(__fastcall*)(
    void* ai_dialog_mgr,
    const void* target_actor,
    const void* speaker_actor,
    uint16_t ai_dialog_type_idx,
    uint32_t* out_group_id);
using FnPlayAiDialog = void(__fastcall*)(
    void* ai_dialog_player,
    uint16_t ai_dialog_type_idx,
    uint32_t group_id,
    const AiDialogEntryVec* entries_view,
    const AiDialogSpeakerOuter* speaker_list,
    const uint32_t* speaker_actor_key,
    uint8_t source_priority);

// Exact 13-byte (0x0D) wire token matching the cloned 0x080E Troc handler payload contract.
#pragma pack(push, 1)
struct NaxServerSpouseWireToken {
    uint16_t opcode = kOpcodePickUpItemOnceTimer;
    uint8_t tag = 0xFCu;
    uint32_t magic = 0x4A53584Eu; // 'NXSJ'
    uint32_t seq = 0;
    uint16_t slot_idx = 0;
};
#pragma pack(pop)
static_assert(sizeof(NaxServerSpouseWireToken) == 0x0D, "NaxServerSpouseWireToken must match 13-byte 0x080E contract");

enum class ServerCmdKind : uint8_t {
    MirrorDynamicInteractions = 0,
    SummonSpouse = 1,
    JoinSpouseParty = 2,
    LeaveSpouseParty = 3,
    EquipSpouseWeapon = 4,
    SyncSpouseCombat = 5,
    MountSpouseOnVehicle = 6,
    DismountSpouseFromVehicle = 7,
    CastWitchMagic = 8,
    AlignSpouseForKiss = 9,
};

enum class FeedbackKind : uint8_t {
    DynamicMirror = 0,
    SummonSpouse = 1,
    AffectionBuff = 2,
    SpouseParty = 3,
    EquipWeapon = 4,
    SpouseCombat = 5,
    SpouseRide = 6,
    WitchMagic = 7,
    SpouseSpeak = 8,
    AffectionBanterOnly = 9,
    CheekKissStarted = 10,
};

struct NaxServerSpouseCmd {
    uint32_t seq = 0;
    uint8_t cmd_kind = 0;
    uint8_t seed_from_char_info = 0;
    uint8_t inject_count = 0;
    uint8_t auto_follow = 0;
    uint32_t target_actor_key = 0;
    uint16_t expected_char_idx = kInvalidIndex16;
    uint16_t self_char_idx = kInvalidIndex16;
    uint16_t shop_360_idx = kInvalidIndex16;
    uint16_t shop_120_idx = kInvalidIndex16;
    uint16_t func_talk_360_idx = kInvalidIndex16;
    uint16_t item_idx = kInvalidIndex16;
    uint16_t vehicle_info_idx = kInvalidIndex16;
    uint16_t witch_offense_skill_idx = kInvalidIndex16;
    uint16_t witch_blessing_skill_idx = kInvalidIndex16;
    uint8_t combat_passive = 0;
    uint8_t sync_aggro = 0;
    uint8_t witch_school = 0;
    uint8_t witch_blessing_enabled = 0;
    uint32_t vehicle_actor_key = 0;
    float kiss_offset_x = 0.0f;
    float kiss_offset_z = 0.48f;
    float kiss_spouse_yaw = 0.0f;
    uint8_t kiss_teleport_needed = 0;
    uint8_t kiss_apply_buff = 0;
    uint16_t kiss_buff_skill_idx = kInvalidIndex16;
    uint16_t inject_keys[kMaxRomanceKeysPerCmd] = {};
};

constexpr size_t kServerCmdSlotCount = 16; // power of 2
struct NaxServerSpouseCmdSlot {
    std::atomic<uint32_t> ready_seq{0};
    std::atomic<uint64_t> dispatched_ms{0};
    NaxServerSpouseCmd data{};
};

struct ServerSpouseFeedback {
    uint8_t kind = 0;
    uint8_t status = 0; // DynamicMirror: 0=ignored,1=appended,2=already-present,3=not-found,4=fault; Summon: 1=summoned,2=not-married,4=fault; Buff: 1=applied,4=fault
    uint16_t primary_key = kInvalidIndex16;
    uint32_t actor_key = 0;
    uint32_t new_count = 0;
    uint32_t detail = 0;
};

constexpr uint32_t kFeedbackRingCap = 32; // power of 2
struct ServerFeedbackRing {
    std::atomic_flag producer_lock = ATOMIC_FLAG_INIT;
    std::atomic<uint32_t> write_idx{0};
    std::atomic<uint32_t> read_idx{0};
    ServerSpouseFeedback items[kFeedbackRingCap] = {};
};

ResolvedSpouseSymbols g_server_syms{};
std::atomic<bool> g_server_syms_ready{false};
std::atomic<bool> g_server_shutdown{false};
std::atomic<uint32_t> g_server_cmd_seq{1};
NaxServerSpouseCmdSlot g_server_cmd_slots[kServerCmdSlotCount]{};
std::atomic<uint32_t> g_observed_enemy_count{0};
std::atomic<uint64_t> g_observed_enemy_count_ms{0};

alignas(16) uint8_t g_spouse_handler_storage[kMaxServerHandlerSize] = {};
uintptr_t g_spouse_handler_vtable_storage[kServerHandlerVtableSlots + 1] = {};
std::atomic<bool> g_spouse_handler_ready{false};

// Zero-code-patch heap vtable wrapper for TrocTrInteractionDoStepReq (0x0B3D) to trigger Affection Buff.
alignas(16) uintptr_t g_dostep_vtable_storage[kServerHandlerVtableSlots + 1] = {};
std::atomic<void*> g_dostep_handler_obj{nullptr};
std::atomic<uintptr_t*> g_dostep_orig_vtable{nullptr};
std::atomic<FnTrocHandlerExec> g_dostep_orig_fn{nullptr};
std::atomic<bool> g_affection_buff_enabled{false};
std::atomic<uint16_t> g_affection_buff_skill_idx{kInvalidIndex16};
std::atomic<uint64_t> g_affection_buff_cooldown_ms{5000};
std::atomic<uint64_t> g_last_affection_buff_ms{0};
std::atomic<uint32_t> g_affection_keys[kMaxTrackedAffectionKeys]{};
std::atomic<uint32_t> g_affection_key_count{0};
std::atomic<bool> g_real_lip_kiss_enabled{false};
std::atomic<uint32_t> g_cheekkiss_interaction_key{0};

constexpr size_t kMaxTrackedTalkKeys = 128;
std::atomic<bool> g_spouse_speak_hook_enabled{false};
std::atomic<uint32_t> g_spouse_talk_keys[kMaxTrackedTalkKeys]{};
std::atomic<uint32_t> g_spouse_talk_key_count{0};
std::atomic<uint64_t> g_last_spouse_speak_ms{0};
std::atomic<uint64_t> g_last_affection_banter_ms{0};

struct LazyPatchedRideStatSlot {
    std::atomic<uint8_t*> ptr{nullptr};
    uint16_t idx = kInvalidIndex16;
    uint8_t orig_max_seats = 1;
};
constexpr size_t kMaxLazyPatchedRideStats = 64;
LazyPatchedRideStatSlot g_lazy_patched_ride_stats[kMaxLazyPatchedRideStats]{};

void record_lazy_ride_stat_patch_and_bump(uint16_t rs_idx, uint8_t* rinfo) noexcept {
    if (!rinfo || rs_idx == kInvalidIndex16) {
        return;
    }
    __try {
        if (rinfo[0x12] != 1u) {
            return;
        }
        for (size_t i = 0; i < kMaxLazyPatchedRideStats; ++i) {
            uint8_t* cur = g_lazy_patched_ride_stats[i].ptr.load(std::memory_order_acquire);
            if (cur == rinfo) {
                rinfo[0x12] = 2u;
                MemoryBarrier();
                return;
            }
            if (cur == nullptr) {
                uint8_t* expected = nullptr;
                if (g_lazy_patched_ride_stats[i].ptr.compare_exchange_strong(
                        expected, rinfo, std::memory_order_acq_rel)) {
                    g_lazy_patched_ride_stats[i].idx = rs_idx;
                    g_lazy_patched_ride_stats[i].orig_max_seats = 1u;
                    rinfo[0x12] = 2u;
                    MemoryBarrier();
                    return;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool seh_read_u8(const uint8_t* p, uint8_t& out_val) noexcept {
    out_val = 0;
    if (!p) return false;
    __try {
        out_val = *p;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_val = 0;
        return false;
    }
}

bool seh_write_u8(uint8_t* p, uint8_t val) noexcept {
    if (!p) return false;
    __try {
        *p = val;
        MemoryBarrier();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

ServerFeedbackRing& feedback_ring() {
    static ServerFeedbackRing ring;
    return ring;
}

void push_server_feedback(const ServerSpouseFeedback& item) noexcept {
    auto& ring = feedback_ring();
    // Non-blocking try-lock protects MPSC producers (0x080E and 0x0B3D server workers) without ever stalling a worker thread.
    if (ring.producer_lock.test_and_set(std::memory_order_acquire)) {
        return;
    }
    const uint32_t w = ring.write_idx.load(std::memory_order_relaxed);
    const uint32_t r = ring.read_idx.load(std::memory_order_acquire);
    if ((w - r) < kFeedbackRingCap) {
        ring.items[w & (kFeedbackRingCap - 1u)] = item;
        ring.write_idx.store(w + 1u, std::memory_order_release);
    }
    ring.producer_lock.clear(std::memory_order_release);
}

bool is_in_module(uintptr_t va, uintptr_t module_base, uint32_t image_size) noexcept {
    if (!va || !module_base || image_size == 0) return false;
    return va >= module_base && (va - module_base) < static_cast<uintptr_t>(image_size);
}

bool is_in_range(uintptr_t va, uintptr_t base, size_t size) noexcept {
    if (!va || !base || size == 0) return false;
    return va >= base && (va - base) < size;
}

bool is_executable_code_ptr(uintptr_t va) noexcept {
    if (va < 0x10000) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(reinterpret_cast<LPCVOID>(va), &mbi, sizeof(mbi)) == 0) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) return false;
    const DWORD prot = mbi.Protect & 0xFFu;
    return prot == PAGE_EXECUTE || prot == PAGE_EXECUTE_READ ||
           prot == PAGE_EXECUTE_READWRITE || prot == PAGE_EXECUTE_WRITECOPY;
}

bool has_valid_engine_tls() noexcept {
    __try {
        auto** tls_array = reinterpret_cast<void**>(__readgsqword(0x58));
        if (!tls_array) return false;
        return tls_array[0] != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_resolve_rip_checked(const uint8_t* instr_ptr, uintptr_t instr_va,
    const uint8_t* expected_prefix, size_t prefix_len, size_t disp_offset, size_t instr_len,
    uintptr_t& out_target) noexcept {
    out_target = 0;
    __try {
        if (!instr_ptr) return false;
        if (expected_prefix && prefix_len > 0 && std::memcmp(instr_ptr, expected_prefix, prefix_len) != 0) {
            return false;
        }
        out_target = nax::resolve_rip_relative(instr_ptr, instr_va, disp_offset, instr_len);
        return out_target != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_target = 0;
        return false;
    }
}

struct TickObjProbe {
    void* tick_obj = nullptr;
    uintptr_t* orig_vtable = nullptr;
    uintptr_t orig_rtti_col = 0;
    uintptr_t orig_fn_va = 0;
    size_t slot_count = 0;
    bool chained_from_other_asi = false;
    size_t prior_chain_count = 0;
    uintptr_t prior_chain[kMaxVtableChainEntries] = {};
};

bool seh_probe_tick_obj(const ResolvedSpouseSymbols& syms, void* already_hooked_obj,
    uintptr_t* already_hooked_vt, SimulationTickFn self_hook_fn,
    TickObjProbe& out, bool& out_already_hooked) noexcept {
    out = TickObjProbe{};
    out_already_hooked = false;
    __try {
        if (!syms.g_game_client || !syms.code_base || syms.code_size == 0) return false;
        auto* game_client = reinterpret_cast<const uint8_t*>(*syms.g_game_client);
        if (!game_client) return false;
        auto* actor_mgr = *reinterpret_cast<const uint8_t* const*>(game_client + 0x30);
        if (!actor_mgr) return false;
        void* tick_obj = *reinterpret_cast<void* const*>(actor_mgr + kTickObjOffset);
        if (!tick_obj) return false;
        auto* cur_vt = *reinterpret_cast<uintptr_t* const*>(tick_obj);
        if (!cur_vt) return false;

        const uintptr_t vt_va = reinterpret_cast<uintptr_t>(cur_vt);
        const bool vt_in_exe = is_in_module(vt_va, syms.module_base, syms.image_size);
        const uintptr_t self_va = reinterpret_cast<uintptr_t>(self_hook_fn);

        if (tick_obj == already_hooked_obj && (cur_vt == already_hooked_vt || cur_vt[kTickVtableSlot] == self_va)) {
            out_already_hooked = true;
            return true;
        }

        for (size_t i = 0; i < kTickVtableSlot; ++i) {
            if (!is_in_range(cur_vt[i], syms.code_base, syms.code_size)) {
                return false;
            }
        }

        const uintptr_t fn_va = cur_vt[kTickVtableSlot];
        bool chained = false;
        if (vt_in_exe) {
            static constexpr uint8_t kExpectedStub[7] = {0x88, 0x91, 0xD6, 0x01, 0x00, 0x00, 0xC3};
            if (!is_in_range(fn_va, syms.code_base, syms.code_size) ||
                fn_va + sizeof(kExpectedStub) > syms.code_base + syms.code_size ||
                std::memcmp(reinterpret_cast<const void*>(fn_va), kExpectedStub, sizeof(kExpectedStub)) != 0) {
                return false;
            }
        } else {
            if (fn_va == self_va || !is_executable_code_ptr(fn_va)) return false;
            if (!is_in_module(cur_vt[-1], syms.module_base, syms.image_size)) return false;
            chained = true;
        }

        size_t count = kTickVtableSlot + 1;
        for (size_t i = kTickVtableSlot + 1; i < kMaxVtableSlots; ++i) {
            if (!is_in_range(cur_vt[i], syms.code_base, syms.code_size)) {
                break;
            }
            ++count;
        }

        size_t prior_count = 0;
        if (!vt_in_exe && cur_vt[count] == 0 && cur_vt[count + 1] == kVtableChainMagic) {
            const size_t footer_cnt = static_cast<size_t>(cur_vt[count + 2]);
            if (footer_cnt <= kMaxVtableChainEntries) {
                for (size_t i = 0; i < footer_cnt; ++i) {
                    const uintptr_t member = cur_vt[count + 3 + i];
                    if (member == self_va) {
                        out_already_hooked = true;
                        return true;
                    }
                    out.prior_chain[prior_count++] = member;
                }
            }
        }
        out.prior_chain_count = prior_count;
        out.tick_obj = tick_obj;
        out.orig_vtable = cur_vt;
        out.orig_rtti_col = cur_vt[-1];
        out.orig_fn_va = fn_va;
        out.slot_count = count;
        out.chained_from_other_asi = chained;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = TickObjProbe{};
        out_already_hooked = false;
        return false;
    }
}

bool seh_copy_and_cas_vtable(const TickObjProbe& probe, uintptr_t* dest_storage, uintptr_t hook_fn_va) noexcept {
    __try {
        dest_storage[0] = probe.orig_rtti_col;
        std::memcpy(dest_storage + 1, probe.orig_vtable, probe.slot_count * sizeof(uintptr_t));
        dest_storage[1 + kTickVtableSlot] = hook_fn_va;
        dest_storage[1 + probe.slot_count] = 0;
        dest_storage[2 + probe.slot_count] = kVtableChainMagic;
        size_t out_chain_cnt = 0;
        for (size_t i = 0; i < probe.prior_chain_count && out_chain_cnt + 1 < kMaxVtableChainEntries; ++i) {
            dest_storage[4 + probe.slot_count + out_chain_cnt++] = probe.prior_chain[i];
        }
        dest_storage[4 + probe.slot_count + out_chain_cnt++] = hook_fn_va;
        dest_storage[3 + probe.slot_count] = out_chain_cnt;
        void* prev = InterlockedCompareExchangePointer(
            reinterpret_cast<PVOID*>(probe.tick_obj),
            reinterpret_cast<PVOID>(dest_storage + 1),
            reinterpret_cast<PVOID>(probe.orig_vtable));
        return prev == reinterpret_cast<PVOID>(probe.orig_vtable);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct InfoMgrView {
    const uint8_t* arr = nullptr;
    uint32_t count = 0;
};

bool seh_get_info_mgr_view(void** global_ptr, InfoMgrView& out) noexcept {
    out = InfoMgrView{};
    __try {
        if (!global_ptr) return false;
        const auto* mgr = reinterpret_cast<const uint8_t*>(*global_ptr);
        if (!mgr) return false;
        const auto* arr = *reinterpret_cast<const uint8_t* const*>(mgr + 0x18);
        const uint32_t cnt = *reinterpret_cast<const uint32_t*>(mgr + 0x20);
        if (!arr || cnt == 0 || cnt > 200000) return false;
        out.arr = arr;
        out.count = cnt;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = InfoMgrView{};
        return false;
    }
}

bool seh_read_info_entry(const InfoMgrView& view, uint32_t idx, uint32_t& out_key,
    const uint8_t*& out_name_obj, uint8_t*& out_info_ptr) noexcept {
    out_key = 0;
    out_name_obj = nullptr;
    out_info_ptr = nullptr;
    if (!view.arr || idx >= view.count) return false;
    __try {
        const uint8_t* e = view.arr + static_cast<size_t>(idx) * kInfoEntryStride;
        out_key = *reinterpret_cast<const uint32_t*>(e + 0x00);
        out_name_obj = *reinterpret_cast<const uint8_t* const*>(e + 0x08);
        out_info_ptr = *reinterpret_cast<uint8_t* const*>(e + 0x20);
        return out_info_ptr != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_pa_string(const uint8_t* str_obj, char* buf, size_t buf_cap, size_t& out_len) noexcept {
    out_len = 0;
    if (!str_obj || !buf || buf_cap == 0) return false;
    buf[0] = '\0';
    __try {
        const char* p = *reinterpret_cast<const char* const*>(str_obj + 0x00);
        const uint32_t len = *reinterpret_cast<const uint32_t*>(str_obj + 0x08);
        if (!p || len == 0 || len > 4096) return false;
        const size_t copy_len = (len < buf_cap - 1) ? len : (buf_cap - 1);
        std::memcpy(buf, p, copy_len);
        buf[copy_len] = '\0';
        out_len = copy_len;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        buf[0] = '\0';
        out_len = 0;
        return false;
    }
}

std::string read_pa_str(const uint8_t* str_obj) {
    char buf[256];
    size_t len = 0;
    if (seh_read_pa_string(str_obj, buf, sizeof(buf), len)) {
        return std::string(buf, len);
    }
    return {};
}

bool seh_read_char_job_fields(const uint8_t* char_info, bool& out_is_marriageable, uint16_t& out_npc_idx) noexcept {
    out_is_marriageable = false;
    out_npc_idx = kInvalidIndex16;
    if (!char_info) return false;
    __try {
        out_is_marriageable = (char_info[0x20] != 0);
        out_npc_idx = *reinterpret_cast<const uint16_t*>(char_info + kCharInfoNpcIdxOffset);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_npc_job_fields(const uint8_t* npc_info, uint16_t& out_store_idx, uint64_t& out_func_mask) noexcept {
    out_store_idx = kInvalidIndex16;
    out_func_mask = 0;
    if (!npc_info) return false;
    __try {
        out_store_idx = *reinterpret_cast<const uint16_t*>(npc_info + 0x12);
        out_func_mask = *reinterpret_cast<const uint64_t*>(npc_info + 0x18);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_char_interaction_array(const uint8_t* char_info, size_t vec_offset,
    uint16_t*& out_ptr, uint32_t& out_count, uint32_t& out_cap) noexcept {
    out_ptr = nullptr;
    out_count = 0;
    out_cap = 0;
    if (!char_info) return false;
    __try {
        out_ptr = *reinterpret_cast<uint16_t* const*>(char_info + vec_offset);
        out_count = *reinterpret_cast<const uint32_t*>(char_info + vec_offset + 8u);
        out_cap = *reinterpret_cast<const uint32_t*>(char_info + vec_offset + 12u);
        if (out_count > kMaxSaneCharInteractions) return false;
        if (out_count > 0 && !out_ptr) return false;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_ptr = nullptr;
        out_count = 0;
        out_cap = 0;
        return false;
    }
}

bool seh_copy_char_interactions(const uint16_t* src, uint32_t count, uint16_t* dst) noexcept {
    if (count == 0) return true;
    if (!src || !dst || count > kMaxSaneCharInteractions) return false;
    __try {
        std::memcpy(dst, src, static_cast<size_t>(count) * sizeof(uint16_t));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Publishes an augmented interaction buffer onto CharacterInfo + vec_offset (+0x208 or +0x218).
// Writes data pointer and capacity before publishing the larger count so concurrent readers never read past orig_ptr.
bool seh_apply_char_interaction_array(uint8_t* char_info, size_t vec_offset,
    uint16_t* new_ptr, uint32_t new_count, uint32_t new_cap) noexcept {
    if (!char_info || !new_ptr || new_count == 0 || new_count > new_cap) return false;
    __try {
        *reinterpret_cast<uint16_t**>(char_info + vec_offset) = new_ptr;
        *reinterpret_cast<uint32_t*>(char_info + vec_offset + 12u) = new_cap;
        MemoryBarrier();
        *reinterpret_cast<uint32_t*>(char_info + vec_offset + 8u) = new_count;
        MemoryBarrier();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Shrinks count in-place while keeping a valid non-null buffer pointer alive during live gameplay toggles
// so concurrent readers never observe nullptr with a non-zero count.
bool seh_shrink_char_interaction_count_live(uint8_t* char_info, size_t vec_offset, uint32_t orig_count) noexcept {
    if (!char_info) return false;
    __try {
        *reinterpret_cast<uint32_t*>(char_info + vec_offset + 8u) = orig_count;
        MemoryBarrier();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Writes extra keys into an already-valid buffer with spare capacity and publishes the enlarged count without changing ptr.
bool seh_append_char_interactions_inplace(uint8_t* char_info, size_t vec_offset,
    uint16_t* buf_ptr, uint32_t orig_count, const uint16_t* full_keys, uint32_t new_count) noexcept {
    if (!char_info || !buf_ptr || !full_keys || new_count <= orig_count) return false;
    __try {
        for (uint32_t i = orig_count; i < new_count; ++i) {
            buf_ptr[i] = full_keys[i];
        }
        MemoryBarrier();
        *reinterpret_cast<uint32_t*>(char_info + vec_offset + 8u) = new_count;
        MemoryBarrier();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Restores the exact original pointer, count, and capacity onto CharacterInfo + vec_offset (+0x208 or +0x218).
// Must only be invoked while quiesced outside the live world (no world actors running getInteractions).
bool seh_restore_char_interaction_array(uint8_t* char_info, size_t vec_offset,
    uint16_t* orig_ptr, uint32_t orig_count, uint32_t orig_cap) noexcept {
    if (!char_info) return false;
    __try {
        *reinterpret_cast<uint32_t*>(char_info + vec_offset + 8u) = orig_count;
        MemoryBarrier();
        *reinterpret_cast<uint16_t**>(char_info + vec_offset) = orig_ptr;
        *reinterpret_cast<uint32_t*>(char_info + vec_offset + 12u) = orig_cap;
        MemoryBarrier();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct RawPlayerState {
    bool ready = false;
    bool is_loading = false;
    const uint8_t* self_player = nullptr;
    const uint8_t* self_comps = nullptr;
    const uint8_t* actor_mgr = nullptr;
    uint32_t self_actor_key = 0;
    uint32_t self_session_id = 0;
    uint16_t self_char_idx = kInvalidIndex16;
};

bool seh_read_player_state(const ResolvedSpouseSymbols& syms, RawPlayerState& out) noexcept {
    out = RawPlayerState{};
    __try {
        if (!syms.g_game_client || !syms.g_client_net) return false;
        const auto* client_net = reinterpret_cast<const uint8_t*>(*syms.g_client_net);
        if (!client_net || client_net[0x112] == 0) return false;
        const auto* game_client = reinterpret_cast<const uint8_t*>(*syms.g_game_client);
        if (!game_client) return false;

        // Loading screen guard 1: game_client + 0x60 -> +loading_state_offset (0x254 in v2.07.01) in 1..(term-1).
        const auto* loading_mgr = *reinterpret_cast<const uint8_t* const*>(game_client + 0x60);
        if (loading_mgr) {
            const uint8_t load_state = loading_mgr[syms.loading_state_offset];
            if (load_state >= 1u && load_state < syms.loading_terminal_state) {
                out.is_loading = true;
                return false;
            }
        }

        const auto* actor_mgr = *reinterpret_cast<const uint8_t* const*>(game_client + 0x30);
        if (!actor_mgr) return false;

        const auto* sp = *reinterpret_cast<const uint8_t* const*>(actor_mgr + 0x50);
        const auto* su = *reinterpret_cast<const uint8_t* const*>(actor_mgr + 0x58);
        if (!sp) return false;

        const auto* comps = *reinterpret_cast<const uint8_t* const*>(sp + 0x68);
        if (!comps) return false;

        // Loading screen guard 2: transform + 0x3DC != 0.
        const auto* tf = *reinterpret_cast<const uint8_t* const*>(comps + 0x1A0);
        if (!tf || tf[0x3DC] != 0) return false;

        const uint32_t self_key = *reinterpret_cast<const uint32_t*>(sp + 0x60);
        if (self_key == 0) return false;

        uint16_t self_char_idx = kInvalidIndex16;
        const auto* status_comp = *reinterpret_cast<const uint8_t* const*>(comps + 0x20);
        if (status_comp) {
            self_char_idx = *reinterpret_cast<const uint16_t*>(status_comp + 0x30);
        }

        uint32_t user_key = 0;
        if (su) {
            user_key = *reinterpret_cast<const uint32_t*>(su + 0x60);
        }
        const uint32_t client_sess = *reinterpret_cast<const uint32_t*>(sp + 0x58);

        out.ready = true;
        out.self_player = sp;
        out.self_comps = comps;
        out.actor_mgr = actor_mgr;
        out.self_actor_key = self_key;
        out.self_session_id = (user_key != 0) ? user_key : client_sess;
        out.self_char_idx = self_char_idx;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = RawPlayerState{};
        return false;
    }
}

bool seh_get_actor_container(const uint8_t* actor_mgr,
    uint8_t* const*& out_arr, uint32_t& out_cnt) noexcept {
    out_arr = nullptr;
    out_cnt = 0;
    __try {
        if (!actor_mgr) return false;
        const auto* container = *reinterpret_cast<const uint8_t* const*>(actor_mgr + 0x08);
        if (!container) return false;
        auto* const* arr = *reinterpret_cast<uint8_t* const* const*>(container + 0x58);
        const uint32_t cnt = *reinterpret_cast<const uint32_t*>(container + 0x60);
        if (!arr || cnt == 0 || cnt > kMaxLoadedActors) return false;
        out_arr = arr;
        out_cnt = cnt;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct LiveNpcProbe {
    uint8_t* actor = nullptr;
    uint8_t* inter_comp = nullptr;
    uint32_t actor_key = 0;
    uint16_t char_idx = kInvalidIndex16;
    uint32_t npc_id = 0;
    uint32_t dyn_count = 0;
};

bool seh_probe_loaded_npc(uint8_t* const* arr, uint32_t idx, uint32_t self_actor_key, LiveNpcProbe& out) noexcept {
    out = LiveNpcProbe{};
    __try {
        uint8_t* a = arr[idx];
        if (!a) return false;
        const uint32_t akey = *reinterpret_cast<const uint32_t*>(a + 0x60);
        if (akey == 0 || akey == self_actor_key) return false;
        const auto* info = *reinterpret_cast<const uint8_t* const*>(a + 0x88);
        const auto* comps = *reinterpret_cast<const uint8_t* const*>(a + 0x68);
        if (!info || !comps) return false;
        const uint8_t atype = info[1];
        if (atype == kActorTypeGimmick || atype == 0) return false;
        const auto* status_comp = *reinterpret_cast<const uint8_t* const*>(comps + 0x20);
        auto* inter_comp = *reinterpret_cast<uint8_t* const*>(comps + 0x98);
        if (!status_comp || !inter_comp) return false;
        const uint16_t cidx = *reinterpret_cast<const uint16_t*>(status_comp + 0x30);
        if (cidx == kInvalidIndex16) return false;
        uint32_t npc_id = 0;
        const auto* status_sub = *reinterpret_cast<const uint8_t* const*>(status_comp + 0x28);
        if (status_sub) {
            npc_id = *reinterpret_cast<const uint32_t*>(status_sub + 0x28);
        }
        const uint32_t dyn_cnt = *reinterpret_cast<const uint32_t*>(inter_comp + 0x88);
        out.actor = a;
        out.inter_comp = inter_comp;
        out.actor_key = akey;
        out.char_idx = cidx;
        out.npc_id = npc_id;
        out.dyn_count = dyn_cnt;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = LiveNpcProbe{};
        return false;
    }
}

void seh_release_actor_read_lock(void* lock_holder) noexcept {
    __try {
        if (!lock_holder) {
            return;
        }
        auto* vt = *reinterpret_cast<uintptr_t* const*>(lock_holder);
        if (!vt) {
            return;
        }
        using FnUnlock = void(__fastcall*)(void*, uint8_t);
        auto fn_unlock = reinterpret_cast<FnUnlock>(vt[0x20 / sizeof(uintptr_t)]);
        if (fn_unlock) {
            fn_unlock(lock_holder, 1u);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool seh_invoke_living_together_locked(uintptr_t fn_addr, const void* misc_comp,
    uint16_t self_char_idx, uint32_t npc_id, bool& out_found, uint8_t& out_marital_state) noexcept {
    out_found = false;
    out_marital_state = 0;
    __try {
        auto fn_lookup = reinterpret_cast<FnGetLivingTogetherEntry>(fn_addr);
        const uint8_t* entry = fn_lookup(misc_comp, self_char_idx, &npc_id);
        if (entry) {
            out_found = true;
            out_marital_state = entry[0x0E];
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_found = false;
        out_marital_state = 0;
        return false;
    }
}

bool seh_query_marital_state(const ResolvedSpouseSymbols& syms, const uint8_t* self_player,
    const uint8_t* self_comps, uint16_t self_char_idx, uint32_t npc_id,
    bool& out_found, uint8_t& out_marital_state) noexcept {
    out_found = false;
    out_marital_state = 0;
    if (!self_player || !self_comps || self_char_idx == kInvalidIndex16 || npc_id == 0) return false;
    if (!syms.fn_actor_read_lock || !syms.fn_get_living_together_entry) return false;

    const uint8_t* misc_comp = nullptr;
    void* lock_holder = nullptr;
    bool locked = false;
    __try {
        misc_comp = *reinterpret_cast<const uint8_t* const*>(self_comps + 0x168);
        if (!misc_comp) return false;
        void* actor_lock = *reinterpret_cast<void* const*>(self_player + 0x08);
        if (!actor_lock) return false;

        // Pre-validate lock vtable read-lock (+0x18) and unlock (+0x20) slots before mutating lock state.
        const auto* lock_vt = *reinterpret_cast<const uintptr_t* const*>(actor_lock);
        if (!lock_vt || !is_in_range(lock_vt[3], syms.code_base, syms.code_size) ||
            !is_in_range(lock_vt[4], syms.code_base, syms.code_size)) {
            return false;
        }

        auto fn_lock = reinterpret_cast<FnActorReadLock>(syms.fn_actor_read_lock);
        fn_lock(&lock_holder, actor_lock);
        locked = (lock_holder != nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (!locked) {
        return false;
    }

    const bool ok = seh_invoke_living_together_locked(
        syms.fn_get_living_together_entry, misc_comp, self_char_idx, npc_id, out_found, out_marital_state);
    seh_release_actor_read_lock(lock_holder);
    return ok;
}

// Helper: read CharacterInfo + 0x208 static interaction keys for a given char_idx (used only when seeding an empty
// dynamic array on a confirmed married spouse so vanilla + job interactions are never lost).
// Returns false on any lookup/read fault so callers fail closed instead of wiping vanilla interactions.
bool seh_read_char_static_interactions(const ResolvedSpouseSymbols& syms, uint16_t char_idx,
    uint16_t* out_keys, uint32_t max_keys, uint32_t& out_count) noexcept {
    out_count = 0;
    if (!out_keys || max_keys == 0 || char_idx == kInvalidIndex16) return false;
    InfoMgrView char_view{};
    if (!seh_get_info_mgr_view(syms.g_char_info_mgr, char_view)) return false;
    if (char_idx >= char_view.count) return false;
    uint32_t ckey = 0;
    const uint8_t* nm_obj = nullptr;
    uint8_t* cp = nullptr;
    if (!seh_read_info_entry(char_view, char_idx, ckey, nm_obj, cp) || !cp) return false;
    uint16_t* ptr = nullptr;
    uint32_t cnt = 0;
    uint32_t cap = 0;
    if (!seh_read_char_interaction_array(cp, kCharInfoInteractionsPtrOffset, ptr, cnt, cap)) return false;
    if (cnt == 0) {
        out_count = 0;
        return true;
    }
    if (!ptr) return false;
    const uint32_t copy_cnt = (cnt < max_keys) ? cnt : max_keys;
    if (!seh_copy_char_interactions(ptr, copy_cnt, out_keys)) return false;
    out_count = copy_cnt;
    return true;
}

// Reads active Stage 3 LivingTogether / AI-state interaction keys from target_actor's current AI state
// while the caller holds target_actor's exclusive write lock (verified at 0x0244D6AB..0x0244D942).
bool seh_read_actor_stage3_ai_interactions(const uint8_t* target_actor,
    uint16_t* out_keys, uint32_t max_keys, uint32_t& out_count) noexcept {
    out_count = 0;
    if (!target_actor || !out_keys || max_keys == 0) {
        return false;
    }
    __try {
        const auto* comps = *reinterpret_cast<const uint8_t* const*>(target_actor + 0x68);
        if (!comps || reinterpret_cast<uintptr_t>(comps) < 0x10000u) return false;
        const auto* ai_comp = *reinterpret_cast<const uint8_t* const*>(comps + 0x58);
        if (!ai_comp || reinterpret_cast<uintptr_t>(ai_comp) < 0x10000u) return false;
        const auto* ai_ctx = *reinterpret_cast<const uint8_t* const*>(ai_comp + 0x90);
        if (!ai_ctx || reinterpret_cast<uintptr_t>(ai_ctx) < 0x10000u) return false;
        const auto* sh = *reinterpret_cast<const uint8_t* const*>(ai_ctx + 0x08);
        if (!sh || reinterpret_cast<uintptr_t>(sh) < 0x10000u) return false;

        if (*reinterpret_cast<const uint32_t*>(sh + 0x00) == 0u ||
            *reinterpret_cast<const int32_t*>(sh + 0x04) == -1) {
            return true;
        }
        const int32_t state_idx = *reinterpret_cast<const int32_t*>(sh + 0x08);
        if (state_idx < 0 || state_idx >= 4096) {
            return true;
        }
        const auto* ai_graph = *reinterpret_cast<const uint8_t* const*>(sh + 0x10);
        if (!ai_graph || reinterpret_cast<uintptr_t>(ai_graph) < 0x10000u) return false;
        const auto* states_base = *reinterpret_cast<const uint8_t* const*>(ai_graph + 0x50);
        if (!states_base || reinterpret_cast<uintptr_t>(states_base) < 0x10000u) return false;
        const uint8_t* cur_state = states_base + static_cast<size_t>(state_idx) * 0x170u;

        auto push_unique_s3 = [&](uint16_t k) noexcept {
            if (k == kInvalidIndex16 || out_count >= max_keys) return;
            for (uint32_t i = 0; i < out_count; ++i) {
                if (out_keys[i] == k) return;
            }
            out_keys[out_count++] = k;
        };

        // 1. Current active AI node interaction (+0x42), if cursor != 0xFFFF.
        const auto* cursor_ptr = *reinterpret_cast<const uint16_t* const*>(ai_ctx + 0x10);
        if (cursor_ptr && reinterpret_cast<uintptr_t>(cursor_ptr) >= 0x10000u) {
            const uint16_t cur = *cursor_ptr;
            const uint8_t lo = static_cast<uint8_t>(cur & 0xFFu);
            const uint8_t hi = static_cast<uint8_t>((cur >> 8) & 0xFFu);
            if (lo != 0xFFu && hi != 0xFFu) {
                const auto* nodes_arr = *reinterpret_cast<const uint8_t* const* const*>(cur_state + 0x30);
                const uint32_t nodes_cnt = *reinterpret_cast<const uint32_t*>(cur_state + 0x38);
                if (nodes_arr && reinterpret_cast<uintptr_t>(nodes_arr) >= 0x10000u &&
                    lo < nodes_cnt && nodes_cnt <= 512u) {
                    const uint8_t* node = nodes_arr[lo];
                    if (node && reinterpret_cast<uintptr_t>(node) >= 0x10000u) {
                        const uint8_t ntype = node[0x35];
                        if (ntype == 0x11u || static_cast<uint8_t>(ntype - 0x12u) <= 4u) {
                            const auto* sub_arr = *reinterpret_cast<const uint8_t* const* const*>(node + 0x98);
                            const uint32_t sub_cnt = *reinterpret_cast<const uint32_t*>(node + 0xA0);
                            if (sub_arr && reinterpret_cast<uintptr_t>(sub_arr) >= 0x10000u &&
                                hi < sub_cnt && sub_cnt <= 512u) {
                                node = sub_arr[hi];
                            } else {
                                node = nullptr;
                            }
                        }
                        if (node && reinterpret_cast<uintptr_t>(node) >= 0x10000u) {
                            push_unique_s3(*reinterpret_cast<const uint16_t*>(node + 0x42));
                        }
                    }
                }
            }
        }

        // 2. State interaction array (cur_state + 0x20, count at +0x28).
        const auto* inter_ptrs = *reinterpret_cast<const uint16_t* const* const*>(cur_state + 0x20);
        const uint32_t inter_cnt = *reinterpret_cast<const uint32_t*>(cur_state + 0x28);
        if (inter_ptrs && reinterpret_cast<uintptr_t>(inter_ptrs) >= 0x10000u &&
            inter_cnt > 0 && inter_cnt <= 64u) {
            for (uint32_t j = 0; j < inter_cnt; ++j) {
                const uint16_t* kp = inter_ptrs[j];
                if (kp && reinterpret_cast<uintptr_t>(kp) >= 0x10000u) {
                    push_unique_s3(*kp);
                }
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_count = 0;
        return false;
    }
}

// Appends one or more valid 0x38-byte DynamicInteractionData entries to comp_98 + 0x80 using the engine's native array grow.
// Layout verified in CommonInteractionActorComponent::getInteractions (0x024306DB..0x02430719):
//   +0x00: empty_pa_string_sentinel, +0x08: 0, +0x10: uint16_t interaction_key,
//   +0x18: empty_pa_string_sentinel, +0x20: 0, +0x28: 0xFFFFFFFF, +0x2C: 2, +0x2E: 0xFFFF, +0x30: 0.
// Returns: 0 = not applicable (count == 0 and !allow_seed), 1 = appended >=1, 2 = all already present, 4 = fault/invalid.
uint8_t seh_ensure_dynamic_interactions(const ResolvedSpouseSymbols& syms, const uint8_t* target_actor,
    uint8_t* inter_comp, uint16_t char_idx, const uint16_t* desired_keys, size_t desired_count,
    const ResolvedJobInteractions& job_keys, bool allow_seed_from_char_info, uint32_t& out_new_count) noexcept {
    (void)char_idx;
    out_new_count = 0;
    if (!inter_comp || !desired_keys || desired_count == 0 ||
        !syms.fn_dyn_interaction_grow || !syms.g_empty_pa_string_sentinel) {
        return 4;
    }
    __try {
        uint8_t* arr_vec = inter_comp + 0x80;
        uint8_t* data_ptr = *reinterpret_cast<uint8_t**>(arr_vec + 0x00);
        uint32_t cnt = *reinterpret_cast<const uint32_t*>(arr_vec + 0x08);
        uint32_t cap = *reinterpret_cast<const uint32_t*>(arr_vec + 0x0C);
        out_new_count = cnt;
        if (cnt == 0 && !allow_seed_from_char_info) {
            return 0; // Tier 3 CharacterInfo + 0x208 handles job-only actors without dynamic overrides.
        }
        if ((cnt > 0 && !data_ptr) || cnt >= kMaxSaneCharInteractions) {
            return 4;
        }

        // Build the flat list of keys to append (seed from Stage 3 AI interactions first, or CharacterInfo + 0x208 fallback, if starting from cnt == 0).
        uint16_t to_append[kMaxSaneCharInteractions] = {};
        uint32_t append_cnt = 0;

        auto has_key_in_existing_or_pending = [&](uint16_t candidate, bool dedup_job_family) noexcept -> bool {
            const bool cand_is_job = dedup_job_family && is_job_interaction_key(candidate, job_keys);
            for (uint32_t i = 0; i < cnt; ++i) {
                const uint16_t k = *reinterpret_cast<const uint16_t*>(
                    data_ptr + static_cast<size_t>(i) * kDynamicInteractionStride + 0x10);
                if (k == candidate || (cand_is_job && is_job_interaction_key(k, job_keys))) return true;
            }
            for (uint32_t i = 0; i < append_cnt; ++i) {
                if (to_append[i] == candidate || (cand_is_job && is_job_interaction_key(to_append[i], job_keys))) return true;
            }
            return false;
        };

        if (cnt == 0 && allow_seed_from_char_info) {
            uint16_t seed_keys[kMaxSaneCharInteractions] = {};
            uint32_t scnt = 0;
            // ONLY seed inter_comp + 0x80 when live Stage 3 AI-state interactions actually exist (scnt > 0),
            // because getInteractions (0x0244D487..0x0244DE28) returns ONLY inter_comp + 0x80 when cnt > 0 and skips
            // Stage 4 (CharacterInfo + 0x218 + CharacterInfo + 0x2E0 custom chat/talk options). When Stage 3 is empty,
            // return 0 so Stage 4 runs natively with our augmented CharacterInfo + 0x208/+0x218 arrays and full +0x2E0!
            if (!seh_read_actor_stage3_ai_interactions(target_actor, seed_keys, kMaxSaneCharInteractions, scnt) ||
                scnt == 0) {
                return 0;
            }
            for (uint32_t i = 0; i < scnt && (cnt + append_cnt) < kMaxSaneCharInteractions; ++i) {
                const uint16_t sk = seed_keys[i];
                if (sk != kInvalidIndex16 && !has_key_in_existing_or_pending(sk, false)) {
                    to_append[append_cnt++] = sk;
                }
            }
        }

        uint32_t desired_newly_added = 0;
        for (size_t i = 0; i < desired_count && (cnt + append_cnt) < kMaxSaneCharInteractions; ++i) {
            const uint16_t dk = desired_keys[i];
            if (dk == kInvalidIndex16) continue;
            if (!has_key_in_existing_or_pending(dk, true)) {
                to_append[append_cnt++] = dk;
                ++desired_newly_added;
            }
        }

        if (desired_newly_added == 0) {
            return (cnt == 0) ? 0 : 2;
        }

        const uint32_t target_cnt = cnt + append_cnt;
        if (target_cnt > cap) {
            auto fn_grow = reinterpret_cast<FnDynInteractionGrow>(syms.fn_dyn_interaction_grow);
            fn_grow(arr_vec, target_cnt);
            data_ptr = *reinterpret_cast<uint8_t**>(arr_vec + 0x00);
            const uint32_t new_cap = *reinterpret_cast<const uint32_t*>(arr_vec + 0x0C);
            if (!data_ptr || new_cap < target_cnt) {
                return 4;
            }
        }

        for (uint32_t i = 0; i < append_cnt; ++i) {
            uint8_t* slot = data_ptr + static_cast<size_t>(cnt + i) * kDynamicInteractionStride;
            std::memset(slot, 0, kDynamicInteractionStride);
            *reinterpret_cast<uintptr_t*>(slot + 0x00) = syms.g_empty_pa_string_sentinel;
            *reinterpret_cast<uint64_t*>(slot + 0x08) = 0;
            *reinterpret_cast<uint16_t*>(slot + 0x10) = to_append[i];
            *reinterpret_cast<uintptr_t*>(slot + 0x18) = syms.g_empty_pa_string_sentinel;
            *reinterpret_cast<uint64_t*>(slot + 0x20) = 0;
            *reinterpret_cast<uint32_t*>(slot + 0x28) = 0xFFFFFFFFu;
            slot[0x2C] = 2u;
            *reinterpret_cast<uint16_t*>(slot + 0x2E) = kInvalidIndex16;
            slot[0x30] = 0u;
        }
        MemoryBarrier();
        *reinterpret_cast<uint32_t*>(arr_vec + 0x08) = target_cnt;
        out_new_count = target_cnt;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 4;
    }
}

struct ActorWriteLockGuard {
    void* lock_ptr = nullptr;
    uint8_t priority_flag = 0;
    uint8_t pad[7] = {};
};

void seh_release_actor_write_lock(const ResolvedSpouseSymbols& syms, ActorWriteLockGuard& guard) noexcept {
    __try {
        if (!guard.lock_ptr || !syms.fn_actor_write_unlock) {
            return;
        }
        reinterpret_cast<FnActorWriteUnlock>(syms.fn_actor_write_unlock)(&guard);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// Acquires the target actor's exclusive write lock before mutating comp_98 + 0x80 and always releases it even on SEH fault.
uint8_t seh_ensure_dynamic_interactions_locked(const ResolvedSpouseSymbols& syms, const uint8_t* target_actor,
    uint8_t* inter_comp, uint16_t char_idx, const uint16_t* desired_keys, size_t desired_count,
    const ResolvedJobInteractions& job_keys, bool allow_seed_from_char_info, uint32_t& out_new_count) noexcept {
    out_new_count = 0;
    if (!target_actor || !inter_comp || !syms.fn_actor_write_lock || !syms.fn_actor_write_unlock) {
        return 4;
    }

    ActorWriteLockGuard guard{};
    bool locked = false;
    __try {
        void* actor_lock = *reinterpret_cast<void* const*>(target_actor + 0x08);
        if (!actor_lock) {
            return 4;
        }
        // Pre-validate lock vtable slots +0x18 (lock), +0x20 (unlock), +0x30 (waiter), +0x40 (wake) before mutating lock state.
        const auto* lock_vt = *reinterpret_cast<const uintptr_t* const*>(actor_lock);
        if (!lock_vt ||
            !is_in_range(lock_vt[3], syms.code_base, syms.code_size) ||
            !is_in_range(lock_vt[4], syms.code_base, syms.code_size) ||
            !is_in_range(lock_vt[6], syms.code_base, syms.code_size) ||
            !is_in_range(lock_vt[8], syms.code_base, syms.code_size)) {
            return 4;
        }
        reinterpret_cast<FnActorWriteLock>(syms.fn_actor_write_lock)(&guard, actor_lock, 1u);
        locked = (guard.lock_ptr != nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 4;
    }
    if (!locked) {
        return 4;
    }

    const uint8_t status = seh_ensure_dynamic_interactions(
        syms, target_actor, inter_comp, char_idx, desired_keys, desired_count, job_keys, allow_seed_from_char_info, out_new_count);
    seh_release_actor_write_lock(syms, guard);
    return status;
}

void seh_release_actor_ref(const ResolvedSpouseSymbols& syms, uint8_t* actor_ref) noexcept {
    __try {
        *reinterpret_cast<uintptr_t*>(actor_ref) = syms.actor_ref_dtor_vt;
        reinterpret_cast<FnActorRefRelease>(syms.fn_actor_ref_release)(actor_ref);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool seh_query_active_spouse_locked(const ResolvedSpouseSymbols& syms, const uint8_t* actor,
    const uint8_t* misc_comp, uint16_t player_char_idx,
    bool& out_married, uint32_t& out_npc_id, uint32_t& out_spawned_actor_key) noexcept {
    out_married = false;
    out_npc_id = 0;
    out_spawned_actor_key = 0;
    if (!actor || !misc_comp || player_char_idx == kInvalidIndex16 ||
        !syms.fn_actor_read_lock || !syms.fn_get_active_living_together_entry) {
        return false;
    }

    void* lock_holder = nullptr;
    bool locked = false;
    __try {
        void* actor_lock = *reinterpret_cast<void* const*>(actor + 0x08);
        if (!actor_lock) return false;
        const auto* lock_vt = *reinterpret_cast<const uintptr_t* const*>(actor_lock);
        if (!lock_vt ||
            !is_in_range(lock_vt[3], syms.code_base, syms.code_size) ||
            !is_in_range(lock_vt[4], syms.code_base, syms.code_size)) {
            return false;
        }
        reinterpret_cast<FnActorReadLock>(syms.fn_actor_read_lock)(&lock_holder, actor_lock);
        locked = (lock_holder != nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (!locked) return false;

    bool ok = false;
    __try {
        const uint8_t* entry = reinterpret_cast<FnGetActiveLivingTogetherEntry>(
            syms.fn_get_active_living_together_entry)(misc_comp, player_char_idx);
        if (entry) {
            out_npc_id = *reinterpret_cast<const uint32_t*>(entry + 0x00);
            out_spawned_actor_key = *reinterpret_cast<const uint32_t*>(entry + 0x04);
            out_married = is_marital_state_married(entry[0x0E]);
        }
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    seh_release_actor_read_lock(lock_holder);
    return ok;
}

bool seh_set_actor_party_leader_locked(const ResolvedSpouseSymbols& syms, const uint8_t* spouse_actor,
    uint16_t leader_char_idx, uint32_t leader_actor_key) noexcept {
    if (!spouse_actor || !syms.fn_actor_write_lock || !syms.fn_actor_write_unlock) {
        return false;
    }
    ActorWriteLockGuard guard{};
    bool locked = false;
    __try {
        void* actor_lock = *reinterpret_cast<void* const*>(spouse_actor + 0x08);
        if (!actor_lock) {
            return false;
        }
        const auto* lock_vt = *reinterpret_cast<const uintptr_t* const*>(actor_lock);
        if (!lock_vt ||
            !is_in_range(lock_vt[3], syms.code_base, syms.code_size) ||
            !is_in_range(lock_vt[4], syms.code_base, syms.code_size) ||
            !is_in_range(lock_vt[6], syms.code_base, syms.code_size) ||
            !is_in_range(lock_vt[8], syms.code_base, syms.code_size)) {
            return false;
        }
        reinterpret_cast<FnActorWriteLock>(syms.fn_actor_write_lock)(&guard, actor_lock, 1u);
        locked = (guard.lock_ptr != nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (!locked) {
        return false;
    }
    bool ok = false;
    __try {
        const auto* comps = *reinterpret_cast<const uint8_t* const*>(spouse_actor + 0x68);
        auto* status_comp = comps ? *reinterpret_cast<uint8_t* const*>(comps + 0x20) : nullptr;
        if (status_comp) {
            *reinterpret_cast<uint16_t*>(status_comp + 0x360) = leader_char_idx;
            *reinterpret_cast<uint32_t*>(status_comp + 0x364) = leader_actor_key;
            ok = true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    seh_release_actor_write_lock(syms, guard);
    return ok;
}

// Native ServerPartyActorComponent (comps + 0x108) vtable methods verified in CrimsonDesert.exe:
//   vtable[+0x148] (0x3047C89): openParty(player_party_comp, uint32_t* out_err, uint32_t max_members, uint32_t flags, uint8_t notify)
//   vtable[+0x158] (0x264A258, AIFunction_PartyJoin): joinParty(npc_party_comp, uint32_t* out_err, void* leader_player_actor)
//   vtable[+0x190] (0x25158F0 via 0x1A6A340): leaveParty(npc_party_comp, uint32_t* out_err, const uint32_t* reason_ptr, uint8_t self_leave)
bool seh_join_or_leave_spouse_party(const ResolvedSpouseSymbols& syms, const uint8_t* sp,
    uint32_t spouse_actor_key, bool join, uint32_t& out_err) noexcept {
    out_err = 0xFFFFFFFFu;
    if (!sp || spouse_actor_key == 0 || !syms.g_server_actor_mgr || !syms.fn_find_actor_by_key) {
        return false;
    }

    alignas(16) uint8_t actor_ref[0x28] = {};
    bool ref_acquired = false;
    bool ok = false;

    __try {
        void** sam_slot = *syms.g_server_actor_mgr;
        if (sam_slot && *sam_slot) {
            reinterpret_cast<FnFindActorByKey>(syms.fn_find_actor_by_key)(*sam_slot, actor_ref, spouse_actor_key);
            ref_acquired = true;
            if (actor_ref[0x10] != 0) {
                const auto* spouse_actor = *reinterpret_cast<const uint8_t* const*>(actor_ref + 0x08);
                const auto* spouse_comps = spouse_actor ? *reinterpret_cast<const uint8_t* const*>(spouse_actor + 0x68) : nullptr;
                auto* spouse_party = spouse_comps ? *reinterpret_cast<uint8_t* const*>(spouse_comps + 0x108) : nullptr;
                const auto* spouse_vt = spouse_party ? *reinterpret_cast<const uintptr_t* const*>(spouse_party) : nullptr;

                if (spouse_party && spouse_vt) {
                    if (join) {
                        const auto* player_comps = *reinterpret_cast<const uint8_t* const*>(sp + 0x68);
                        const auto* player_status = player_comps ? *reinterpret_cast<const uint8_t* const*>(player_comps + 0x20) : nullptr;
                        auto* player_party = player_comps ? *reinterpret_cast<uint8_t* const*>(player_comps + 0x108) : nullptr;
                        const auto* player_vt = player_party ? *reinterpret_cast<const uintptr_t* const*>(player_party) : nullptr;
                        const uintptr_t fn_open_va = (player_vt != nullptr) ? player_vt[0x148 / sizeof(uintptr_t)] : 0;
                        const uintptr_t fn_join_va = spouse_vt[0x158 / sizeof(uintptr_t)];
                        if (player_party && is_in_range(fn_open_va, syms.code_base, syms.code_size) &&
                            is_in_range(fn_join_va, syms.code_base, syms.code_size)) {
                            const uint16_t leader_char_idx = player_status
                                ? *reinterpret_cast<const uint16_t*>(player_status + 0x30)
                                : kInvalidIndex16;
                            const uint32_t leader_actor_key = *reinterpret_cast<const uint32_t*>(sp + 0x60);
                            if (leader_char_idx != kInvalidIndex16 && leader_actor_key != 0) {
                                seh_set_actor_party_leader_locked(syms, spouse_actor, leader_char_idx, leader_actor_key);
                            }

                            using FnOpenParty = void(__fastcall*)(void*, uint32_t*, uint32_t, uint32_t, uint8_t);
                            using FnJoinParty = void(__fastcall*)(void*, uint32_t*, void*);
                            uint32_t open_err = 0;
                            reinterpret_cast<FnOpenParty>(fn_open_va)(player_party, &open_err, 100u, 0u, 1u);
                            uint32_t join_err = 0;
                            reinterpret_cast<FnJoinParty>(fn_join_va)(spouse_party, &join_err, const_cast<uint8_t*>(sp));

                            // Dispatch OnPartyJoin_Follow (0x02D0808B..0x02D080D8) so town/Witch AI graphs enter follow/combat state.
                            if (syms.g_ai_event_on_party_join_follow != 0 && syms.fn_make_ai_event_key != 0 &&
                                syms.fn_init_ai_event_payload != 0 && syms.fn_send_actor_ai_event != 0) {
                                alignas(16) uint8_t key12[0x20] = {};
                                alignas(16) uint8_t payload[0x120] = {};
                                uint8_t zero_flag = 0;
                                uint32_t ai_err = 0;
                                void* kptr = reinterpret_cast<FnMakeAiEventKey>(syms.fn_make_ai_event_key)(
                                    key12, reinterpret_cast<const void*>(syms.g_ai_event_on_party_join_follow));
                                reinterpret_cast<FnInitAiEventPayload>(syms.fn_init_ai_event_payload)(payload, kptr);
                                reinterpret_cast<FnSendActorAiEvent>(syms.fn_send_actor_ai_event)(
                                    const_cast<uint8_t*>(spouse_actor), &ai_err, 0x3E8u, payload, &zero_flag);
                            }

                            out_err = join_err;
                            ok = true;
                        }
                    } else {
                        const uintptr_t fn_leave_va = spouse_vt[0x190 / sizeof(uintptr_t)];
                        if (is_in_range(fn_leave_va, syms.code_base, syms.code_size)) {
                            seh_set_actor_party_leader_locked(syms, spouse_actor, kInvalidIndex16, 0u);
                            using FnLeaveParty = void(__fastcall*)(void*, uint32_t*, const uint32_t*, uint8_t);
                            uint32_t leave_err = 0;
                            uint32_t leave_reason = 0;
                            reinterpret_cast<FnLeaveParty>(fn_leave_va)(spouse_party, &leave_err, &leave_reason, 1u);
                            out_err = leave_err;
                            ok = true;
                        }
                    }
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }

    if (ref_acquired) {
        seh_release_actor_ref(syms, actor_ref);
    }
    return ok;
}

void seh_execute_server_party_cmd(const ResolvedSpouseSymbols& syms, const void* server_self_player,
    const NaxServerSpouseCmd& cmd, bool join) noexcept {
    ServerSpouseFeedback fb{};
    fb.kind = static_cast<uint8_t>(FeedbackKind::SpouseParty);
    fb.primary_key = join ? 1u : 0u;
    fb.status = 4;

    __try {
        if (server_self_player && syms.can_summon_spouse() && cmd.self_char_idx != kInvalidIndex16) {
            const auto* sp = reinterpret_cast<const uint8_t*>(server_self_player);
            const auto* pinfo = *reinterpret_cast<const uint8_t* const*>(sp + 0x88);
            const auto* comps = *reinterpret_cast<const uint8_t* const*>(sp + 0x68);
            auto* misc_comp = comps ? *reinterpret_cast<uint8_t* const*>(comps + 0x168) : nullptr;
            if (pinfo && pinfo[1] == 1 && sp[0x96] != 0 && misc_comp) {
                bool married = false;
                uint32_t npc_id = 0;
                uint32_t spawned_key = 0;
                if (seh_query_active_spouse_locked(syms, sp, misc_comp, cmd.self_char_idx, married, npc_id, spawned_key)) {
                    if (!married) {
                        fb.status = 2;
                    } else if (spawned_key == 0) {
                        fb.status = 3;
                    } else {
                        uint32_t perr = 0;
                        const bool called = seh_join_or_leave_spouse_party(syms, sp, spawned_key, join, perr);
                        fb.actor_key = spawned_key;
                        fb.new_count = npc_id;
                        fb.detail = perr;
                        fb.status = called ? 1u : 4u;
                    }
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        fb.status = 4;
    }

    push_server_feedback(fb);
}

struct EngineWorldPosition {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    int16_t sector_x = 0;
    int16_t sector_z = 0;
};
static_assert(sizeof(EngineWorldPosition) == 0x10, "EngineWorldPosition must be 16 bytes");

using FnTeleportWithYaw = void(__fastcall*)(void* srv_move_comp, const EngineWorldPosition* target_pos, float yaw);

// Reads player's 16-byte WorldPosition directly from ServerMovementActorComponent + 0xB4 (verified at getPosition 0x00623850)
// under the player's read lock, then teleports the spouse server actor to ~1.5m beside the player via
// ServerMovementActorComponent::teleportWithYaw (vtable[+0x198], verified at 0x0303E4B0; self-locking, never hold spouse lock).
bool seh_teleport_spouse_to_player(const ResolvedSpouseSymbols& syms, const uint8_t* server_self_player,
    uint32_t spouse_actor_key) noexcept {
    if (!server_self_player || spouse_actor_key == 0 || !syms.g_server_actor_mgr ||
        !syms.fn_find_actor_by_key || !syms.fn_actor_ref_release || !syms.actor_ref_dtor_vt ||
        !syms.fn_actor_read_lock) {
        return false;
    }

    EngineWorldPosition target_pos{};
    bool got_pos = false;
    void* lock_holder = nullptr;
    __try {
        void* p_lock = *reinterpret_cast<void* const*>(server_self_player + 0x08);
        const auto* p_comps = *reinterpret_cast<const uint8_t* const*>(server_self_player + 0x68);
        const auto* p_move = p_comps ? *reinterpret_cast<const uint8_t* const*>(p_comps + 0x1A0) : nullptr;
        if (p_lock && p_move) {
            const auto* lvt = *reinterpret_cast<const uintptr_t* const*>(p_lock);
            if (lvt && is_in_range(lvt[3], syms.code_base, syms.code_size) &&
                is_in_range(lvt[4], syms.code_base, syms.code_size)) {
                reinterpret_cast<FnActorReadLock>(syms.fn_actor_read_lock)(&lock_holder, p_lock);
                if (lock_holder) {
                    std::memcpy(&target_pos, p_move + 0xB4, sizeof(EngineWorldPosition));
                    got_pos = true;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        got_pos = false;
    }
    if (lock_holder) {
        seh_release_actor_read_lock(lock_holder);
    }
    if (!got_pos) {
        return false;
    }
    // Offset slightly beside the player (world units are meters) so the spouse does not clip into the player's capsule.
    target_pos.x += 1.4f;

    alignas(16) uint8_t spouse_ref[0x28] = {};
    bool ref_acquired = false;
    bool teleported = false;
    __try {
        void** sam_slot = *syms.g_server_actor_mgr;
        if (sam_slot && *sam_slot) {
            reinterpret_cast<FnFindActorByKey>(syms.fn_find_actor_by_key)(*sam_slot, spouse_ref, spouse_actor_key);
            ref_acquired = true;
            if (spouse_ref[0x10] != 0) {
                const auto* sp_actor = *reinterpret_cast<const uint8_t* const*>(spouse_ref + 0x08);
                if (sp_actor) {
                    const auto* sp_comps = *reinterpret_cast<const uint8_t* const*>(sp_actor + 0x68);
                    void* sp_move = sp_comps ? *reinterpret_cast<void* const*>(sp_comps + 0x1A0) : nullptr;
                    if (sp_move) {
                        const auto* mvt = *reinterpret_cast<const uintptr_t* const*>(sp_move);
                        if (mvt && is_in_range(mvt[0x198 / 8], syms.code_base, syms.code_size)) {
                            reinterpret_cast<FnTeleportWithYaw>(mvt[0x198 / 8])(sp_move, &target_pos, 0.0f);
                            teleported = true;
                        }
                    }
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        teleported = false;
    }
    if (ref_acquired) {
        seh_release_actor_ref(syms, spouse_ref);
    }
    return teleported;
}

// Repositions the married spouse directly in front of the player (facing him) for DirectEmbrace lip-to-lip kiss
// and optionally applies the Affection Buff on the server shard. Never allocates heap memory or throws.
void seh_execute_server_align_kiss_cmd(const ResolvedSpouseSymbols& syms, const void* server_self_player,
    const NaxServerSpouseCmd& cmd) noexcept {
    if (!server_self_player || !syms.can_summon_spouse() || cmd.self_char_idx == kInvalidIndex16) {
        return;
    }

    const uint8_t* sp = reinterpret_cast<const uint8_t*>(server_self_player);
    uint32_t spawned_key = 0;
    bool married = false;
    uint32_t npc_id = 0;
    void* skill_comp = nullptr;
    __try {
        const auto* pinfo = *reinterpret_cast<const uint8_t* const*>(sp + 0x88);
        const auto* comps = *reinterpret_cast<const uint8_t* const*>(sp + 0x68);
        auto* misc_comp = comps ? *reinterpret_cast<uint8_t* const*>(comps + 0x168) : nullptr;
        skill_comp = comps ? *reinterpret_cast<void* const*>(comps + 0xF0) : nullptr;
        if (!pinfo || pinfo[1] != 1 || sp[0x96] == 0 || !misc_comp) {
            return;
        }
        if (!seh_query_active_spouse_locked(syms, sp, misc_comp, cmd.self_char_idx, married, npc_id, spawned_key) || !married || spawned_key == 0) {
            return;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return;
    }

    if (cmd.kiss_teleport_needed != 0 &&
        syms.g_server_actor_mgr && syms.fn_find_actor_by_key &&
        syms.fn_actor_ref_release && syms.actor_ref_dtor_vt && syms.fn_actor_read_lock) {
        EngineWorldPosition target_pos{};
        bool got_pos = false;
        void* lock_holder = nullptr;
        __try {
            void* p_lock = *reinterpret_cast<void* const*>(sp + 0x08);
            const auto* p_comps = *reinterpret_cast<const uint8_t* const*>(sp + 0x68);
            const auto* p_move = p_comps ? *reinterpret_cast<const uint8_t* const*>(p_comps + 0x1A0) : nullptr;
            if (p_lock && p_move) {
                const auto* lvt = *reinterpret_cast<const uintptr_t* const*>(p_lock);
                if (lvt && is_in_range(lvt[3], syms.code_base, syms.code_size) &&
                    is_in_range(lvt[4], syms.code_base, syms.code_size)) {
                    reinterpret_cast<FnActorReadLock>(syms.fn_actor_read_lock)(&lock_holder, p_lock);
                    if (lock_holder) {
                        std::memcpy(&target_pos, p_move + 0xB4, sizeof(EngineWorldPosition));
                        got_pos = true;
                    }
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            got_pos = false;
        }
        if (lock_holder) {
            seh_release_actor_read_lock(lock_holder);
        }
        if (got_pos) {
            const float dx = std::clamp(cmd.kiss_offset_x, -1.2f, 1.2f);
            const float dz = std::clamp(cmd.kiss_offset_z, -1.2f, 1.2f);
            target_pos.x += dx;
            target_pos.z += dz;

            alignas(16) uint8_t spouse_ref[0x28] = {};
            bool ref_acquired = false;
            __try {
                void** sam_slot = *syms.g_server_actor_mgr;
                if (sam_slot && *sam_slot) {
                    reinterpret_cast<FnFindActorByKey>(syms.fn_find_actor_by_key)(*sam_slot, spouse_ref, spawned_key);
                    ref_acquired = true;
                    if (spouse_ref[0x10] != 0) {
                        const auto* sp_actor = *reinterpret_cast<const uint8_t* const*>(spouse_ref + 0x08);
                        if (sp_actor) {
                            const auto* sp_comps = *reinterpret_cast<const uint8_t* const*>(sp_actor + 0x68);
                            void* sp_move = sp_comps ? *reinterpret_cast<void* const*>(sp_comps + 0x1A0) : nullptr;
                            if (sp_move) {
                                const auto* mvt = *reinterpret_cast<const uintptr_t* const*>(sp_move);
                                if (mvt && is_in_range(mvt[0x198 / 8], syms.code_base, syms.code_size)) {
                                    reinterpret_cast<FnTeleportWithYaw>(mvt[0x198 / 8])(sp_move, &target_pos, cmd.kiss_spouse_yaw);
                                }
                            }
                        }
                    }
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
            if (ref_acquired) {
                seh_release_actor_ref(syms, spouse_ref);
            }
        }
    }

    if (cmd.kiss_apply_buff != 0 && cmd.kiss_buff_skill_idx != kInvalidIndex16 &&
        skill_comp && syms.fn_apply_self_skill != 0) {
        const uint64_t now_ms = GetTickCount64();
        const uint64_t cooldown = g_affection_buff_cooldown_ms.load(std::memory_order_relaxed);
        const uint64_t prev_ms = g_last_affection_buff_ms.load(std::memory_order_relaxed);
        if (prev_ms == 0 || now_ms < prev_ms || (now_ms - prev_ms) >= cooldown) {
            ServerSpouseFeedback fb{};
            fb.kind = static_cast<uint8_t>(FeedbackKind::AffectionBuff);
            fb.actor_key = spawned_key;
            fb.primary_key = cmd.kiss_buff_skill_idx;
            fb.status = 4;
            __try {
                uint32_t err = 0;
                const uint16_t sidx_local = cmd.kiss_buff_skill_idx;
                reinterpret_cast<FnApplySelfSkill>(syms.fn_apply_self_skill)(skill_comp, &err, &sidx_local, 1u, 1u, 1u);
                g_last_affection_buff_ms.store(now_ms, std::memory_order_relaxed);
                fb.status = (err == 0) ? 1u : 4u;
                fb.new_count = err;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                fb.status = 4;
            }
            push_server_feedback(fb);
        }
    }
}

void seh_execute_server_summon_cmd(const ResolvedSpouseSymbols& syms, const void* server_self_player,
    const NaxServerSpouseCmd& cmd) noexcept {
    ServerSpouseFeedback fb{};
    fb.kind = static_cast<uint8_t>(FeedbackKind::SummonSpouse);
    fb.status = 4;

    __try {
        if (server_self_player && syms.can_summon_spouse() && cmd.self_char_idx != kInvalidIndex16) {
            const auto* sp = reinterpret_cast<const uint8_t*>(server_self_player);
            const auto* pinfo = *reinterpret_cast<const uint8_t* const*>(sp + 0x88);
            const auto* comps = *reinterpret_cast<const uint8_t* const*>(sp + 0x68);
            auto* misc_comp = comps ? *reinterpret_cast<uint8_t* const*>(comps + 0x168) : nullptr;
            if (pinfo && pinfo[1] == 1 && sp[0x96] != 0 && misc_comp) {
                bool married = false;
                uint32_t npc_id = 0;
                uint32_t spawned_key = 0;
                if (seh_query_active_spouse_locked(syms, sp, misc_comp, cmd.self_char_idx, married, npc_id, spawned_key)) {
                    if (!married) {
                        fb.status = 2;
                    } else {
                        auto fn_spawn = reinterpret_cast<FnSpawnOrUnspawnLivingTogetherNpc>(
                            syms.fn_spawn_or_unspawn_living_together_npc);
                        uint32_t err = 0;
                        // Only invoke native spawn when spouse is not already spawned; tearing down and
                        // recreating a live actor synchronously in one server tick can race client/server
                        // actor destruction and crash.
                        if (spawned_key == 0) {
                            fn_spawn(misc_comp, &err, 1u, cmd.self_char_idx, 0u);
                        }
                        uint32_t new_key = spawned_key;
                        bool warped = false;
                        if (err == 0) {
                            bool m2 = false;
                            uint32_t nid2 = 0;
                            uint32_t sk2 = 0;
                            if (seh_query_active_spouse_locked(syms, sp, misc_comp, cmd.self_char_idx, m2, nid2, sk2) && sk2 != 0) {
                                new_key = sk2;
                                // Warp the spawned spouse across the map directly to the player's current position.
                                warped = seh_teleport_spouse_to_player(syms, sp, sk2);
                                if (cmd.auto_follow != 0) {
                                    uint32_t perr = 0;
                                    seh_join_or_leave_spouse_party(syms, sp, sk2, true, perr);
                                }
                            }
                        }
                        const bool ok = (err == 0) && (spawned_key == 0 || warped);
                        fb.actor_key = new_key;
                        fb.detail = (err != 0) ? err : (warped ? 0u : 0x54454C45u);
                        fb.new_count = npc_id;
                        fb.status = ok ? 1u : 4u;
                    }
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        fb.status = 4;
    }

    push_server_feedback(fb);
}

// v1.5.0: Equips a vanilla ItemInfo entry onto the player's spawned married spouse via ServerActor::vtable[+0x2A0]
// (verified from AIFunction_CreateItemAndEquipXXX::execute at 0x2653920: struct { void* vt; uint16_t item_idx; }).
void seh_execute_server_equip_weapon_cmd(const ResolvedSpouseSymbols& syms, const void* server_self_player,
    const NaxServerSpouseCmd& cmd) noexcept {
    ServerSpouseFeedback fb{};
    fb.kind = static_cast<uint8_t>(FeedbackKind::EquipWeapon);
    fb.primary_key = cmd.item_idx;
    fb.status = 4;

    alignas(16) uint8_t spouse_ref[0x28] = {};
    bool ref_acquired = false;

    __try {
        if (server_self_player && cmd.self_char_idx != kInvalidIndex16 && cmd.item_idx != kInvalidIndex16 &&
            syms.can_equip_spouse_weapon()) {
            const auto* sp = reinterpret_cast<const uint8_t*>(server_self_player);
            const auto* pinfo = *reinterpret_cast<const uint8_t* const*>(sp + 0x88);
            const auto* comps = *reinterpret_cast<const uint8_t* const*>(sp + 0x68);
            const auto* misc_comp = comps ? *reinterpret_cast<const uint8_t* const*>(comps + 0x168) : nullptr;
            if (pinfo && pinfo[1] == 1 && sp[0x96] != 0 && misc_comp) {
                bool married = false;
                uint32_t npc_id = 0;
                uint32_t spawned_key = 0;
                if (seh_query_active_spouse_locked(syms, sp, misc_comp, cmd.self_char_idx, married, npc_id, spawned_key)) {
                    if (!married) {
                        fb.status = 2;
                    } else if (spawned_key == 0) {
                        fb.status = 3;
                    } else {
                        fb.actor_key = spawned_key;
                        fb.new_count = npc_id;
                        void** sam_slot = *syms.g_server_actor_mgr;
                        if (sam_slot && *sam_slot) {
                            reinterpret_cast<FnFindActorByKey>(syms.fn_find_actor_by_key)(*sam_slot, spouse_ref, spawned_key);
                            ref_acquired = true;
                            if (spouse_ref[0x10] != 0) {
                                auto* spouse_actor = *reinterpret_cast<uint8_t**>(spouse_ref + 0x08);
                                const auto* vt = spouse_actor ? *reinterpret_cast<const uintptr_t* const*>(spouse_actor) : nullptr;
                                const uintptr_t fn_equip_va = vt ? vt[0x2A0 / sizeof(uintptr_t)] : 0;
                                if (spouse_actor && is_in_range(fn_equip_va, syms.code_base, syms.code_size)) {
                                    struct CreateItemAndEquipParams {
                                        uintptr_t vtable_dummy = 0;
                                        uint16_t item_idx = kInvalidIndex16;
                                        uint16_t pad[3] = {};
                                    };
                                    CreateItemAndEquipParams params{};
                                    params.item_idx = cmd.item_idx;
                                    uint32_t err = 0;
                                    using FnCreateItemAndEquip = uint32_t*(__fastcall*)(void*, uint32_t*, const void*);
                                    reinterpret_cast<FnCreateItemAndEquip>(fn_equip_va)(spouse_actor, &err, &params);
                                    fb.detail = err;
                                    fb.status = (err == 0) ? 1u : 4u;
                                }
                            }
                        }
                    }
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        fb.status = 4;
    }

    if (ref_acquired) {
        seh_release_actor_ref(syms, spouse_ref);
    }
    push_server_feedback(fb);
}

bool seh_snapshot_actor_aggro_keys(const ResolvedSpouseSymbols& syms, const uint8_t* actor,
    uint32_t self_actor_key, uint32_t spouse_actor_key,
    uint32_t* out_keys, uint32_t max_keys, uint32_t& io_cnt) noexcept;

// v1.5.0: Applies Fight Together (optional CopyAggro) or Stay Out of Fights (ClearAggro) on the spawned married spouse
// via ServerAggroActorComponent at comps + 0x90 (verified from AIFunction_ClearAggro 0x2651C30 and AIFunction_CopyAggro 0x2651CF0).
// combat_passive == 2 performs a read-only aggro probe for Companion Mind without altering spouse aggro.
void seh_execute_server_combat_cmd(const ResolvedSpouseSymbols& syms, const void* server_self_player,
    const NaxServerSpouseCmd& cmd) noexcept {
    ServerSpouseFeedback fb{};
    fb.kind = static_cast<uint8_t>(FeedbackKind::SpouseCombat);
    fb.primary_key = cmd.combat_passive;
    fb.status = 4;

    alignas(16) uint8_t spouse_ref[0x28] = {};
    bool ref_acquired = false;

    __try {
        if (server_self_player && cmd.self_char_idx != kInvalidIndex16 && syms.can_control_spouse_combat()) {
            const auto* sp = reinterpret_cast<const uint8_t*>(server_self_player);
            const auto* pinfo = *reinterpret_cast<const uint8_t* const*>(sp + 0x88);
            const auto* comps = *reinterpret_cast<const uint8_t* const*>(sp + 0x68);
            const auto* misc_comp = comps ? *reinterpret_cast<const uint8_t* const*>(comps + 0x168) : nullptr;
            if (pinfo && pinfo[1] == 1 && sp[0x96] != 0 && misc_comp) {
                const uint32_t self_key = *reinterpret_cast<const uint32_t*>(sp + 0x60);
                bool married = false;
                uint32_t npc_id = 0;
                uint32_t spawned_key = 0;
                if (seh_query_active_spouse_locked(syms, sp, misc_comp, cmd.self_char_idx, married, npc_id, spawned_key)) {
                    if (!married) {
                        fb.status = 2;
                    } else if (spawned_key == 0) {
                        fb.status = 3;
                    } else {
                        fb.actor_key = spawned_key;
                        fb.new_count = npc_id;
                        uint32_t enemy_keys[16] = {};
                        uint32_t enemy_cnt = 0;
                        seh_snapshot_actor_aggro_keys(syms, sp, self_key, spawned_key, enemy_keys, 16u, enemy_cnt);
                        void** sam_slot = *syms.g_server_actor_mgr;
                        if (sam_slot && *sam_slot) {
                            reinterpret_cast<FnFindActorByKey>(syms.fn_find_actor_by_key)(*sam_slot, spouse_ref, spawned_key);
                            ref_acquired = true;
                            if (spouse_ref[0x10] != 0) {
                                const auto* spouse_actor = *reinterpret_cast<const uint8_t* const*>(spouse_ref + 0x08);
                                seh_snapshot_actor_aggro_keys(syms, spouse_actor, self_key, spawned_key, enemy_keys, 16u, enemy_cnt);
                                const auto* spouse_comps = spouse_actor ? *reinterpret_cast<const uint8_t* const*>(spouse_actor + 0x68) : nullptr;
                                auto* aggro_comp = spouse_comps ? *reinterpret_cast<uint8_t* const*>(spouse_comps + 0x90) : nullptr;
                                if (aggro_comp) {
                                    if (cmd.combat_passive == 2u) {
                                        fb.status = 1;
                                    } else if (cmd.combat_passive != 0) {
                                        const auto* aggro_vt = *reinterpret_cast<const uintptr_t* const*>(aggro_comp);
                                        const uintptr_t fn_clear_vt = aggro_vt ? aggro_vt[0x140 / sizeof(uintptr_t)] : 0;
                                        if (is_in_range(fn_clear_vt, syms.code_base, syms.code_size)) {
                                            uint64_t zero_ctx = 0;
                                            uint8_t reason_byte = 0x22u;
                                            uint32_t out_dummy = 0;
                                            using FnAggroClearVt = void(__fastcall*)(void*, uint32_t*, uint32_t, uint64_t*, uint8_t, uint8_t, uint8_t*, uint8_t);
                                            reinterpret_cast<FnAggroClearVt>(fn_clear_vt)(
                                                aggro_comp, &out_dummy, 0u, &zero_ctx, 1u, 1u, &reason_byte, 0u);
                                        }
                                        reinterpret_cast<FnClearAggroStep>(syms.fn_clear_aggro_a)(aggro_comp, 0x22u);
                                        reinterpret_cast<FnClearAggroStep>(syms.fn_clear_aggro_b)(aggro_comp, 0x22u);
                                        fb.status = 1;
                                    } else {
                                        if (cmd.sync_aggro != 0) {
                                            reinterpret_cast<FnCopyAggro>(syms.fn_copy_aggro)(
                                                aggro_comp, const_cast<uint8_t*>(sp), 0x0Eu);
                                        }
                                        fb.status = 1;
                                    }
                                }
                            }
                        }
                        fb.detail = static_cast<uint32_t>(enemy_cnt);
                    }
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        fb.status = 4;
    }

    if (ref_acquired) {
        seh_release_actor_ref(syms, spouse_ref);
    }
    push_server_feedback(fb);
}

void collect_aggro_targets_locked(const uint8_t* aggro_comp, uint32_t self_actor_key, uint32_t spouse_actor_key,
    uint32_t* out_keys, uint32_t max_keys, uint32_t& io_cnt) noexcept {
    if (!aggro_comp || !out_keys || io_cnt >= max_keys) {
        return;
    }
    auto push_enemy = [&](uint32_t ek) noexcept {
        if (ek == 0 || ek == self_actor_key || ek == spouse_actor_key || io_cnt >= max_keys) {
            return;
        }
        for (uint32_t i = 0; i < io_cnt; ++i) {
            if (out_keys[i] == ek) return;
        }
        out_keys[io_cnt++] = ek;
    };

    // Primary aggro arrays (+0x120 and +0x130, stride 0x14, key at +0x00, verified at 0x0C8F32E0).
    for (size_t vec_off = 0x120; vec_off <= 0x130; vec_off += 0x10) {
        const auto* entries = *reinterpret_cast<const uint8_t* const*>(aggro_comp + vec_off);
        const uint32_t cnt = *reinterpret_cast<const uint32_t*>(aggro_comp + vec_off + 0x08);
        if (entries && reinterpret_cast<uintptr_t>(entries) >= 0x10000u && cnt > 0 && cnt <= 256u) {
            const uint32_t take = std::min<uint32_t>(cnt, max_keys);
            for (uint32_t i = 0; i < take && io_cnt < max_keys; ++i) {
                push_enemy(*reinterpret_cast<const uint32_t*>(entries + static_cast<size_t>(i) * 0x14u));
            }
        }
    }

    // Secondary aggro array (+0x140/+0x148, stride 4).
    const auto* keys_ptr = *reinterpret_cast<const uint32_t* const*>(aggro_comp + 0x140);
    const uint32_t raw_cnt = *reinterpret_cast<const uint32_t*>(aggro_comp + 0x148);
    if (keys_ptr && reinterpret_cast<uintptr_t>(keys_ptr) >= 0x10000u && raw_cnt > 0 && raw_cnt <= 256u) {
        const uint32_t take = std::min<uint32_t>(raw_cnt, max_keys);
        for (uint32_t i = 0; i < take && io_cnt < max_keys; ++i) {
            push_enemy(keys_ptr[i]);
        }
    }
}

bool seh_snapshot_actor_aggro_keys(const ResolvedSpouseSymbols& syms, const uint8_t* actor,
    uint32_t self_actor_key, uint32_t spouse_actor_key, uint32_t* out_keys, uint32_t max_keys, uint32_t& io_cnt) noexcept {
    if (!actor || !syms.fn_actor_read_lock || io_cnt >= max_keys) {
        return false;
    }
    void* lock_obj = nullptr;
    bool ok = false;
    __try {
        void* actor_lock = *reinterpret_cast<void* const*>(actor + 0x08);
        const auto* comps = *reinterpret_cast<const uint8_t* const*>(actor + 0x68);
        const auto* aggro_comp = comps ? *reinterpret_cast<const uint8_t* const*>(comps + 0x90) : nullptr;
        if (actor_lock && aggro_comp) {
            const auto* lock_vt = *reinterpret_cast<const uintptr_t* const*>(actor_lock);
            if (lock_vt &&
                is_in_range(lock_vt[3], syms.code_base, syms.code_size) &&
                is_in_range(lock_vt[4], syms.code_base, syms.code_size)) {
                reinterpret_cast<FnActorReadLock>(syms.fn_actor_read_lock)(&lock_obj, actor_lock);
                if (lock_obj) {
                    collect_aggro_targets_locked(aggro_comp, self_actor_key, spouse_actor_key, out_keys, max_keys, io_cnt);
                    ok = true;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    if (lock_obj) {
        seh_release_actor_read_lock(lock_obj);
    }
    return ok;
}

// v1.7.0+: Casts the married Witch spouse's elemental combat spell onto engaged hostile enemies
// (read from both player and spouse ServerAggroActorComponent +0x120/+0x130/+0x140 under read lock)
// and optionally applies her elemental combat blessing to the player, using zero heap allocations on 0x080E.
void seh_execute_server_witch_magic_cmd(const ResolvedSpouseSymbols& syms, const void* server_self_player,
    const NaxServerSpouseCmd& cmd) noexcept {
    ServerSpouseFeedback fb{};
    fb.kind = static_cast<uint8_t>(FeedbackKind::WitchMagic);
    fb.primary_key = cmd.witch_offense_skill_idx;
    fb.new_count = cmd.witch_school;
    fb.status = 3; // not in combat / no target

    uint32_t enemy_keys[16] = {};
    uint32_t enemy_cnt = 0;
    uint32_t spouse_spawned_key = 0;
    uint32_t self_actor_key = 0;
    void* player_skill_comp = nullptr;
    const uint8_t* sp_ptr = nullptr;

    __try {
        if (!server_self_player || !syms.fn_apply_self_skill || !syms.g_server_actor_mgr ||
            !syms.fn_find_actor_by_key || !syms.fn_actor_read_lock ||
            cmd.witch_offense_skill_idx == kInvalidIndex16) {
            return;
        }
        const auto* sp = reinterpret_cast<const uint8_t*>(server_self_player);
        sp_ptr = sp;
        const auto* pinfo = *reinterpret_cast<const uint8_t* const*>(sp + 0x88);
        const auto* comps = *reinterpret_cast<const uint8_t* const*>(sp + 0x68);
        if (!pinfo || pinfo[1] != 1 || sp[0x96] == 0 || !comps) {
            return;
        }
        self_actor_key = *reinterpret_cast<const uint32_t*>(sp + 0x60);
        const auto* status_comp = *reinterpret_cast<const uint8_t* const*>(comps + 0x20);
        const auto* misc_comp = *reinterpret_cast<const uint8_t* const*>(comps + 0x168);
        player_skill_comp = *reinterpret_cast<void* const*>(comps + 0xF0);
        if (!status_comp || !misc_comp) {
            return;
        }
        const uint16_t self_char_idx = *reinterpret_cast<const uint16_t*>(status_comp + 0x30);
        bool married = false;
        uint32_t npc_id = 0;
        if (!seh_query_active_spouse_locked(syms, sp, misc_comp, self_char_idx, married, npc_id, spouse_spawned_key) ||
            !married || spouse_spawned_key == 0) {
            fb.status = 2;
            return;
        }
        seh_snapshot_actor_aggro_keys(syms, sp, self_actor_key, spouse_spawned_key, enemy_keys, 16u, enemy_cnt);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        fb.status = 4;
    }

    if (fb.status != 2 && fb.status != 4 && enemy_cnt < 16u && spouse_spawned_key != 0) {
        alignas(16) uint8_t spouse_ref[0x28] = {};
        bool spouse_ref_acq = false;
        __try {
            void** sam_slot = *syms.g_server_actor_mgr;
            if (sam_slot && *sam_slot) {
                reinterpret_cast<FnFindActorByKey>(syms.fn_find_actor_by_key)(*sam_slot, spouse_ref, spouse_spawned_key);
                spouse_ref_acq = true;
                if (spouse_ref[0x10] != 0) {
                    const auto* sp_actor = *reinterpret_cast<const uint8_t* const*>(spouse_ref + 0x08);
                    seh_snapshot_actor_aggro_keys(
                        syms, sp_actor, self_actor_key, spouse_spawned_key, enemy_keys, 16u, enemy_cnt);
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        if (spouse_ref_acq) {
            seh_release_actor_ref(syms, spouse_ref);
        }
    }

    if (enemy_cnt == 0 || fb.status == 2 || fb.status == 4) {
        if (fb.status == 4) {
            push_server_feedback(fb);
        }
        return;
    }

    bool cast_ok = false;
    bool cast_attempted = false;
    for (uint32_t i = 0; i < enemy_cnt && !cast_ok; ++i) {
        alignas(16) uint8_t enemy_ref[0x28] = {};
        bool enemy_ref_acq = false;
        __try {
            void** sam_slot = *syms.g_server_actor_mgr;
            if (sam_slot && *sam_slot) {
                reinterpret_cast<FnFindActorByKey>(syms.fn_find_actor_by_key)(*sam_slot, enemy_ref, enemy_keys[i]);
                enemy_ref_acq = true;
                if (enemy_ref[0x10] != 0) {
                    const auto* enemy_actor = *reinterpret_cast<const uint8_t* const*>(enemy_ref + 0x08);
                    const auto* einfo = enemy_actor ? *reinterpret_cast<const uint8_t* const*>(enemy_actor + 0x88) : nullptr;
                    const auto* ecomps = enemy_actor ? *reinterpret_cast<const uint8_t* const*>(enemy_actor + 0x68) : nullptr;
                    const auto* estatus = ecomps ? *reinterpret_cast<const uint8_t* const*>(ecomps + 0x20) : nullptr;
                    void* enemy_skill_comp = ecomps ? *reinterpret_cast<void* const*>(ecomps + 0xF0) : nullptr;
                    if (enemy_actor && enemy_actor != sp_ptr && einfo &&
                        einfo[1] != 0 && einfo[1] != 1 && einfo[1] != kActorTypeGimmick &&
                        enemy_actor[0x96] != 0 && estatus && estatus[0x293] == 0 && enemy_skill_comp) {
                        uint32_t err = 0;
                        const uint16_t sidx = cmd.witch_offense_skill_idx;
                        reinterpret_cast<FnApplySelfSkill>(syms.fn_apply_self_skill)(
                            enemy_skill_comp, &err, &sidx, 1u, 1u, 1u);
                        cast_attempted = true;
                        fb.actor_key = enemy_keys[i];
                        fb.detail = err;
                        if (err == 0) {
                            fb.status = 1u;
                            cast_ok = true;
                        } else {
                            fb.status = 4u;
                        }
                    }
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            cast_attempted = true;
            fb.status = 4;
        }
        if (enemy_ref_acq) {
            seh_release_actor_ref(syms, enemy_ref);
        }
    }

    if (enemy_cnt > 0 && cmd.witch_blessing_enabled != 0 &&
        cmd.witch_blessing_skill_idx != kInvalidIndex16 && player_skill_comp) {
        __try {
            uint32_t berr = 0;
            const uint16_t bidx = cmd.witch_blessing_skill_idx;
            reinterpret_cast<FnApplySelfSkill>(syms.fn_apply_self_skill)(
                player_skill_comp, &berr, &bidx, 1u, 1u, 1u);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    if (cast_ok || cast_attempted) {
        push_server_feedback(fb);
    }
}

bool seh_read_actor_world_pos_locked(const ResolvedSpouseSymbols& syms, const uint8_t* actor,
    EngineWorldPosition& out_pos) noexcept {
    out_pos = EngineWorldPosition{};
    if (!actor || !syms.fn_actor_read_lock) {
        return false;
    }
    void* lock_holder = nullptr;
    bool got = false;
    __try {
        void* p_lock = *reinterpret_cast<void* const*>(actor + 0x08);
        const auto* comps = *reinterpret_cast<const uint8_t* const*>(actor + 0x68);
        const auto* move_comp = comps ? *reinterpret_cast<const uint8_t* const*>(comps + 0x1A0) : nullptr;
        if (p_lock && move_comp) {
            const auto* lvt = *reinterpret_cast<const uintptr_t* const*>(p_lock);
            if (lvt && is_in_range(lvt[3], syms.code_base, syms.code_size) &&
                is_in_range(lvt[4], syms.code_base, syms.code_size)) {
                reinterpret_cast<FnActorReadLock>(syms.fn_actor_read_lock)(&lock_holder, p_lock);
                if (lock_holder) {
                    std::memcpy(&out_pos, move_comp + 0xB4, sizeof(EngineWorldPosition));
                    got = true;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        got = false;
    }
    if (lock_holder) {
        seh_release_actor_read_lock(lock_holder);
    }
    return got;
}

// v1.5.0+: Mounts the player's spawned married spouse onto seat >= 1 of the player's Horse or Wyvern:
//   1) Ensures RideStatInfo + 0x12 >= 2 (bypassing single-seat check at 0x0C911926).
//   2) Warps spouse beside vehicle (+1.4m) so both actors share the same physics scene (+0x520).
//   3) Executes ServerVehicleActorComponent::rideOn (vtable[+0x1A8]) + completeRideOn (vtable[+0x1B0]).
void seh_execute_server_mount_cmd(const ResolvedSpouseSymbols& syms, const void* server_self_player,
    const NaxServerSpouseCmd& cmd) noexcept {
    ServerSpouseFeedback fb{};
    fb.kind = static_cast<uint8_t>(FeedbackKind::SpouseRide);
    fb.primary_key = 1u; // 1 = mount
    fb.detail = 0xFFFFFFFFu;
    fb.status = 4;

    alignas(16) uint8_t spouse_ref[0x28] = {};
    alignas(16) uint8_t vehicle_ref[0x28] = {};
    bool spouse_ref_acquired = false;
    bool vehicle_ref_acquired = false;

    __try {
        if (server_self_player && cmd.self_char_idx != kInvalidIndex16 &&
            cmd.vehicle_actor_key != 0 && syms.can_ride_together()) {
            const auto* sp = reinterpret_cast<const uint8_t*>(server_self_player);
            const auto* pinfo = *reinterpret_cast<const uint8_t* const*>(sp + 0x88);
            const auto* comps = *reinterpret_cast<const uint8_t* const*>(sp + 0x68);
            const auto* misc_comp = comps ? *reinterpret_cast<const uint8_t* const*>(comps + 0x168) : nullptr;
            if (pinfo && pinfo[1] == 1 && sp[0x96] != 0 && misc_comp) {
                bool married = false;
                uint32_t npc_id = 0;
                uint32_t spawned_key = 0;
                if (seh_query_active_spouse_locked(syms, sp, misc_comp, cmd.self_char_idx, married, npc_id, spawned_key)) {
                    if (!married) {
                        fb.status = 2;
                    } else if (spawned_key == 0) {
                        fb.status = 3;
                    } else {
                        fb.actor_key = spawned_key;
                        fb.new_count = cmd.vehicle_actor_key;
                        void** sam_slot = *syms.g_server_actor_mgr;
                        if (sam_slot && *sam_slot) {
                            auto fn_find = reinterpret_cast<FnFindActorByKey>(syms.fn_find_actor_by_key);
                            fn_find(*sam_slot, spouse_ref, spawned_key);
                            spouse_ref_acquired = true;
                            fn_find(*sam_slot, vehicle_ref, cmd.vehicle_actor_key);
                            vehicle_ref_acquired = true;

                            if (spouse_ref[0x10] != 0 && vehicle_ref[0x10] != 0) {
                                auto* spouse_actor = *reinterpret_cast<uint8_t**>(spouse_ref + 0x08);
                                auto* vehicle_actor = *reinterpret_cast<uint8_t**>(vehicle_ref + 0x08);
                                const auto* spouse_comps = spouse_actor ? *reinterpret_cast<const uint8_t* const*>(spouse_actor + 0x68) : nullptr;
                                const auto* veh_comps = vehicle_actor ? *reinterpret_cast<const uint8_t* const*>(vehicle_actor + 0x68) : nullptr;
                                const auto* spouse_ride = spouse_comps ? *reinterpret_cast<const uint8_t* const*>(spouse_comps + 0x48) : nullptr;
                                auto* veh_ride = veh_comps ? *reinterpret_cast<uint8_t* const*>(veh_comps + 0x48) : nullptr;

                                uint32_t already_veh = 0;
                                if (spouse_ride) {
                                    const auto* active_info = *reinterpret_cast<const uint8_t* const*>(spouse_ride + 0x18);
                                    if (active_info) {
                                        already_veh = *reinterpret_cast<const uint32_t*>(active_info + 0x10);
                                    }
                                }
                                if (already_veh == cmd.vehicle_actor_key) {
                                    fb.detail = 0;
                                    fb.status = 1;
                                } else if (already_veh == 0 && veh_ride && veh_ride[0xEB] != 0) {
                                    // 1. Ensure RideStatInfo + 0x12 (max_seats) >= 2 for this vehicle.
                                    if (syms.fn_get_actor_ride_stat_idx != 0 && syms.g_ride_stat_info_mgr != nullptr &&
                                        *syms.g_ride_stat_info_mgr != nullptr && syms.fn_get_ride_stat_info != 0) {
                                        uint16_t rs_idx = kInvalidIndex16;
                                        reinterpret_cast<FnGetActorRideStatIdx>(syms.fn_get_actor_ride_stat_idx)(vehicle_actor, &rs_idx);
                                        if (rs_idx != kInvalidIndex16) {
                                            uint8_t* rinfo = reinterpret_cast<FnGetRideStatInfo>(syms.fn_get_ride_stat_info)(
                                                *syms.g_ride_stat_info_mgr, rs_idx);
                                            if (rinfo) {
                                                record_lazy_ride_stat_patch_and_bump(rs_idx, rinfo);
                                            }
                                        }
                                    }

                                    // 2. Sync physics scene by teleporting spouse beside the vehicle (+1.4m).
                                    EngineWorldPosition veh_pos{};
                                    if (seh_read_actor_world_pos_locked(syms, vehicle_actor, veh_pos)) {
                                        veh_pos.x += 1.4f;
                                        void* sp_move = spouse_comps ? *reinterpret_cast<void* const*>(spouse_comps + 0x1A0) : nullptr;
                                        const auto* mvt = sp_move ? *reinterpret_cast<const uintptr_t* const*>(sp_move) : nullptr;
                                        if (mvt && is_in_range(mvt[0x198 / sizeof(uintptr_t)], syms.code_base, syms.code_size)) {
                                            reinterpret_cast<FnTeleportWithYaw>(mvt[0x198 / sizeof(uintptr_t)])(sp_move, &veh_pos, 0.0f);
                                        }
                                    }

                                    // 3. Call ServerVehicleActorComponent::rideOn (vtable[+0x1A8]) + completeRideOn (vtable[+0x1B0]).
                                    const auto* veh_vt = *reinterpret_cast<const uintptr_t* const*>(veh_ride);
                                    const uintptr_t fn_ride_on_va = veh_vt ? veh_vt[0x1A8 / sizeof(uintptr_t)] : 0;
                                    const uintptr_t fn_complete_va = veh_vt ? veh_vt[0x1B0 / sizeof(uintptr_t)] : 0;
                                    if (is_in_range(fn_ride_on_va, syms.code_base, syms.code_size) &&
                                        is_in_range(fn_complete_va, syms.code_base, syms.code_size)) {
                                        uint32_t last_err = 0xFFFFFFFFu;
                                        for (uint8_t seat = 1u; seat < 4u; ++seat) {
                                            const uint32_t occupant = *reinterpret_cast<const uint32_t*>(veh_ride + 0x48 + static_cast<size_t>(seat) * 4u);
                                            if (occupant != 0) {
                                                continue;
                                            }
                                            uint32_t err1 = 0;
                                            reinterpret_cast<FnVehicleRideOn>(fn_ride_on_va)(veh_ride, &err1, spouse_actor, seat, 0u);
                                            last_err = err1;
                                            if (err1 == 0) {
                                                uint32_t err2 = 0;
                                                reinterpret_cast<FnVehicleCompleteRideOn>(fn_complete_va)(veh_ride, &err2, spouse_actor, seat);
                                                last_err = err2;
                                                if (err2 == 0) {
                                                    fb.detail = seat;
                                                    fb.status = 1;
                                                    break;
                                                }
                                            }
                                        }
                                        if (fb.status != 1) {
                                            fb.detail = last_err;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        fb.status = 4;
    }

    if (vehicle_ref_acquired) {
        seh_release_actor_ref(syms, vehicle_ref);
    }
    if (spouse_ref_acquired) {
        seh_release_actor_ref(syms, spouse_ref);
    }
    push_server_feedback(fb);
}

// v1.5.0: Dismounts the player's spawned married spouse from her current vehicle via ServerVehicleActorComponent::rideOff
// (0x256B360) with fallback to ServerActor::vtable[+0x2A8] (AIFunction_ForceRideOff).
void seh_execute_server_dismount_cmd(const ResolvedSpouseSymbols& syms, const void* server_self_player,
    const NaxServerSpouseCmd& cmd) noexcept {
    ServerSpouseFeedback fb{};
    fb.kind = static_cast<uint8_t>(FeedbackKind::SpouseRide);
    fb.primary_key = 0u; // 0 = dismount
    fb.detail = 0xFFFFFFFFu;
    fb.status = 4;

    alignas(16) uint8_t spouse_ref[0x28] = {};
    alignas(16) uint8_t vehicle_ref[0x28] = {};
    bool spouse_ref_acquired = false;
    bool vehicle_ref_acquired = false;

    __try {
        if (server_self_player && cmd.self_char_idx != kInvalidIndex16 && syms.can_ride_together()) {
            const auto* sp = reinterpret_cast<const uint8_t*>(server_self_player);
            const auto* pinfo = *reinterpret_cast<const uint8_t* const*>(sp + 0x88);
            const auto* comps = *reinterpret_cast<const uint8_t* const*>(sp + 0x68);
            const auto* misc_comp = comps ? *reinterpret_cast<const uint8_t* const*>(comps + 0x168) : nullptr;
            if (pinfo && pinfo[1] == 1 && sp[0x96] != 0 && misc_comp) {
                bool married = false;
                uint32_t npc_id = 0;
                uint32_t spawned_key = 0;
                if (seh_query_active_spouse_locked(syms, sp, misc_comp, cmd.self_char_idx, married, npc_id, spawned_key)) {
                    if (!married) {
                        fb.status = 2;
                    } else if (spawned_key == 0) {
                        fb.status = 3;
                    } else {
                        fb.actor_key = spawned_key;
                        void** sam_slot = *syms.g_server_actor_mgr;
                        if (sam_slot && *sam_slot) {
                            auto fn_find = reinterpret_cast<FnFindActorByKey>(syms.fn_find_actor_by_key);
                            fn_find(*sam_slot, spouse_ref, spawned_key);
                            spouse_ref_acquired = true;
                            if (spouse_ref[0x10] != 0) {
                                auto* spouse_actor = *reinterpret_cast<uint8_t**>(spouse_ref + 0x08);
                                const auto* spouse_comps = spouse_actor ? *reinterpret_cast<const uint8_t* const*>(spouse_actor + 0x68) : nullptr;
                                const auto* spouse_ride = spouse_comps ? *reinterpret_cast<const uint8_t* const*>(spouse_comps + 0x48) : nullptr;
                                uint32_t veh_key = cmd.vehicle_actor_key;
                                if (spouse_ride) {
                                    const auto* active_info = *reinterpret_cast<const uint8_t* const*>(spouse_ride + 0x18);
                                    if (active_info) {
                                        const uint32_t active_veh = *reinterpret_cast<const uint32_t*>(active_info + 0x10);
                                        if (active_veh != 0) {
                                            veh_key = active_veh;
                                        }
                                    }
                                }
                                fb.new_count = veh_key;
                                bool dismounted = false;
                                uint32_t err = 0;
                                if (veh_key != 0) {
                                    fn_find(*sam_slot, vehicle_ref, veh_key);
                                    vehicle_ref_acquired = true;
                                    if (vehicle_ref[0x10] != 0) {
                                        const auto* veh_actor = *reinterpret_cast<const uint8_t* const*>(vehicle_ref + 0x08);
                                        const auto* veh_comps = veh_actor ? *reinterpret_cast<const uint8_t* const*>(veh_actor + 0x68) : nullptr;
                                        auto* veh_ride = veh_comps ? *reinterpret_cast<uint8_t* const*>(veh_comps + 0x48) : nullptr;
                                        if (veh_ride && syms.fn_vehicle_ride_off != 0) {
                                            reinterpret_cast<FnVehicleRideOff>(syms.fn_vehicle_ride_off)(
                                                veh_ride, &err, &spawned_key, 0u);
                                            dismounted = (err == 0);
                                        }
                                    }
                                }
                                if (!dismounted && spouse_actor && spouse_ride && spouse_ride[0xEB] != 0) {
                                    const auto* vt = *reinterpret_cast<const uintptr_t* const*>(spouse_actor);
                                    const uintptr_t fn_force_off = vt ? vt[0x2A8 / sizeof(uintptr_t)] : 0;
                                    if (is_in_range(fn_force_off, syms.code_base, syms.code_size)) {
                                        uint64_t dummy_node = 0;
                                        err = 0;
                                        using FnForceRideOff = uint32_t*(__fastcall*)(void*, uint32_t*, const void*);
                                        reinterpret_cast<FnForceRideOff>(fn_force_off)(spouse_actor, &err, &dummy_node);
                                        dismounted = (err == 0);
                                    }
                                }
                                fb.detail = err;
                                fb.status = dismounted ? 1u : 4u;
                            }
                        }
                    }
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        fb.status = 4;
    }

    if (vehicle_ref_acquired) {
        seh_release_actor_ref(syms, vehicle_ref);
    }
    if (spouse_ref_acquired) {
        seh_release_actor_ref(syms, spouse_ref);
    }
    push_server_feedback(fb);
}

void seh_execute_server_dynamic_cmd(const ResolvedSpouseSymbols& syms, const void* server_self_player,
    const NaxServerSpouseCmd& cmd) noexcept {
    ServerSpouseFeedback fb{};
    fb.kind = static_cast<uint8_t>(FeedbackKind::DynamicMirror);
    fb.actor_key = cmd.target_actor_key;
    fb.primary_key = (cmd.inject_count > 0) ? cmd.inject_keys[0] : kInvalidIndex16;
    fb.status = 3;

    alignas(16) uint8_t actor_ref[0x28] = {};
    bool ref_acquired = false;

    __try {
        if (server_self_player && cmd.inject_count > 0 && cmd.inject_count <= kMaxRomanceKeysPerCmd) {
            const auto* sp = reinterpret_cast<const uint8_t*>(server_self_player);
            const auto* pinfo = *reinterpret_cast<const uint8_t* const*>(sp + 0x88);
            if (pinfo && pinfo[1] == 1 && sp[0x96] != 0) {
                void** sam_slot = *syms.g_server_actor_mgr;
                if (sam_slot && *sam_slot) {
                    void* sam_inner = *sam_slot;
                    reinterpret_cast<FnFindActorByKey>(syms.fn_find_actor_by_key)(sam_inner, actor_ref, cmd.target_actor_key);
                    ref_acquired = true;

                    if (actor_ref[0x10] != 0) {
                        auto* target_actor = *reinterpret_cast<uint8_t**>(actor_ref + 0x08);
                        if (target_actor) {
                            const auto* info = *reinterpret_cast<const uint8_t* const*>(target_actor + 0x88);
                            const auto* comps = *reinterpret_cast<const uint8_t* const*>(target_actor + 0x68);
                            const auto* status_comp = comps ? *reinterpret_cast<const uint8_t* const*>(comps + 0x20) : nullptr;
                            auto* inter_comp = comps ? *reinterpret_cast<uint8_t* const*>(comps + 0x98) : nullptr;
                            const bool type_ok = (info && info[1] != 0 && info[1] != kActorTypeGimmick);
                            const bool char_ok = (status_comp &&
                                *reinterpret_cast<const uint16_t*>(status_comp + 0x30) == cmd.expected_char_idx);
                            if (type_ok && char_ok && inter_comp) {
                                ResolvedJobInteractions jk{};
                                jk.shop_360_idx = cmd.shop_360_idx;
                                jk.shop_120_idx = cmd.shop_120_idx;
                                jk.func_talk_360_idx = cmd.func_talk_360_idx;

                                uint32_t new_cnt = 0;
                                fb.status = seh_ensure_dynamic_interactions_locked(
                                    syms,
                                    target_actor,
                                    inter_comp,
                                    cmd.expected_char_idx,
                                    cmd.inject_keys,
                                    cmd.inject_count,
                                    jk,
                                    cmd.seed_from_char_info != 0,
                                    new_cnt);
                                fb.new_count = new_cnt;
                            }
                        }
                    }
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        fb.status = 4;
    }

    if (ref_acquired) {
        seh_release_actor_ref(syms, actor_ref);
    }
    push_server_feedback(fb);
}

bool is_tracked_affection_key_lockfree(uint32_t interaction_key) noexcept {
    if (interaction_key == 0) return false;
    const uint32_t cnt = g_affection_key_count.load(std::memory_order_acquire);
    const uint32_t limit = (cnt < kMaxTrackedAffectionKeys) ? cnt : static_cast<uint32_t>(kMaxTrackedAffectionKeys);
    for (uint32_t i = 0; i < limit; ++i) {
        if (g_affection_keys[i].load(std::memory_order_relaxed) == interaction_key) {
            return true;
        }
    }
    return false;
}

bool is_tracked_talk_key_lockfree(uint32_t interaction_key) noexcept {
    if (interaction_key == 0) return false;
    const uint32_t cnt = g_spouse_talk_key_count.load(std::memory_order_acquire);
    const uint32_t limit = (cnt < kMaxTrackedTalkKeys) ? cnt : static_cast<uint32_t>(kMaxTrackedTalkKeys);
    for (uint32_t i = 0; i < limit; ++i) {
        if (g_spouse_talk_keys[i].load(std::memory_order_relaxed) == interaction_key) {
            return true;
        }
    }
    return false;
}

void seh_try_apply_affection_buff_from_dostep(const ResolvedSpouseSymbols& syms, const void* ctx) noexcept {
    const uint16_t skill_idx = g_affection_buff_skill_idx.load(std::memory_order_acquire);
    const bool buff_enabled = (skill_idx != kInvalidIndex16 && syms.can_apply_affection_buff() &&
        g_affection_buff_enabled.load(std::memory_order_acquire));
    const bool speak_enabled = (g_spouse_speak_hook_enabled.load(std::memory_order_acquire) &&
        syms.can_summon_spouse());
    const uint32_t cheekkiss_key = g_cheekkiss_interaction_key.load(std::memory_order_acquire);
    const bool kiss_enabled = (g_real_lip_kiss_enabled.load(std::memory_order_acquire) && cheekkiss_key != 0u);
    if (!buff_enabled && !speak_enabled && !kiss_enabled) {
        return;
    }

    const void* server_self_player = nullptr;
    uint32_t target_actor_key = 0;
    uint32_t interaction_key = 0;
    __try {
        const auto* c = reinterpret_cast<const uint8_t*>(ctx);
        uint16_t payload_sz = 0;
        const uint8_t* payload_buf = nullptr;
        std::memcpy(&server_self_player, c + 0x00, sizeof(server_self_player));
        std::memcpy(&payload_sz, c + 0x10, sizeof(payload_sz));
        std::memcpy(&payload_buf, c + 0x18, sizeof(payload_buf));
        // Verified from TrocTrInteractionDoStepReq (0x0B3D, 0xd8bdf0 & 0xb5c990):
        //   +0x00..+0x04 = 5-byte header, +0x05 = initiator_actor_key (self),
        //   +0x09 = target_actor_key (looked up in g_server_actor_mgr at 0xb5cad2),
        //   +0x0D = interaction_key (looked up in g_interaction_info_mgr at 0xb5ca07).
        if (!server_self_player || !payload_buf || payload_sz < 17u) {
            return;
        }
        std::memcpy(&target_actor_key, payload_buf + 0x09, sizeof(target_actor_key));
        std::memcpy(&interaction_key, payload_buf + 0x0D, sizeof(interaction_key));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return;
    }

    if (target_actor_key == 0) {
        return;
    }

    const bool is_affection = buff_enabled && is_tracked_affection_key_lockfree(interaction_key);
    const bool is_talk = speak_enabled && is_tracked_talk_key_lockfree(interaction_key);
    const bool is_cheekkiss = kiss_enabled && (interaction_key == cheekkiss_key);
    if (!is_affection && !is_talk && !is_cheekkiss) {
        return;
    }

    const uint64_t now_ms = GetTickCount64();
    const uint64_t cooldown = g_affection_buff_cooldown_ms.load(std::memory_order_relaxed);
    const uint64_t prev_ms = g_last_affection_buff_ms.load(std::memory_order_relaxed);
    const bool skill_cd_ready = (prev_ms == 0 || now_ms < prev_ms || (now_ms - prev_ms) >= cooldown);

    if (is_talk && !is_affection) {
        const uint64_t prev_sp = g_last_spouse_speak_ms.load(std::memory_order_relaxed);
        if (prev_sp != 0 && now_ms >= prev_sp && (now_ms - prev_sp) < 750u) {
            return;
        }
    }

    ServerSpouseFeedback fb{};
    fb.kind = static_cast<uint8_t>(is_affection ? FeedbackKind::AffectionBuff : FeedbackKind::SpouseSpeak);
    fb.actor_key = target_actor_key;
    fb.primary_key = skill_idx;
    fb.detail = interaction_key;
    fb.status = 0;

    __try {
        const auto* sp = reinterpret_cast<const uint8_t*>(server_self_player);
        const auto* pinfo = *reinterpret_cast<const uint8_t* const*>(sp + 0x88);
        const auto* comps = *reinterpret_cast<const uint8_t* const*>(sp + 0x68);
        if (!pinfo || pinfo[1] != 1 || sp[0x96] == 0 || !comps) {
            return;
        }
        const auto* status_comp = *reinterpret_cast<const uint8_t* const*>(comps + 0x20);
        const auto* misc_comp = *reinterpret_cast<const uint8_t* const*>(comps + 0x168);
        auto* skill_comp = *reinterpret_cast<uint8_t* const*>(comps + 0xF0);
        if (!status_comp || !misc_comp) {
            return;
        }
        const uint16_t self_char_idx = *reinterpret_cast<const uint16_t*>(status_comp + 0x30);
        bool married = false;
        uint32_t spouse_npc_id = 0;
        uint32_t spawned_key = 0;
        if (!seh_query_active_spouse_locked(syms, sp, misc_comp, self_char_idx, married, spouse_npc_id, spawned_key)) {
            return;
        }
        if (!married) {
            return;
        }
        bool is_target_spouse = (spawned_key != 0 && spawned_key == target_actor_key);
        if (!is_target_spouse && spouse_npc_id != 0 && syms.g_server_actor_mgr && syms.fn_find_actor_by_key) {
            alignas(16) uint8_t actor_ref[0x28] = {};
            bool ref_acq = false;
            __try {
                void** sam_slot = *syms.g_server_actor_mgr;
                if (sam_slot && *sam_slot) {
                    reinterpret_cast<FnFindActorByKey>(syms.fn_find_actor_by_key)(*sam_slot, actor_ref, target_actor_key);
                    ref_acq = true;
                    if (actor_ref[0x10] != 0) {
                        const auto* t_actor = *reinterpret_cast<const uint8_t* const*>(actor_ref + 0x08);
                        const auto* t_comps = t_actor ? *reinterpret_cast<const uint8_t* const*>(t_actor + 0x68) : nullptr;
                        const auto* t_status = t_comps ? *reinterpret_cast<const uint8_t* const*>(t_comps + 0x20) : nullptr;
                        const auto* t_sub = t_status ? *reinterpret_cast<const uint8_t* const*>(t_status + 0x28) : nullptr;
                        if (t_sub && *reinterpret_cast<const uint32_t*>(t_sub + 0x28) == spouse_npc_id) {
                            is_target_spouse = true;
                        }
                    }
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                is_target_spouse = false;
            }
            if (ref_acq) {
                seh_release_actor_ref(syms, actor_ref);
            }
        }
        if (!is_target_spouse) {
            return;
        }

        if (is_cheekkiss) {
            ServerSpouseFeedback kfb{};
            kfb.kind = static_cast<uint8_t>(FeedbackKind::CheekKissStarted);
            kfb.actor_key = target_actor_key;
            kfb.detail = interaction_key;
            kfb.status = 1;
            push_server_feedback(kfb);
        }

        if (is_talk && !is_affection) {
            g_last_spouse_speak_ms.store(now_ms, std::memory_order_relaxed);
            fb.kind = static_cast<uint8_t>(FeedbackKind::SpouseSpeak);
            fb.status = 1;
        } else if (is_affection) {
            if (skill_cd_ready && skill_comp) {
                uint32_t err = 0;
                const uint16_t sidx_local = skill_idx;
                reinterpret_cast<FnApplySelfSkill>(syms.fn_apply_self_skill)(skill_comp, &err, &sidx_local, 1u, 1u, 1u);
                g_last_affection_buff_ms.store(now_ms, std::memory_order_relaxed);
                fb.status = (err == 0) ? 1u : 4u;
                fb.new_count = err;
            } else {
                const uint64_t prev_ab = g_last_affection_banter_ms.load(std::memory_order_relaxed);
                if (prev_ab == 0 || now_ms < prev_ab || (now_ms - prev_ab) >= 1500u) {
                    g_last_affection_banter_ms.store(now_ms, std::memory_order_relaxed);
                    fb.kind = static_cast<uint8_t>(FeedbackKind::AffectionBanterOnly);
                    fb.status = 1;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        fb.status = is_affection ? 4u : 0u;
    }

    if (fb.status != 0) {
        push_server_feedback(fb);
    }
}

// Zero-code-patch vtable wrapper on TrocTrInteractionDoStepReq (0x0B3D) singleton in writable .trace.
// Calls original handler first; on success for a tracked romance or speak interaction on a married spouse, applies Affection Buff / Banter.
// Never allocates heap memory or throws.
uint32_t* __fastcall nax_troc_dostep_wrapper(void* handler, uint32_t* out_err, const void* ctx) noexcept {
    uint32_t* res = out_err;
    if (auto orig = g_dostep_orig_fn.load(std::memory_order_acquire)) {
        res = orig(handler, out_err, ctx);
    } else if (out_err) {
        *out_err = 0;
    }

    if (g_server_shutdown.load(std::memory_order_acquire) ||
        !g_server_syms_ready.load(std::memory_order_acquire) ||
        (!g_affection_buff_enabled.load(std::memory_order_acquire) &&
         !g_spouse_speak_hook_enabled.load(std::memory_order_acquire) &&
         !g_real_lip_kiss_enabled.load(std::memory_order_acquire)) ||
        !ctx) {
        return res;
    }

    seh_try_apply_affection_buff_from_dostep(g_server_syms, ctx);
    return res;
}

bool seh_install_dostep_vtable_hook(const ResolvedSpouseSymbols& syms) noexcept {
    if (g_dostep_handler_obj.load(std::memory_order_acquire) != nullptr) {
        return true;
    }
    if (!syms.can_apply_affection_buff()) {
        return false;
    }
    __try {
        auto fn_get_mgr = reinterpret_cast<FnGetTrocHandlerMgr>(syms.fn_get_troc_handler_mgr);
        auto fn_find = reinterpret_cast<FnFindTrocHandler>(syms.fn_find_troc_handler);
        void* mgr = fn_get_mgr();
        const uint32_t table_ver = *syms.g_troc_handler_table_ver;
        void* handler = fn_find(mgr, kOpcodeInteractionDoStepReq, table_ver);
        if (!handler) return false;

        // Verify opcode field at handler + 0x0C matches 0x0B3D before touching vtable pointer.
        if (*reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(handler) + 0x0C) != kOpcodeInteractionDoStepReq) {
            return false;
        }
        auto* orig_vt = *reinterpret_cast<uintptr_t* const*>(handler);
        const uintptr_t orig_vt_va = reinterpret_cast<uintptr_t>(orig_vt);
        if (!orig_vt || orig_vt_va < sizeof(uintptr_t) ||
            !is_in_module(orig_vt_va - sizeof(uintptr_t), syms.module_base, syms.image_size) ||
            !is_in_module(orig_vt_va + kServerHandlerVtableSlots * sizeof(uintptr_t) - 1, syms.module_base, syms.image_size) ||
            !is_in_range(orig_vt[2], syms.code_base, syms.code_size)) {
            return false;
        }

        // Preserve MSVC RTTI CompleteObjectLocator at vtable[-1] in storage slot [0].
        g_dostep_vtable_storage[0] = orig_vt[-1];
        std::memcpy(g_dostep_vtable_storage + 1, orig_vt, kServerHandlerVtableSlots * sizeof(uintptr_t));
        g_dostep_vtable_storage[1 + 2] = reinterpret_cast<uintptr_t>(&nax_troc_dostep_wrapper);

        g_dostep_orig_fn.store(reinterpret_cast<FnTrocHandlerExec>(orig_vt[2]), std::memory_order_release);
        g_dostep_orig_vtable.store(orig_vt, std::memory_order_release);

        void* prev = InterlockedCompareExchangePointer(
            reinterpret_cast<PVOID*>(handler),
            reinterpret_cast<PVOID>(g_dostep_vtable_storage + 1),
            reinterpret_cast<PVOID>(orig_vt));
        if (prev != reinterpret_cast<PVOID>(orig_vt)) {
            g_dostep_orig_fn.store(nullptr, std::memory_order_release);
            g_dostep_orig_vtable.store(nullptr, std::memory_order_release);
            return false;
        }
        g_dostep_handler_obj.store(handler, std::memory_order_release);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void seh_restore_dostep_vtable_hook() noexcept {
    void* handler = g_dostep_handler_obj.exchange(nullptr, std::memory_order_acq_rel);
    uintptr_t* orig_vt = g_dostep_orig_vtable.load(std::memory_order_acquire);
    if (!handler || !orig_vt) {
        return;
    }
    __try {
        InterlockedCompareExchangePointer(
            reinterpret_cast<PVOID*>(handler),
            reinterpret_cast<PVOID>(orig_vt),
            reinterpret_cast<PVOID>(g_dostep_vtable_storage + 1));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// Server worker shard handler callback (replaces slot +0x10 on cloned 0x080E Troc handler vtable).
// Reads misaligned ctx ([rbp - 0x19]) via std::memcpy, returns out_err in rax, never allocates heap memory or throws.
uint32_t* __fastcall nax_server_spouse_callback(void* /*handler*/, uint32_t* out_err, const void* ctx) noexcept {
    if (out_err) {
        *out_err = 0;
    }
    if (g_server_shutdown.load(std::memory_order_acquire) ||
        !g_server_syms_ready.load(std::memory_order_acquire) || !ctx) {
        return out_err;
    }

    const void* server_self_player = nullptr;
    NaxServerSpouseWireToken tok{};
    bool parsed = false;
    __try {
        const auto* c = reinterpret_cast<const uint8_t*>(ctx);
        uint16_t payload_sz = 0;
        const uint8_t* payload_buf = nullptr;
        std::memcpy(&server_self_player, c + 0x00, sizeof(server_self_player));
        std::memcpy(&payload_sz, c + 0x10, sizeof(payload_sz));
        std::memcpy(&payload_buf, c + 0x18, sizeof(payload_buf));
        if (server_self_player && payload_buf && payload_sz == sizeof(NaxServerSpouseWireToken)) {
            std::memcpy(&tok, payload_buf, sizeof(tok));
            parsed = (tok.opcode == kOpcodePickUpItemOnceTimer && tok.tag == 0xFCu && tok.magic == 0x4A53584Eu);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        parsed = false;
    }

    if (!parsed || tok.slot_idx >= kServerCmdSlotCount) {
        return out_err;
    }

    auto& slot = g_server_cmd_slots[tok.slot_idx];
    if (slot.ready_seq.load(std::memory_order_acquire) != tok.seq) {
        return out_err;
    }
    const NaxServerSpouseCmd cmd = slot.data;
    slot.dispatched_ms.store(0, std::memory_order_relaxed);
    slot.ready_seq.store(0, std::memory_order_release);

    if (cmd.seq == tok.seq) {
        if (cmd.cmd_kind == static_cast<uint8_t>(ServerCmdKind::SummonSpouse)) {
            seh_execute_server_summon_cmd(g_server_syms, server_self_player, cmd);
        } else if (cmd.cmd_kind == static_cast<uint8_t>(ServerCmdKind::JoinSpouseParty)) {
            seh_execute_server_party_cmd(g_server_syms, server_self_player, cmd, true);
        } else if (cmd.cmd_kind == static_cast<uint8_t>(ServerCmdKind::LeaveSpouseParty)) {
            seh_execute_server_party_cmd(g_server_syms, server_self_player, cmd, false);
        } else if (cmd.cmd_kind == static_cast<uint8_t>(ServerCmdKind::EquipSpouseWeapon)) {
            seh_execute_server_equip_weapon_cmd(g_server_syms, server_self_player, cmd);
        } else if (cmd.cmd_kind == static_cast<uint8_t>(ServerCmdKind::SyncSpouseCombat)) {
            seh_execute_server_combat_cmd(g_server_syms, server_self_player, cmd);
        } else if (cmd.cmd_kind == static_cast<uint8_t>(ServerCmdKind::MountSpouseOnVehicle)) {
            seh_execute_server_mount_cmd(g_server_syms, server_self_player, cmd);
        } else if (cmd.cmd_kind == static_cast<uint8_t>(ServerCmdKind::DismountSpouseFromVehicle)) {
            seh_execute_server_dismount_cmd(g_server_syms, server_self_player, cmd);
        } else if (cmd.cmd_kind == static_cast<uint8_t>(ServerCmdKind::CastWitchMagic)) {
            seh_execute_server_witch_magic_cmd(g_server_syms, server_self_player, cmd);
        } else if (cmd.cmd_kind == static_cast<uint8_t>(ServerCmdKind::AlignSpouseForKiss)) {
            seh_execute_server_align_kiss_cmd(g_server_syms, server_self_player, cmd);
        } else if (cmd.target_actor_key != 0 && cmd.expected_char_idx != kInvalidIndex16) {
            seh_execute_server_dynamic_cmd(g_server_syms, server_self_player, cmd);
        }
    }
    return out_err;
}

bool seh_init_cloned_server_handler(const ResolvedSpouseSymbols& syms) noexcept {
    __try {
        if (!syms.can_dispatch_server_dynamic_guard()) return false;
        auto fn_get_mgr = reinterpret_cast<FnGetTrocHandlerMgr>(syms.fn_get_troc_handler_mgr);
        auto fn_find = reinterpret_cast<FnFindTrocHandler>(syms.fn_find_troc_handler);
        void* mgr = fn_get_mgr();
        const uint32_t table_ver = *syms.g_troc_handler_table_ver;
        void* orig_handler = fn_find(mgr, kOpcodePickUpItemOnceTimer, table_ver);
        if (!orig_handler) return false;

        const auto* orig_vt = *reinterpret_cast<const uintptr_t* const*>(orig_handler);
        const uintptr_t orig_vt_va = reinterpret_cast<uintptr_t>(orig_vt);
        if (!orig_vt || orig_vt_va < 0x10000u) {
            return false;
        }
        // Preserve MSVC RTTI CompleteObjectLocator at vtable[-1] in storage slot [0].
        // Allow third-party hooked vtables/vtable[2] because we replace vtable[2] with our own callback and never call orig_vt[2].
        g_spouse_handler_vtable_storage[0] = orig_vt[-1];
        std::memcpy(g_spouse_handler_vtable_storage + 1, orig_vt, kServerHandlerVtableSlots * sizeof(uintptr_t));
        g_spouse_handler_vtable_storage[1 + 2] = reinterpret_cast<uintptr_t>(&nax_server_spouse_callback);

        std::memcpy(g_spouse_handler_storage, orig_handler, kMaxServerHandlerSize);
        const uintptr_t custom_vt_va = reinterpret_cast<uintptr_t>(g_spouse_handler_vtable_storage + 1);
        std::memcpy(g_spouse_handler_storage, &custom_vt_va, sizeof(custom_vt_va));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Posts an exact 13-byte (0x0D) ServerTimerTask matching Crimson Desert's verified 0x080E layout.
bool seh_post_server_token(const ResolvedSpouseSymbols& syms, uint32_t self_actor_key,
    uint32_t self_session_id, const NaxServerSpouseWireToken& token) noexcept {
    __try {
        if (!syms.can_dispatch_server_dynamic_guard() || self_actor_key == 0 || self_session_id == 0) {
            return false;
        }
        if (!has_valid_engine_tls()) return false;
        void* server_net = *syms.g_server_net;
        if (!server_net) return false;

        auto fn_alloc = reinterpret_cast<FnAllocServerTimerTask>(syms.fn_alloc_server_timer_task);
        auto fn_post = reinterpret_cast<FnPostServerTimerPacket>(syms.fn_post_server_timer_packet);
        void* task = fn_alloc(nullptr, static_cast<uint32_t>(sizeof(token)));
        if (!task) return false;

        auto* t = reinterpret_cast<uint8_t*>(task);
        void* payload_buf = *reinterpret_cast<void**>(t + 0x70);
        if (!payload_buf) return false;

        void* custom_handler = g_spouse_handler_storage;
        *reinterpret_cast<uint32_t*>(t + 0x30) = 1;
        *reinterpret_cast<uint32_t*>(t + 0x40) = 0;
        *reinterpret_cast<uint64_t*>(t + 0x48) = 0;
        *reinterpret_cast<uint32_t*>(t + 0x50) = self_actor_key;
        *reinterpret_cast<uint32_t*>(t + 0x54) = 0;
        *reinterpret_cast<uint32_t*>(t + 0x58) = self_session_id;
        *reinterpret_cast<void**>(t + 0x60) = custom_handler;
        *reinterpret_cast<uint16_t*>(t + 0x68) = static_cast<uint16_t>(sizeof(token));
        t[0x78] = 1;

        std::memcpy(payload_buf, &token, sizeof(token));

        // Force-queue (arg4 = 1) onto the player's server worker shard.
        fn_post(server_net, task, custom_handler, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

bool SpouseJobsBridge::initialize(uintptr_t module_base) {
    syms_ = ResolvedSpouseSymbols{};
    syms_.module_base = module_base;
    g_server_syms_ready.store(false, std::memory_order_release);

    nax::SectionSpan code_sec{};
    if (!nax::find_loaded_pe_primary_code_section(module_base, code_sec)) {
        nax::Logger::instance().error("Failed to locate primary executable code section of CrimsonDesert.exe.");
        return false;
    }
    syms_.image_size = code_sec.image_size;
    syms_.code_base = code_sec.base_va;
    syms_.code_size = code_sec.size;

    const auto* code_bytes = code_sec.data;
    const uintptr_t code_va = code_sec.base_va;
    const uint32_t image_size = code_sec.image_size;

    auto try_unique_pat = [&](const char* pat_str, size_t& out_off) -> bool {
        const auto parsed = nax::parse_aob(pat_str);
        return parsed.valid() && nax::find_aob_unique_readable(code_bytes, code_sec.size, parsed, out_off);
    };

    auto find_unique_pat = [&](const char* label, const char* pat_str, size_t& out_off) -> bool {
        if (!try_unique_pat(pat_str, out_off)) {
            nax::Logger::instance().warn("AOB failed: %s.", label);
            return false;
        }
        return true;
    };

    static constexpr uint8_t kMovRaxRip[3] = {0x48, 0x8B, 0x05};
    static constexpr uint8_t kMovRcxRip[3] = {0x48, 0x8B, 0x0D};
    static constexpr uint8_t kMovR8dRip[3] = {0x44, 0x8B, 0x05};
    static constexpr uint8_t kLeaRaxRip[3] = {0x48, 0x8D, 0x05};
    static constexpr uint8_t kLeaRdxRip[3] = {0x48, 0x8D, 0x15};
    static constexpr uint8_t kLeaRsiRip[3] = {0x48, 0x8D, 0x35};
    static constexpr uint8_t kCallOp[1] = {0xE8};

    size_t hit = 0;

    // 1. g_game_client (verified unique AOB, plus dynamic ClientField prox_list displacements).
    if (find_unique_pat("g_game_client",
            "48 8B 05 ?? ?? ?? ?? 48 8B 88 C8 00 00 00 48 8B 01 48 8D 4D 80 48 89 4C 24 70 C7 44 24 78 00 00 00 00",
            hit)) {
        uintptr_t target = 0;
        if (seh_resolve_rip_checked(code_bytes + hit, code_va + hit, kMovRaxRip, 3, 3, 7, target) &&
            is_in_module(target, module_base, image_size)) {
            syms_.g_game_client = reinterpret_cast<void**>(target);
            if (hit + 0x52 <= code_sec.size &&
                code_bytes[hit + 0x32] == 0x80 && code_bytes[hit + 0x33] == 0xB8 &&
                code_bytes[hit + 0x43] == 0x48 && code_bytes[hit + 0x44] == 0x8B && code_bytes[hit + 0x45] == 0x98 &&
                code_bytes[hit + 0x4A] == 0x8B && code_bytes[hit + 0x4B] == 0x80) {
                uint32_t rdy = 0, ent = 0, cnt = 0;
                std::memcpy(&rdy, code_bytes + hit + 0x34, sizeof(rdy));
                std::memcpy(&ent, code_bytes + hit + 0x46, sizeof(ent));
                std::memcpy(&cnt, code_bytes + hit + 0x4C, sizeof(cnt));
                if (rdy >= 0x100u && rdy <= 0x1000u &&
                    ent >= 0x100u && ent <= 0x1000u &&
                    cnt >= 0x100u && cnt <= 0x1000u) {
                    syms_.prox_ready_off = rdy;
                    syms_.prox_entries_off = ent;
                    syms_.prox_count_off = cnt;
                }
            }
        }
    }

    // 2. g_client_net (optional online/session gate).
    if (find_unique_pat("g_client_net", "B9 14 0B 00 00 66 89 4D 90 88 45 92", hit) &&
        hit + 0x1B <= code_sec.size) {
        uintptr_t target = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x14, code_va + hit + 0x14, kMovRcxRip, 3, 3, 7, target) &&
            is_in_module(target, module_base, image_size)) {
            syms_.g_client_net = reinterpret_cast<void**>(target);
        }
    }

    // 3. g_char_info_mgr (CharacterInfoManager).
    if (find_unique_pat("g_char_info_mgr",
            "8B D3 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 85 C0 48 0F 45 C8 0F B7 41 70 66 89 85 D0 01 00 00 B9 FF FF 00 00",
            hit)) {
        uintptr_t target = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x02, code_va + hit + 0x02, kMovRcxRip, 3, 3, 7, target) &&
            is_in_module(target, module_base, image_size)) {
            syms_.g_char_info_mgr = reinterpret_cast<void**>(target);
        }
    }

    // 4. g_interaction_info_mgr (InteractionInfoManager).
    if (find_unique_pat("g_interaction_info_mgr",
            "41 0F B7 54 24 10 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 85 C0 48 0F 45 C8 0F B6 41 1A 3C 03",
            hit)) {
        uintptr_t target = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x06, code_va + hit + 0x06, kMovRcxRip, 3, 3, 7, target) &&
            is_in_module(target, module_base, image_size)) {
            syms_.g_interaction_info_mgr = reinterpret_cast<void**>(target);
        }
    }

    // 5. g_npc_info_mgr and g_store_info_mgr (ServerStore NpcInfo -> StoreInfo chain).
    if (find_unique_pat("npc_and_store_mgr",
            "0F B7 B1 A4 00 00 00 81 FE FF FF 00 00 74 ?? 48 8B 0D ?? ?? ?? ?? 8B D6 E8 ?? ?? ?? ?? "
            "48 8B 0D ?? ?? ?? ?? 48 85 C0 48 0F 45 C8 0F B7 51 12 81 FA FF FF 00 00 74 ?? 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ??",
            hit)) {
        uintptr_t npc_target = 0;
        uintptr_t store_target = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x0F, code_va + hit + 0x0F, kMovRcxRip, 3, 3, 7, npc_target) &&
            is_in_module(npc_target, module_base, image_size)) {
            syms_.g_npc_info_mgr = reinterpret_cast<void**>(npc_target);
        }
        if (seh_resolve_rip_checked(code_bytes + hit + 0x37, code_va + hit + 0x37, kMovRcxRip, 3, 3, 7, store_target) &&
            is_in_module(store_target, module_base, image_size)) {
            syms_.g_store_info_mgr = reinterpret_cast<void**>(store_target);
        }
    }

    // 6. fn_actor_read_lock, fn_actor_write_lock, and fn_actor_write_unlock.
    if (find_unique_pat("fn_actor_read_lock",
            "49 8B 45 68 48 8B 98 C8 00 00 00 48 85 DB 74 ?? 49 8B 55 08 48 8D 8D ?? ?? 00 00 E8 ?? ?? ?? ?? "
            "90 4C 89 7C 24 58 44 89 7C 24 60 4C 8D 44 24 58 33 D2 48 8B CB E8",
            hit)) {
        uintptr_t fn_lock = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x1B, code_va + hit + 0x1B, kCallOp, 1, 1, 5, fn_lock) &&
            is_in_range(fn_lock, code_va, code_sec.size)) {
            syms_.fn_actor_read_lock = fn_lock;
        }
    }

    if (find_unique_pat("fn_actor_write_lock",
            "48 89 5C 24 08 57 48 83 EC 20 48 89 11 48 8B DA 44 88 41 08 48 8B F9 41 80 F8 01 75 32 B9 01 00 00 00 F0 0F C1 4A 08",
            hit)) {
        syms_.fn_actor_write_lock = code_va + hit;
    }

    if (find_unique_pat("fn_actor_write_unlock",
            "48 89 5C 24 10 57 48 83 EC 20 48 8B 39 0F B6 59 08 48 8B 07 33 D2 48 8B CF FF 50 20 80 FB 01 75 2E B8 FF FF FF FF F0 0F C1 47 08",
            hit)) {
        syms_.fn_actor_write_unlock = code_va + hit;
    }

    // 7. fn_get_living_together_entry (ConditionData_CheckMaritalState).
    if (find_unique_pat("fn_get_living_together_entry",
            "4C 8D 45 48 0F B7 17 49 8B CC E8 ?? ?? ?? ?? 48 85 C0 74 ?? 0F B6 40 0E",
            hit)) {
        uintptr_t fn_lt = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x0A, code_va + hit + 0x0A, kCallOp, 1, 1, 5, fn_lt) &&
            is_in_range(fn_lt, code_va, code_sec.size)) {
            syms_.fn_get_living_together_entry = fn_lt;
        }
    }

    // 8. fn_dyn_interaction_grow and g_empty_pa_string_sentinel (CommonInteractionActorComponent::getInteractions).
    if (find_unique_pat("fn_dyn_interaction_grow",
            "8B 91 88 00 00 00 85 D2 74 ?? 41 39 51 0C 73 ?? 49 8B C9 E8 ?? ?? ?? ?? 48 8B 9E 80 00 00 00 8B 86 88 00 00",
            hit)) {
        uintptr_t fn_grow = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x13, code_va + hit + 0x13, kCallOp, 1, 1, 5, fn_grow) &&
            is_in_range(fn_grow, code_va, code_sec.size)) {
            syms_.fn_dyn_interaction_grow = fn_grow;
        }
    }

    if (find_unique_pat("g_empty_pa_string_sentinel",
            "48 8D 35 ?? ?? ?? ?? 48 89 75 D7 4C 89 65 DF 66 44 89 75 E7 4C 89 65 EF 48 89 75 EF B8 02 00 00 00",
            hit)) {
        uintptr_t sentinel = 0;
        if (seh_resolve_rip_checked(code_bytes + hit, code_va + hit, kLeaRsiRip, 3, 3, 7, sentinel) &&
            is_in_module(sentinel, module_base, image_size)) {
            syms_.g_empty_pa_string_sentinel = sentinel;
        }
    }

    // 9. Optional server worker shard symbols for mirroring Tier 1 dynamic interactions on server actors.
    if (find_unique_pat("server_actor_mgr",
            "44 8B 45 80 48 8D 55 D8 48 8B 0D ?? ?? ?? ?? 48 8B 09 E8 ?? ?? ?? ?? 90 80 7D E8 00",
            hit) && hit + 0x105 <= code_sec.size) {
        uintptr_t sam = 0, fn_find = 0, vt = 0, fn_rel = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x08, code_va + hit + 0x08, kMovRcxRip, 3, 3, 7, sam) &&
            seh_resolve_rip_checked(code_bytes + hit + 0x12, code_va + hit + 0x12, kCallOp, 1, 1, 5, fn_find) &&
            seh_resolve_rip_checked(code_bytes + hit + 0xEA, code_va + hit + 0xEA, kLeaRaxRip, 3, 3, 7, vt) &&
            seh_resolve_rip_checked(code_bytes + hit + 0xF9, code_va + hit + 0xF9, kCallOp, 1, 1, 5, fn_rel) &&
            is_in_module(sam, module_base, image_size) &&
            is_in_range(fn_find, code_va, code_sec.size) &&
            is_in_module(vt, module_base, image_size) &&
            is_in_range(fn_rel, code_va, code_sec.size)) {
            syms_.g_server_actor_mgr = reinterpret_cast<void***>(sam);
            syms_.fn_find_actor_by_key = fn_find;
            syms_.actor_ref_dtor_vt = vt;
            syms_.fn_actor_ref_release = fn_rel;
        }
    }

    if (find_unique_pat("server_timer_0x80e",
            "41 BC 0E 08 00 00 66 44 89 65 AF C6 45 B1 FF 44 88 7D B2 48 8B 43 08 8B 48 60 89 4D B3 66 C7 45 B7 01 01 C6 45 B9 00",
            hit) && hit + 0x64 <= code_sec.size) {
        uintptr_t fn_get_mgr = 0, table_ver = 0, fn_find_h = 0, srv_net = 0, fn_alloc = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x30, code_va + hit + 0x30, kCallOp, 1, 1, 5, fn_get_mgr) &&
            seh_resolve_rip_checked(code_bytes + hit + 0x38, code_va + hit + 0x38, kMovR8dRip, 3, 3, 7, table_ver) &&
            seh_resolve_rip_checked(code_bytes + hit + 0x3F, code_va + hit + 0x3F, kCallOp, 1, 1, 5, fn_find_h) &&
            seh_resolve_rip_checked(code_bytes + hit + 0x47, code_va + hit + 0x47, kMovRaxRip, 3, 3, 7, srv_net) &&
            seh_resolve_rip_checked(code_bytes + hit + 0x5B, code_va + hit + 0x5B, kCallOp, 1, 1, 5, fn_alloc) &&
            is_in_range(fn_get_mgr, code_va, code_sec.size) &&
            is_in_module(table_ver, module_base, image_size) &&
            is_in_range(fn_find_h, code_va, code_sec.size) &&
            is_in_module(srv_net, module_base, image_size) &&
            is_in_range(fn_alloc, code_va, code_sec.size)) {
            syms_.fn_get_troc_handler_mgr = fn_get_mgr;
            syms_.g_troc_handler_table_ver = reinterpret_cast<uint32_t*>(table_ver);
            syms_.fn_find_troc_handler = fn_find_h;
            syms_.g_server_net = reinterpret_cast<void**>(srv_net);
            syms_.fn_alloc_server_timer_task = fn_alloc;
        }
    }

    if (find_unique_pat("fn_post_server_timer_packet",
            "48 89 5C 24 08 48 89 74 24 20 57 48 83 EC 20 48 8B 7A 38 65 48 8B 04 25 58 00 00 00 48 8B 30 45 8B 50 1C",
            hit)) {
        syms_.fn_post_server_timer_packet = code_va + hit;
    }

    // 10. Optional Summon Spouse symbols: fn_spawn_or_unspawn_living_together_npc + fn_get_active_living_together_entry.
    if (find_unique_pat("fn_spawn_or_unspawn_living_together_npc",
            "48 89 5C 24 10 44 88 44 24 18 55 56 57 41 54 41 55 41 56 41 57 48 8B EC 48 81 EC 80 00 00 00 41 0F B7 F9 48 8B F2 4C 8B E9",
            hit) && hit + 0x61 <= code_sec.size) {
        syms_.fn_spawn_or_unspawn_living_together_npc = code_va + hit;
        uintptr_t fn_active_lt = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x5C, code_va + hit + 0x5C, kCallOp, 1, 1, 5, fn_active_lt) &&
            is_in_range(fn_active_lt, code_va, code_sec.size)) {
            syms_.fn_get_active_living_together_entry = fn_active_lt;
        }
    }

    // 11. Optional Affection Buff symbols: fn_apply_self_skill + g_skill_info_mgr.
    if (find_unique_pat("fn_apply_self_skill",
            "49 8B 4F 68 C6 44 24 28 01 C6 44 24 20 01 41 B1 01 4C 8D 45 7F 48 8D 55 8F 48 8B 89 F0 00 00 00 E8",
            hit) && hit + 0x31 <= code_sec.size) {
        uintptr_t fn_apply = 0;
        uintptr_t skill_mgr = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x20, code_va + hit + 0x20, kCallOp, 1, 1, 5, fn_apply) &&
            is_in_range(fn_apply, code_va, code_sec.size)) {
            syms_.fn_apply_self_skill = fn_apply;
        }
        if (seh_resolve_rip_checked(code_bytes + hit + 0x2A, code_va + hit + 0x2A, kMovRcxRip, 3, 3, 7, skill_mgr) &&
            is_in_module(skill_mgr, module_base, image_size)) {
            syms_.g_skill_info_mgr = reinterpret_cast<void**>(skill_mgr);
        }
    }

    // 12. Optional LocalizationManager (g_l10n_mgr, 0x6FBD8A8) with hook-resistant fallbacks for dynamic NPC pronoun fixes.
    {
        uintptr_t l10n_mgr = 0;
        if (try_unique_pat("8B 41 18 48 8B 0D ?? ?? ?? ?? 3B 41 60 72 08 48 8D 05 ?? ?? ?? ?? C3", hit) &&
            hit + 10 <= code_sec.size &&
            seh_resolve_rip_checked(code_bytes + hit + 3, code_va + hit + 3, kMovRcxRip, 3, 3, 7, l10n_mgr) &&
            is_in_module(l10n_mgr, module_base, image_size)) {
            syms_.g_l10n_mgr = reinterpret_cast<void**>(l10n_mgr);
        } else if (try_unique_pat("B2 1C 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 49 89 86 A0 01 00 00 48 8B 7D A0 33 DB", hit) &&
                   hit + 9 <= code_sec.size &&
                   seh_resolve_rip_checked(code_bytes + hit + 2, code_va + hit + 2, kMovRcxRip, 3, 3, 7, l10n_mgr) &&
                   is_in_module(l10n_mgr, module_base, image_size)) {
            syms_.g_l10n_mgr = reinterpret_cast<void**>(l10n_mgr);
        } else if (try_unique_pat("89 44 24 28 B2 0B 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 89 44 24 20 48 8B 08 4C 8B 41 08 33 D2 48 8B C8", hit) &&
                   hit + 13 <= code_sec.size &&
                   seh_resolve_rip_checked(code_bytes + hit + 6, code_va + hit + 6, kMovRcxRip, 3, 3, 7, l10n_mgr) &&
                   is_in_module(l10n_mgr, module_base, image_size)) {
            syms_.g_l10n_mgr = reinterpret_cast<void**>(l10n_mgr);
        } else {
            nax::Logger::instance().warn("AOB failed: g_l10n_mgr.");
        }
    }

    // 13. Optional native AI dialog lookup (fn_find_ai_dialog_entries 0x291EA80 + g_ai_dialog_type_mgr 0x70ABDB0).
    if (find_unique_pat("fn_find_ai_dialog_entries",
            "48 89 5C 24 08 48 89 54 24 10 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 E1 48 81 EC F0 00 00 00 41 0F B7 D9 4D 8B F8 48 8B F2 4C 8B E9",
            hit) && hit + 0x3A <= code_sec.size) {
        syms_.fn_find_ai_dialog_entries = code_va + hit;
        uintptr_t type_mgr = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x33, code_va + hit + 0x33, kMovRcxRip, 3, 3, 7, type_mgr) &&
            is_in_module(type_mgr, module_base, image_size)) {
            syms_.g_ai_dialog_type_mgr = reinterpret_cast<void**>(type_mgr);
        }
    }

    // 14. Optional native ClientAIDialogPlayer::play (fn_play_ai_dialog 0x6416C0 + g_world_mgr 0x70A6888).
    if (find_unique_pat("fn_play_ai_dialog",
            "48 8B C4 48 89 58 08 48 89 70 10 48 89 78 18 55 41 54 41 55 41 56 41 57 48 8D 68 B9 48 81 EC B0 00 00 00 C5 F8 29 70 C8 C5 F8 29 78 B8 4D 8B E1",
            hit) && hit + 0x12B <= code_sec.size) {
        syms_.fn_play_ai_dialog = code_va + hit;
        uintptr_t world_mgr = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x124, code_va + hit + 0x124, kMovRaxRip, 3, 3, 7, world_mgr) &&
            is_in_module(world_mgr, module_base, image_size)) {
            syms_.g_world_mgr = reinterpret_cast<void**>(world_mgr);
        }
    }

    // 15. Optional v1.5.0 ItemInfoManager (g_item_info_mgr 0x70A70B0) via AIFunction_CreateItemAndEquipXXX (0x2653901).
    if (find_unique_pat("g_item_info_mgr",
            "66 89 43 08 B0 01 48 83 C4 20 5B C3 32 C0 48 83 C4 20 5B C3 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 40 53 48 83 EC 20 49 8B 40 70 4C 8B D1 4D 8B C2 48 8B DA 48 8B 08 48 8B 01 FF 90 A0 02 00 00",
            hit) && hit >= 0x84) {
        uintptr_t item_mgr = 0;
        if (seh_resolve_rip_checked(code_bytes + hit - 0x84, code_va + hit - 0x84, kMovRcxRip, 3, 3, 7, item_mgr) &&
            is_in_module(item_mgr, module_base, image_size)) {
            syms_.g_item_info_mgr = reinterpret_cast<void**>(item_mgr);
        }
    }

    // 16. Optional v1.5.0 ClearAggro helpers (fn_clear_aggro_a 0x2561220, fn_clear_aggro_b 0x2561A40).
    if (find_unique_pat("fn_clear_aggro",
            "48 8B 43 68 48 8B 88 90 00 00 00 48 8B 01 FF 90 40 01 00 00 48 8B 4B 68 B2 22 48 8B 89 90 00 00 00 E8 ?? ?? ?? ?? 48 8B 4B 68 B2 22 48 8B 89 90 00 00 00 E8 ?? ?? ?? ??",
            hit) && hit + 0x38 <= code_sec.size) {
        uintptr_t fn_a = 0;
        uintptr_t fn_b = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x21, code_va + hit + 0x21, kCallOp, 1, 1, 5, fn_a) &&
            seh_resolve_rip_checked(code_bytes + hit + 0x33, code_va + hit + 0x33, kCallOp, 1, 1, 5, fn_b) &&
            is_in_range(fn_a, code_va, code_sec.size) &&
            is_in_range(fn_b, code_va, code_sec.size)) {
            syms_.fn_clear_aggro_a = fn_a;
            syms_.fn_clear_aggro_b = fn_b;
        }
    }

    // 17. Optional v1.5.0 CopyAggro helper (fn_copy_aggro 0x2560A70).
    if (find_unique_pat("fn_copy_aggro",
            "48 8B 07 48 8B 48 08 48 8B 49 68 41 B0 0E 48 8B 54 24 28 48 8B 89 90 00 00 00 E8 ?? ?? ?? ??",
            hit) && hit + 0x1F <= code_sec.size) {
        uintptr_t fn_copy = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x1A, code_va + hit + 0x1A, kCallOp, 1, 1, 5, fn_copy) &&
            is_in_range(fn_copy, code_va, code_sec.size)) {
            syms_.fn_copy_aggro = fn_copy;
        }
    }

    // 18. Optional v1.5.0 VehicleInfoManager + RideOnContext init/execute (0x70A70C8, 0x24432A0, 0x2443840).
    if (find_unique_pat("fn_ride_on",
            "41 0F B7 14 24 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 85 C0 48 0F 45 C8 8B A9 98 00 00 00 8B F3 85 ED 74 46",
            hit) && hit + 0x65 <= code_sec.size) {
        uintptr_t veh_mgr = 0;
        uintptr_t fn_init = 0;
        uintptr_t fn_exec = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x05, code_va + hit + 0x05, kMovRcxRip, 3, 3, 7, veh_mgr) &&
            seh_resolve_rip_checked(code_bytes + hit + 0x4E, code_va + hit + 0x4E, kCallOp, 1, 1, 5, fn_init) &&
            seh_resolve_rip_checked(code_bytes + hit + 0x60, code_va + hit + 0x60, kCallOp, 1, 1, 5, fn_exec) &&
            is_in_module(veh_mgr, module_base, image_size) &&
            is_in_range(fn_init, code_va, code_sec.size) &&
            is_in_range(fn_exec, code_va, code_sec.size)) {
            syms_.g_vehicle_info_mgr = reinterpret_cast<void**>(veh_mgr);
            syms_.fn_ride_on_init = fn_init;
            syms_.fn_ride_on_execute = fn_exec;
        }
    }

    // 19. Optional v1.5.0 ServerVehicleActorComponent::rideOff (0x256B360 via loop anchor 0x256B3F7).
    if (find_unique_pat("fn_vehicle_ride_off",
            "40 32 F6 8B 0B 0F 1F 40 00 44 0F B6 FE 43 8B 44 BE 48 3B C1 74 74 40 FE C6 40 80 FE 10 7C EA",
            hit) && hit >= 0x97) {
        static constexpr uint8_t kRideOffPrologue[5] = {0x44, 0x89, 0x4C, 0x24, 0x20};
        const uint8_t first_op = code_bytes[hit - 0x97];
        if (std::memcmp(code_bytes + hit - 0x97, kRideOffPrologue, sizeof(kRideOffPrologue)) == 0 ||
            first_op == 0xE9u || first_op == 0xFFu) {
            syms_.fn_vehicle_ride_off = code_va + hit - 0x97;
        }
    }

    // 23. v1.9.0 RideStatInfo lookup (fn_get_actor_ride_stat_idx 0x1A52C80, g_ride_stat_info_mgr 0x70A7048, fn_get_ride_stat_info 0x3F1C70).
    if (find_unique_pat("ride_stat_lookup",
            "48 8B CB E8 ?? ?? ?? ?? 0F B7 5D 57 8B D3 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ??",
            hit) && hit + 0x1A <= code_sec.size) {
        uintptr_t fn_idx = 0, rstat_mgr = 0, fn_get = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x03, code_va + hit + 0x03, kCallOp, 1, 1, 5, fn_idx) &&
            seh_resolve_rip_checked(code_bytes + hit + 0x0E, code_va + hit + 0x0E, kMovRcxRip, 3, 3, 7, rstat_mgr) &&
            seh_resolve_rip_checked(code_bytes + hit + 0x15, code_va + hit + 0x15, kCallOp, 1, 1, 5, fn_get) &&
            is_in_range(fn_idx, code_va, code_sec.size) &&
            is_in_module(rstat_mgr, module_base, image_size) &&
            is_in_range(fn_get, code_va, code_sec.size)) {
            syms_.fn_get_actor_ride_stat_idx = fn_idx;
            syms_.g_ride_stat_info_mgr = reinterpret_cast<void**>(rstat_mgr);
            syms_.fn_get_ride_stat_info = fn_get;
        }
    }

    // 24. v1.9.0 OnPartyJoin_Follow AI event dispatch (0x2D0808B..0x2D080D8).
    if (find_unique_pat("on_party_join_follow",
            "48 8D 15 ?? ?? ?? ?? 48 8D 4D 00 E8 ?? ?? ?? ?? 48 8B D0 48 8D 8D D0 00 00 00 E8 ?? ?? ?? ??",
            hit) && hit + 0x4D <= code_sec.size) {
        uintptr_t desc = 0, fn_key = 0, fn_init = 0, fn_send = 0;
        if (seh_resolve_rip_checked(code_bytes + hit, code_va + hit, kLeaRdxRip, 3, 3, 7, desc) &&
            seh_resolve_rip_checked(code_bytes + hit + 0x0B, code_va + hit + 0x0B, kCallOp, 1, 1, 5, fn_key) &&
            seh_resolve_rip_checked(code_bytes + hit + 0x1A, code_va + hit + 0x1A, kCallOp, 1, 1, 5, fn_init) &&
            seh_resolve_rip_checked(code_bytes + hit + 0x48, code_va + hit + 0x48, kCallOp, 1, 1, 5, fn_send) &&
            is_in_module(desc, module_base, image_size) &&
            is_in_range(fn_key, code_va, code_sec.size) &&
            is_in_range(fn_init, code_va, code_sec.size) &&
            is_in_range(fn_send, code_va, code_sec.size)) {
            syms_.g_ai_event_on_party_join_follow = desc;
            syms_.fn_make_ai_event_key = fn_key;
            syms_.fn_init_ai_event_payload = fn_init;
            syms_.fn_send_actor_ai_event = fn_send;
        }
    }

    // 20. Optional v1.6.0 AppearanceTableLoader manager singleton (g_appearance_mgr 0x70A6A28 at 0x30FEA90).
    if (find_unique_pat("g_appearance_mgr",
            "40 56 41 56 48 83 EC 28 48 8B 05 ?? ?? ?? ?? 48 8B F2 4C 8B F1 4C 8B 00 48 8B 06 49 8B 90 68 00 04 00",
            hit) && hit + 0x0F <= code_sec.size) {
        uintptr_t app_mgr = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x08, code_va + hit + 0x08, kMovRaxRip, 3, 3, 7, app_mgr) &&
            is_in_module(app_mgr, module_base, image_size)) {
            syms_.g_appearance_mgr = reinterpret_cast<void**>(app_mgr);
        }
    }

    // 21. Optional v1.6.0 CharacterPartManager::changePartPrefabs (0x30F6280).
    if (find_unique_pat("fn_change_part_prefabs",
            "48 89 5C 24 10 44 88 4C 24 20 4C 89 44 24 18 48 89 4C 24 08 55 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 90 E2 FF FF B8 70 1E 00 00 E8 ?? ?? ?? ?? 48 2B E0 4D 8B E8 4C",
            hit)) {
        syms_.fn_change_part_prefabs = code_va + hit;
    }

    // 22. Optional v1.6.0 Empty optional PartPrefab sentinel vtable (g_empty_part_opt_sentinel 0x6EB7FF8 at 0x30FED17).
    if (find_unique_pat("g_empty_part_opt_sentinel",
            "48 C1 E6 04 48 03 F7 48 3B FE 0F 84 ?? ?? ?? ?? 4C 8D 05 ?? ?? ?? ?? 48 8D 1D ?? ?? ?? ?? 66 90 48 8B 4F 08 48 8B 41 40",
            hit) && hit + 0x1E <= code_sec.size) {
        static constexpr uint8_t kLeaRbxRip[3] = {0x48, 0x8D, 0x1D};
        uintptr_t opt_sentinel = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x17, code_va + hit + 0x17, kLeaRbxRip, 3, 3, 7, opt_sentinel) &&
            is_in_module(opt_sentinel, module_base, image_size)) {
            syms_.g_empty_part_opt_sentinel = opt_sentinel;
        }
    }

    // 22b. Optional v1.9.12 IconInfoManager (g_icon_info_mgr 0x70A7088) & ItemPartInfoManager (g_item_part_mgr 0x70AD228)
    // for Wardrobe real localized English names & 2D DDS preview icons.
    if (find_unique_pat("g_icon_info_mgr",
            "80 78 08 00 75 ?? 0F B7 48 70 EB ?? 41 8B CC 0F B7 D1 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 0D",
            hit) && hit + 0x19 <= code_sec.size) {
        uintptr_t icon_mgr = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x12, code_va + hit + 0x12, kMovRcxRip, 3, 3, 7, icon_mgr) &&
            is_in_module(icon_mgr, module_base, image_size)) {
            syms_.g_icon_info_mgr = reinterpret_cast<void**>(icon_mgr);
        }
    }
    if (find_unique_pat("g_item_part_mgr",
            "41 8B 1F 8B D3 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 85 C0 48 0F 45 C8 48 8B 41 10 44 38 70 19 0F 85",
            hit) && hit + 0x0C <= code_sec.size) {
        uintptr_t item_part_mgr = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x05, code_va + hit + 0x05, kMovRcxRip, 3, 3, 7, item_part_mgr) &&
            is_in_module(item_part_mgr, module_base, image_size)) {
            syms_.g_item_part_mgr = reinterpret_cast<void**>(item_part_mgr);
        }
    }

    // 23. Optional v1.9.1 ConditionData_CheckMaritalState (0x5F174D8) & ConditionData_HasLivingTogether (0x5F17588) vtables.
    if (find_unique_pat("vt_check_marital_state",
            "48 C7 41 10 00 00 00 00 48 8D 05 ?? ?? ?? ?? 48 89 01 C7 41 1A FF FF 00 00 48 8B C1 C3",
            hit) && hit + 0x0F <= code_sec.size) {
        uintptr_t vt_marital = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x08, code_va + hit + 0x08, kLeaRaxRip, 3, 3, 7, vt_marital) &&
            is_in_module(vt_marital, module_base, image_size)) {
            syms_.vt_check_marital_state = vt_marital;
        }
        // Adjacent constructor (+0x58 from hit, 0x257A6BF) initializes ConditionData_HasLivingTogether.
        uintptr_t vt_has_lt = 0;
        if (hit + 0x5F <= code_sec.size &&
            seh_resolve_rip_checked(code_bytes + hit + 0x58, code_va + hit + 0x58, kLeaRaxRip, 3, 3, 7, vt_has_lt) &&
            is_in_module(vt_has_lt, module_base, image_size)) {
            syms_.vt_has_living_together = vt_has_lt;
        }
    }

    // 24. Optional v1.9.5 Native Store UI opener (UIRequestOpenUIEvent::notify + Store event channel + NpcBuyStore2::onOpen).
    if (find_unique_pat("ui_open_event_notify",
            "4C 8B DC 49 89 5B 18 49 89 73 20 89 54 24 10 57 41 56 41 57 48 81 EC 90 00 00 00 4D 8B F1 4D 8B",
            hit)) {
        syms_.fn_ui_open_event_notify = code_va + hit;
    }
    if (find_unique_pat("ui_store_channel_and_thunk",
            "48 8B 05 ?? ?? ?? ?? 4C 8B B8 B0 00 00 00 4C 89 7D 40 49 8B BF 48 0A 00 00",
            hit) && hit + 0x2E <= code_sec.size) {
        uintptr_t ui_mgr = 0;
        uintptr_t store_thunk = 0;
        if (seh_resolve_rip_checked(code_bytes + hit, code_va + hit, kMovRaxRip, 3, 3, 7, ui_mgr) &&
            is_in_module(ui_mgr, module_base, image_size)) {
            syms_.g_ui_mgr = reinterpret_cast<void**>(ui_mgr);
        }
        if (seh_resolve_rip_checked(code_bytes + hit + 0x27, code_va + hit + 0x27, kLeaRdxRip, 3, 3, 7, store_thunk) &&
            is_in_range(store_thunk, code_va, code_sec.size)) {
            syms_.fn_store_open_thunk = store_thunk;
        }
    }
    if (find_unique_pat("npc_buy_store_on_open",
            "48 89 5C 24 08 57 48 83 EC 50 48 8B D9 C7 44 24 20 00 00 00 00 83 7A 08 00 0F 84 ?? ?? ?? ?? 4C 8B 02 49 8B 40 08 48 8B 50 68 48 8B 42 20 0F B7 48 30 66 89 8B F4 02 00 00",
            hit)) {
        syms_.fn_npc_buy_store_on_open = code_va + hit;
    }
    if (find_unique_pat("npc_sell_store_on_open",
            "48 89 5C 24 08 48 89 74 24 18 57 48 83 EC 50 48 8B D9 C7 44 24 20 00 00 00 00 83 7A 08 00 0F 84",
            hit)) {
        syms_.fn_npc_sell_store_on_open = code_va + hit;
    }
    if (find_unique_pat("item_socket_on_open",
            "48 89 5C 24 08 57 48 83 EC 50 48 8B F9 C7 44 24 20 00 00 00 00 83 7A 08 00 0F 84 ?? ?? ?? ?? 48 8B 1A 48 8B 43 08 48 8B 50 68 48 8B 42 20 0F B7 50 30 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 43 08 8B 58 60 48 8B 40 68 48 8B 48 20 0F B7 41 30 66 89 87 18 04 00 00",
            hit)) {
        syms_.fn_item_socket_on_open = code_va + hit;
    }
    if (find_unique_pat("ui_mode_set_and_holder",
            "48 8B 85 87 00 00 00 0F B6 10 80 FA 12 73 13 41 B0 01 48 8B 0D ?? ?? ?? ?? 48 8B 49 20 E8 ?? ?? ?? ??",
            hit) && hit + 0x22 <= code_sec.size) {
        uintptr_t mode_holder = 0;
        uintptr_t fn_mode = 0;
        if (seh_resolve_rip_checked(code_bytes + hit + 0x12, code_va + hit + 0x12, kMovRcxRip, 3, 3, 7, mode_holder) &&
            is_in_module(mode_holder, module_base, image_size)) {
            syms_.g_ui_mode_holder = reinterpret_cast<void**>(mode_holder);
        }
        if (seh_resolve_rip_checked(code_bytes + hit + 0x1D, code_va + hit + 0x1D, kCallOp, 1, 1, 5, fn_mode) &&
            is_in_range(fn_mode, code_va, code_sec.size)) {
            syms_.fn_set_ui_mode = fn_mode;
        }
    }
    if (find_unique_pat("fn_open_ui_from_item",
            "48 89 5C 24 10 48 89 6C 24 20 56 57 41 54 41 56 41 57 48 83 EC 30 48 8D 71 10 48 8B 06 4C 8B 00 4D 85 C0 0F 84 ?? ?? ?? ?? 41 80 38 00 0F 84 ?? ?? ?? ?? 80 79 09 00 0F 84 ?? ?? ?? ?? 48 8B BA 60 0A 00 00",
            hit)) {
        syms_.fn_open_ui_from_item = code_va + hit;
    }
    if (find_unique_pat("fn_activate_ui_view_notify",
            "4C 8B DC 66 45 89 4B 20 45 88 43 18 53 55 56 57 41 54 41 56 41 57 48 83 EC 50 41 0F B7 F9 45 0F B6 F8 48 8B EA 48 8B F1 80 79 1A 00 74 27 48 8D 51 40",
            hit)) {
        syms_.fn_activate_ui_view_notify = code_va + hit;
    }
    if (find_unique_pat("ui_view_stack_is_open",
            "48 89 5C 24 08 57 48 81 EC 90 00 00 00 48 8B FA 48 8B D9 48 85 D2 0F 84",
            hit)) {
        syms_.fn_is_ui_view_open = code_va + hit;
    }

    // 25. Optional v1.9.3 LoadingManager load_state offset + terminal state (0x254, term=25 on v2.07.01).
    if (find_unique_pat("loading_state_offset",
            "48 8B 05 ?? ?? ?? ?? 48 8B 48 10 80 B9 ?? ?? ?? ?? ?? 73 04 B0 01 EB 42 48 8B 47 08",
            hit) && hit + 0x12 <= code_sec.size) {
        const uint32_t st_off = *reinterpret_cast<const uint32_t*>(code_bytes + hit + 13);
        const uint8_t term = code_bytes[hit + 17];
        if (st_off >= 0x190u && st_off <= 0x1000u && term >= 2u && term <= 128u) {
            syms_.loading_state_offset = st_off;
            syms_.loading_terminal_state = term;
        }
    }

    // 26. Optional v1.10.0 Real Lip-to-Lip Kiss PoseModifier + Skeleton Bone API (zero code patches).
    if (find_unique_pat("fn_find_bone_by_hash",
            "44 8B 89 90 00 00 00 41 B8 00 00 00 00 41 83 E9 01 4C 8B 91 88 00 00 00 78 3A",
            hit)) {
        syms_.fn_find_bone_by_hash = code_va + hit;
    }
    if (find_unique_pat("fn_get_bone_ptr",
            "48 89 5C 24 08 48 89 7C 24 10 4D 8B 59 68 49 0F BE C0 0F B7 D9 49 8D 3C C3 4C 8D 14 1B 45 84 C0",
            hit)) {
        syms_.fn_get_bone_ptr = code_va + hit;
    }
    if (find_unique_pat("fn_get_bone_transform",
            "48 8B C4 48 89 58 08 48 89 70 10 48 89 78 18 4C 89 60 20 55 41 56 41 57 48 81 EC A0 00 00 00 C5 F8 29 70 D8 C5 F8 29 78 C8 48 8D 68 88 48 83 E5 E0 49 8B 40 68 4D 8B F1",
            hit)) {
        syms_.fn_get_bone_transform = code_va + hit;
    }
    if (find_unique_pat("fn_set_bone_transform",
            "48 89 5C 24 08 48 89 7C 24 10 4C 8B 5C 24 28 49 8B D8 44 0F B7 D1 4D 03 D2 49 0F BE F9 45 84 C9 74 20 49 8B 83 88 00 00 00 49 8B 4B 70 46 0F B7 04 10 49 8B 43 78 42 0F B7 04 40 66 41 39 04 0A 75 28 49 8B 84 FB 80 00 00 00 C5 FC 10 02 C5 FC 10 4A 20",
            hit)) {
        syms_.fn_set_bone_transform = code_va + hit;
    }
    if (find_unique_pat("vt_pose_modifier_lookat",
            "57 48 83 EC 20 48 8B D9 48 8D 05 ?? ?? ?? ?? 48 89 01 48 81 C1 08 01 00 00 4C 8D 0D ?? ?? ?? ??",
            hit)) {
        const uintptr_t vt = nax::resolve_rip_relative(code_bytes + hit + 8, code_va + hit + 8, 3, 7);
        if (is_in_range(vt, module_base, image_size)) {
            syms_.vt_pose_modifier_lookat = vt;
        }
    }
    if (find_unique_pat("vt_pose_modifier_eyeblink",
            "C6 41 48 03 48 8D 05 ?? ?? ?? ?? 48 89 01 66 89 69 50 C6 41 52 FF E8 ?? ?? ?? ??",
            hit)) {
        const uintptr_t vt = nax::resolve_rip_relative(code_bytes + hit + 4, code_va + hit + 4, 3, 7);
        if (is_in_range(vt, module_base, image_size)) {
            syms_.vt_pose_modifier_eyeblink = vt;
        }
    }
    if (find_unique_pat("scene_pose_mod_mgr_offset",
            "C5 78 28 CA 4C 8B F1 48 8B B9 ?? ?? 00 00 48 85 FF 0F 84 ?? ?? 00 00 48 8D 9F 68 01 00 00",
            hit) && hit + 14 <= code_sec.size) {
        const uint32_t pm_off = *reinterpret_cast<const uint32_t*>(code_bytes + hit + 10);
        if (pm_off >= 0x100u && pm_off <= 0x1000u) {
            syms_.scene_pose_mod_mgr_offset = pm_off;
        }
    }

    // 27. Optional v1.13.0 Companion Mind read-only HP sensor (ConditionData_GetHpPercent evaluate, zero code patches).
    if (find_unique_pat("hp_stat_setup",
            "48 8B 82 28 08 00 00 48 8B 50 68 48 8B 42 20 4C 8B 70 18 41 BF FB 01 00 00 65 48 8B 04 25 58 00 00 00 48 8B 30 "
            "48 8B 3D ?? ?? ?? ?? 45 33 E4 45 38 24 37 49 0F 45 FC E8 ?? ?? ?? ?? 48 03 F8 "
            "48 8B 05 ?? ?? ?? ?? 45 38 24 37 48 0F 45 05 ?? ?? ?? ?? 48 8B 00 48 8B 48 08 48 8B 59 10 0F B7 9B 80 00 00 00",
            hit)) {
        const uintptr_t t_off = nax::resolve_rip_relative(code_bytes + hit + 0x25, code_va + hit + 0x25, 3, 7);
        const uintptr_t fn_tick = nax::resolve_rip_relative(code_bytes + hit + 0x37, code_va + hit + 0x37, 1, 5);
        const uintptr_t stat_cfg = nax::resolve_rip_relative(code_bytes + hit + 0x3F, code_va + hit + 0x3F, 3, 7);
        if (is_in_range(t_off, module_base, image_size) &&
            is_in_range(fn_tick, code_va, code_sec.size) &&
            is_in_range(stat_cfg, module_base, image_size)) {
            syms_.g_time_offset = t_off;
            syms_.fn_get_tick_time = fn_tick;
            syms_.g_stat_config = reinterpret_cast<void**>(stat_cfg);
        }
    }
    if (find_unique_pat("hp_stat_calls",
            "4C 8B CF 44 0F B7 C3 48 8D 54 24 68 49 8B CE E8 ?? ?? ?? ?? 90 48 8B 4C 24 60 48 8B 01 B2 01 FF 50 20 "
            "48 8B 05 ?? ?? ?? ?? 45 38 24 37 48 0F 45 05 ?? ?? ?? ?? 48 8B 00 48 8B 48 08 48 8B 59 10 0F B7 9B 80 00 00 00 "
            "49 8B 06 4C 8B 40 08 49 8D 50 08 4D 85 C0 49 0F 44 D4 48 8B 12 48 8D 4C 24 60 E8 ?? ?? ?? ?? 90 "
            "44 0F B7 C3 48 8D 54 24 78 49 8B CE E8 ?? ?? ?? ??",
            hit)) {
        const uintptr_t fn_cur = nax::resolve_rip_relative(code_bytes + hit + 0x0F, code_va + hit + 0x0F, 1, 5);
        const uintptr_t fn_max = nax::resolve_rip_relative(code_bytes + hit + 0x73, code_va + hit + 0x73, 1, 5);
        if (is_in_range(fn_cur, code_va, code_sec.size) && is_in_range(fn_max, code_va, code_sec.size)) {
            syms_.fn_get_current_stat = fn_cur;
            syms_.fn_get_max_stat = fn_max;
        }
    }

    // 28. Optional v1.13.0 Companion Mind read-only actor weather sensor (ConditionData_Weather evaluate, zero code patches).
    if (find_unique_pat("weather_eval",
            "48 8B 9A 28 08 00 00 48 8D 54 24 28 48 8B CB E8 ?? ?? ?? ?? 90 80 7C 24 38 00 75 04 B3 02 EB 31 "
            "C7 84 24 88 00 00 00 00 00 00 00 4C 8D 44 24 78 48 8D 94 24 88 00 00 00 48 8B CB E8 ?? ?? ?? ?? "
            "0F B6 4F 18 8B 84 24 88 00 00 00 0F A3 C8 0F 93 C3",
            hit)) {
        const uintptr_t fn_w = nax::resolve_rip_relative(code_bytes + hit + 0x3B, code_va + hit + 0x3B, 1, 5);
        if (is_in_range(fn_w, code_va, code_sec.size)) {
            syms_.fn_get_actor_weather = fn_w;
        }
    }

    // 29. Optional v1.13.0 Companion Mind read-only in-game clock sensor (zero code patches).
    if (find_unique_pat("ingame_time_client",
            "48 8B 41 68 48 8B FA 48 8D 54 24 20 48 8B 98 40 01 00 00 48 8B 05 ?? ?? ?? ?? 48 8B 88 C8 00 00 00 48 8B 09 E8 ?? ?? ?? ??",
            hit)) {
        const uintptr_t g_th = nax::resolve_rip_relative(code_bytes + hit + 19, code_va + hit + 19, 3, 7);
        const uintptr_t fn_t = nax::resolve_rip_relative(code_bytes + hit + 36, code_va + hit + 36, 1, 5);
        if (is_in_range(g_th, module_base, image_size) && is_in_range(fn_t, code_va, code_sec.size)) {
            syms_.g_client_time_holder = reinterpret_cast<void**>(g_th);
            syms_.fn_get_ingame_time = fn_t;
        }
    }

    // 30. Optional read-only GameState layout verification (mode_mgr + 0x30: 0=loading, 1=title, 2=charselect, 3=dataloading, 4=ingame-global, 5=logout).
    // Note: mode_mgr + 0x37 is initialized[4] (always 1 during normal gameplay) and must NOT be treated as a cutscene flag.
    if (find_unique_pat("ui_mode_cutscene_layout",
            "80 79 30 04 0F 85 ?? ?? ?? ?? 40 80 FE 05 0F 85 ?? ?? ?? ?? 41 BF 0E 02 00 00 44 38 71 37",
            hit) && hit + 30 <= code_sec.size) {
        const uint32_t cur_off = code_bytes[hit + 2];
        if (cur_off >= 0x10u && cur_off <= 0x80u) {
            syms_.ui_mode_current_offset = cur_off;
            syms_.ui_mode_layout_verified = true;
        }
    }

    nax::Logger::instance().info(
        "Capabilities: charTables=%d liveDynamicGuard=%d serverMirror=%d summonSpouse=%d affectionBuff=%d nativeBarks=%d equipWeapon=%d combatCtrl=%d rideTogether=%d wardrobe=%d openShop=%d sellShop=%d workshop=%d lipKiss=%d hpSensor=%d weatherSensor=%d timeSensor=%d cutsceneSensor=%d (section='%s' rva=0x%X size=0x%zX)",
        syms_.can_patch_char_tables() ? 1 : 0,
        syms_.can_run_live_dynamic_guard() ? 1 : 0,
        syms_.can_dispatch_server_dynamic_guard() ? 1 : 0,
        syms_.can_summon_spouse() ? 1 : 0,
        syms_.can_apply_affection_buff() ? 1 : 0,
        syms_.can_play_native_voice_barks() ? 1 : 0,
        syms_.can_equip_spouse_weapon() ? 1 : 0,
        syms_.can_control_spouse_combat() ? 1 : 0,
        syms_.can_ride_together() ? 1 : 0,
        syms_.can_customize_spouse_wardrobe() ? 1 : 0,
        syms_.can_open_spouse_shop() ? 1 : 0,
        syms_.can_open_spouse_sell_shop() ? 1 : 0,
        syms_.can_open_witch_workshop() ? 1 : 0,
        syms_.can_run_real_lip_kiss() ? 1 : 0,
        syms_.can_read_actor_hp() ? 1 : 0,
        syms_.can_read_actor_weather() ? 1 : 0,
        syms_.can_read_ingame_time() ? 1 : 0,
        syms_.can_detect_cutscene() ? 1 : 0,
        code_sec.name,
        code_sec.rva,
        code_sec.size);

    if (!syms_.can_patch_char_tables()) {
        nax::Logger::instance().error("Required static info managers did not resolve; Nax-SpouseJobs staying idle.");
        return false;
    }

    g_server_syms = syms_;
    g_server_syms_ready.store(syms_.can_dispatch_server_dynamic_guard(), std::memory_order_release);
    return true;
}

void SpouseJobsBridge::notify_shutdown() noexcept {
    exit_spouse_shop_session(false);
    stop_lip_kiss_and_restore_hooks();
    spouse_voice_player().stop();
    g_server_shutdown.store(true, std::memory_order_release);
    g_affection_buff_enabled.store(false, std::memory_order_release);
    g_spouse_speak_hook_enabled.store(false, std::memory_order_release);
    g_real_lip_kiss_enabled.store(false, std::memory_order_release);
    banter_overlay_.request_stop_async();
    wardrobe_overlay_.request_stop_async();
    restore_npc_pronouns();
    seh_restore_dostep_vtable_hook();
    for (auto& slot : g_server_cmd_slots) {
        slot.dispatched_ms.store(0, std::memory_order_relaxed);
        slot.ready_seq.store(0, std::memory_order_release);
    }
}

void SpouseJobsBridge::reset_world_session_state() noexcept {
    banter_overlay_.clear();
    wardrobe_overlay_.set_visible(false);
    exit_spouse_shop_session(false);
    stop_lip_kiss_and_restore_hooks();
    for (auto& t : service_ui_targets_) {
        t.discovered = false;
        t.root_name.clear();
        t.child_name.clear();
    }
    active_service_vt498_ = 0;
    active_service_root_name_.clear();
    active_service_child_name_.clear();
    spouse_shop_self_actor_key_ = 0;
    wardrobe_auto_applied_actor_key_ = 0;
    wardrobe_reconcile_all_slots_ = false;
    wardrobe_outfits_dirty_for_ui_ = false;
    wardrobe_last_spouse_char_idx_ = kInvalidIndex16;
    wardrobe_last_spouse_actor_key_ = 0;
    wardrobe_last_spouse_name_.clear();
    for (auto& s : wardrobe_last_live_parts_) {
        s.clear();
    }
    last_wardrobe_snapshot_ms_ = 0;
    banter_scheduler_.reset();
    {
        std::lock_guard<std::mutex> lock(mind_mutex_);
        mind_engine_.save_file_if_dirty(mind_ini_path_, GetTickCount64(), true);
        mind_engine_.reset_runtime_session();
    }
    last_mind_emotion_ = SpouseEmotion::Calm;
    last_mind_spouse_char_idx_ = kInvalidIndex16;
    last_mind_decision_reason_.clear();
    last_mind_hud_push_ms_ = 0;
    last_mind_aggro_probe_ms_ = 0;
    mind_hold_back_until_ms_ = 0;
    has_seen_combat_mode_ = false;
    last_seen_combat_mode_ = SpouseCombatMode::Fight;
    logged_mind_sensors_once_ = false;
    cutscene_suppressed_ = false;
    cutscene_ended_ms_ = 0;
    last_ui_mode_ = 0xFFu;
    last_cutscene_id_ = 0;
    last_quest_dialog_idx_ = kInvalidIndex16;
    g_observed_enemy_count.store(0u, std::memory_order_relaxed);
    g_observed_enemy_count_ms.store(0u, std::memory_order_relaxed);
    native_dialog_pool_ = NativeDialogTypePool{};
    spouse_was_near_for_greeting_ = false;
    pending_summon_banter_ = false;
    pending_summon_banter_after_ms_ = 0;
    pending_kiss_banter_ = false;
    pending_kiss_banter_after_ms_ = 0;
    spouse_voice_player().stop();
    restore_npc_pronouns();
    for (auto& slot : g_server_cmd_slots) {
        slot.dispatched_ms.store(0, std::memory_order_relaxed);
        slot.ready_seq.store(0, std::memory_order_release);
    }
    server_dispatch_cooldown_ms_.clear();
    client_appended_actors_.clear();
    server_mirrored_actors_.clear();
    actor_injected_sig_.clear();
    married_char_table_sig_.clear();
    interaction_check_probed_ = false;
    last_summon_ms_ = 0;
    last_follow_toggle_ms_ = 0;
    spouse_following_ = false;
    cached_weapon_item_key_ = 0;
    cached_weapon_item_idx_ = kInvalidIndex16;
    last_equipped_actor_key_ = 0;
    last_equipped_item_idx_ = kInvalidIndex16;
    failed_auto_equip_actor_key_ = 0;
    failed_auto_equip_item_idx_ = kInvalidIndex16;
    failed_auto_mount_spouse_key_ = 0;
    failed_auto_mount_vehicle_key_ = 0;
    auto_mounted_spouse_key_ = 0;
    auto_mounted_vehicle_key_ = 0;
    last_weapon_equip_ms_ = 0;
    last_combat_sync_ms_ = 0;
    last_ride_cmd_ms_ = 0;
    spouse_mounted_vehicle_key_ = 0;
    g_last_affection_buff_ms.store(0, std::memory_order_relaxed);
}

bool SpouseJobsBridge::ensure_tick_vtable_hook(SimulationTickFn hook_fn, std::atomic<SimulationTickFn>& out_orig_fn) {
    TickObjProbe probe{};
    bool already_hooked = false;
    if (!seh_probe_tick_obj(syms_, hooked_tick_obj_, hooked_vtable_ptr_, hook_fn, probe, already_hooked)) {
        return false;
    }
    if (already_hooked) {
        return true;
    }

    auto storage = std::make_unique<uintptr_t[]>(probe.slot_count + 4 + kMaxVtableChainEntries);
    const SimulationTickFn prev_orig = out_orig_fn.load(std::memory_order_acquire);
    out_orig_fn.store(reinterpret_cast<SimulationTickFn>(probe.orig_fn_va), std::memory_order_release);

    if (!seh_copy_and_cas_vtable(probe, storage.get(), reinterpret_cast<uintptr_t>(hook_fn))) {
        out_orig_fn.store(prev_orig, std::memory_order_release);
        return false;
    }

    hooked_tick_obj_ = probe.tick_obj;
    hooked_vtable_ptr_ = storage.get() + 1;
    retired_vtables_.push_back(std::move(storage));

    nax::Logger::instance().info(
        "Installed SpouseJobs simulation tick hook on tick_obj=0x%llX (slots=%zu, chained=%d).",
        static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(hooked_tick_obj_)),
        probe.slot_count,
        probe.chained_from_other_asi ? 1 : 0);
    return true;
}

bool SpouseJobsBridge::update_world_readiness(uint64_t now_ms, bool& out_world_ready,
    bool& out_is_loading, bool& out_left_world_cleanly) noexcept {
    out_is_loading = false;
    out_left_world_cleanly = false;
    RawPlayerState ps{};
    if (!seh_read_player_state(syms_, ps) || !ps.ready) {
        out_is_loading = ps.is_loading;
        if (world_ready_since_ms_ != 0) {
            reset_world_session_state();
        }
        if (was_in_world_) {
            was_in_world_ = false;
            out_left_world_cleanly = true;
        }
        world_ready_since_ms_ = 0;
        out_world_ready = false;
        return false;
    }
    was_in_world_ = true;
    if (world_ready_since_ms_ == 0 || now_ms < world_ready_since_ms_) {
        world_ready_since_ms_ = now_ms;
    }
    out_world_ready = ((now_ms - world_ready_since_ms_) >= kPostLoadSettleMs);
    return true;
}

bool SpouseJobsBridge::build_static_catalog_once() {
    if (catalog_built_) {
        return true;
    }

    InfoMgrView ii_view{};
    InfoMgrView char_view{};
    InfoMgrView npc_view{};
    InfoMgrView store_view{};
    if (!seh_get_info_mgr_view(syms_.g_interaction_info_mgr, ii_view) ||
        !seh_get_info_mgr_view(syms_.g_char_info_mgr, char_view) ||
        !seh_get_info_mgr_view(syms_.g_npc_info_mgr, npc_view) ||
        !seh_get_info_mgr_view(syms_.g_store_info_mgr, store_view)) {
        return false;
    }

    // Require static manager counts to stay unchanged across two throttled polls so partially populated startup tables are never latched.
    if (stable_ii_count_ != ii_view.count ||
        stable_char_count_ != char_view.count ||
        stable_npc_count_ != npc_view.count ||
        stable_store_count_ != store_view.count) {
        stable_ii_count_ = ii_view.count;
        stable_char_count_ = char_view.count;
        stable_npc_count_ = npc_view.count;
        stable_store_count_ = store_view.count;
        return false;
    }

    // Resolve native job and vanilla spouse romance InteractionInfo indices by internal name so game updates never break indices.
    job_keys_ = ResolvedJobInteractions{};
    vanilla_romance_interactions_.clear();
    companion_order_interactions_.clear();
    generic_talk_interaction_idx_ = kInvalidIndex16;
    uint32_t talk_pub_cnt = 0;
    std::vector<std::string> audit_interactions;
    const uint32_t ii_limit = std::min<uint32_t>(ii_view.count, 0xFFFEu);
    for (uint32_t i = 0; i < ii_limit; ++i) {
        uint32_t ikey = 0;
        const uint8_t* nm_obj = nullptr;
        uint8_t* ip = nullptr;
        if (!seh_read_info_entry(ii_view, i, ikey, nm_obj, ip)) continue;
        uint8_t itype = 0;
        seh_read_u8(ip + 0x1Au, itype);
        const std::string nm = read_pa_str(nm_obj);
        if ((itype == 12u || itype == 3u) && ikey != 0) {
            if (talk_pub_cnt < kMaxTrackedTalkKeys) {
                g_spouse_talk_keys[talk_pub_cnt++].store(ikey, std::memory_order_relaxed);
            }
            if (itype == 12u && generic_talk_interaction_idx_ == kInvalidIndex16) {
                generic_talk_interaction_idx_ = static_cast<uint16_t>(i);
            } else if (itype == 12u && (nm == "Npc_Talk" || nm == "Speak" || nm == "Talk")) {
                generic_talk_interaction_idx_ = static_cast<uint16_t>(i);
            }
        }
        if (nm == "Npc_Shop_360") {
            job_keys_.shop_360_idx = static_cast<uint16_t>(i);
        } else if (nm == "Npc_Shop_120") {
            job_keys_.shop_120_idx = static_cast<uint16_t>(i);
        } else if (nm == "Npc_FuncNpcTalk_360") {
            job_keys_.func_talk_360_idx = static_cast<uint16_t>(i);
        } else if (nm == "Npc_Order_Follow" || nm == "Npc_Order_Follow_Defensive") {
            RomanceInteractionEntry ce{};
            ce.index = static_cast<uint16_t>(i);
            ce.key = ikey;
            ce.name = nm;
            companion_order_interactions_.push_back(std::move(ce));
        }
        if (is_vanilla_romance_interaction_name(nm) &&
            vanilla_romance_interactions_.size() < kMaxTrackedAffectionKeys) {
            RomanceInteractionEntry re{};
            re.index = static_cast<uint16_t>(i);
            re.key = ikey;
            re.name = nm;
            vanilla_romance_interactions_.push_back(std::move(re));
        }
        if (audit_interactions.size() < 60u && !nm.empty()) {
            std::string low = nm;
            for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (low.find("kiss") != std::string::npos || low.find("lip") != std::string::npos ||
                low.find("hug") != std::string::npos || low.find("spouse") != std::string::npos ||
                low.find("livingtogether") != std::string::npos || low.find("party") != std::string::npos ||
                low.find("follow") != std::string::npos || low.find("accompany") != std::string::npos ||
                low.find("mercenary") != std::string::npos) {
                audit_interactions.push_back(
                    "idx=" + std::to_string(i) + " key=" + std::to_string(ikey) + " name='" + nm + "'");
            }
        }
    }
    g_spouse_talk_key_count.store(talk_pub_cnt, std::memory_order_release);
    if (!audit_interactions.empty()) {
        nax::Logger::instance().info("Unfiltered InteractionInfo audit (%zu kiss/romance/party/follow entries):",
            audit_interactions.size());
        for (const auto& line : audit_interactions) {
            nax::Logger::instance().info("  Audit: %s", line.c_str());
        }
    }

    if (!job_keys_.has_any()) {
        if (!logged_missing_job_keys_) {
            logged_missing_job_keys_ = true;
            nax::Logger::instance().error("Failed to resolve Npc_Shop_360 / Npc_Shop_120 / Npc_FuncNpcTalk_360 from InteractionInfoManager.");
        }
        return false;
    }

    // Build StoreInfo names lookup.
    std::unordered_map<uint16_t, std::string> store_names;
    const uint32_t st_limit = std::min<uint32_t>(store_view.count, 0xFFFEu);
    store_names.reserve(st_limit);
    for (uint32_t i = 0; i < st_limit; ++i) {
        uint32_t skey = 0;
        const uint8_t* nm_obj = nullptr;
        uint8_t* sp = nullptr;
        if (seh_read_info_entry(store_view, i, skey, nm_obj, sp)) {
            store_names[static_cast<uint16_t>(i)] = read_pa_str(nm_obj);
        }
    }

    // Build NpcInfo job metadata lookup.
    struct NpcMeta {
        uint16_t store_idx = kInvalidIndex16;
        uint64_t func_mask = 0;
        std::string name;
    };
    std::unordered_map<uint16_t, NpcMeta> npc_meta;
    const uint32_t npc_limit = std::min<uint32_t>(npc_view.count, 0xFFFEu);
    npc_meta.reserve(npc_limit);
    for (uint32_t i = 0; i < npc_limit; ++i) {
        uint32_t nkey = 0;
        const uint8_t* nm_obj = nullptr;
        uint8_t* np = nullptr;
        if (!seh_read_info_entry(npc_view, i, nkey, nm_obj, np)) continue;
        NpcMeta m{};
        if (seh_read_npc_job_fields(np, m.store_idx, m.func_mask)) {
            m.name = read_pa_str(nm_obj);
            npc_meta[static_cast<uint16_t>(i)] = std::move(m);
        }
    }

    // Scan CharacterInfoManager for all marriageable NPCs carrying an NpcInfo job or store.
    catalog_.clear();
    catalog_by_char_idx_.clear();
    patched_entries_.clear();

    const uint32_t char_limit = std::min<uint32_t>(char_view.count, 0xFFFEu);
    size_t witch_count = 0;
    for (uint32_t i = 0; i < char_limit; ++i) {
        uint32_t ckey = 0;
        const uint8_t* nm_obj = nullptr;
        uint8_t* cp = nullptr;
        if (!seh_read_info_entry(char_view, i, ckey, nm_obj, cp)) continue;

        bool is_m = false;
        uint16_t npc_idx = kInvalidIndex16;
        if (!seh_read_char_job_fields(cp, is_m, npc_idx)) continue;
        if (!is_m || npc_idx == kInvalidIndex16) continue;

        const auto nit = npc_meta.find(npc_idx);
        if (nit == npc_meta.end()) continue;
        if (nit->second.store_idx == kInvalidIndex16 && nit->second.func_mask == 0) continue;

        uint16_t* orig_ptr = nullptr;
        uint32_t orig_cnt = 0;
        uint32_t orig_cap = 0;
        if (!seh_read_char_interaction_array(cp, kCharInfoInteractionsPtrOffset, orig_ptr, orig_cnt, orig_cap)) {
            continue;
        }
        uint16_t* ext_orig_ptr = nullptr;
        uint32_t ext_orig_cnt = 0;
        uint32_t ext_orig_cap = 0;
        const bool has_ext = seh_read_char_interaction_array(
            cp, kCharInfoExtInteractionsPtrOffset, ext_orig_ptr, ext_orig_cnt, ext_orig_cap);

        CharacterJobRecord rec{};
        rec.char_idx = static_cast<uint16_t>(i);
        rec.char_key = ckey;
        rec.is_marriageable = true;
        rec.npc_idx = npc_idx;
        rec.store_idx = nit->second.store_idx;
        rec.npc_func_mask = nit->second.func_mask;
        rec.char_name = read_pa_str(nm_obj);
        rec.npc_name = nit->second.name;
        if (rec.store_idx != kInvalidIndex16) {
            const auto sit = store_names.find(rec.store_idx);
            if (sit != store_names.end()) {
                rec.store_name = sit->second;
            }
        }
        rec.is_witch_store = is_witch_store_character(rec.char_name, rec.store_name);
        if (rec.is_witch_store) {
            ++witch_count;
        }

        PatchedCharTableEntry entry{};
        entry.char_idx = rec.char_idx;
        entry.char_info_ptr = cp;
        entry.base_vec.orig_ptr = orig_ptr;
        entry.base_vec.orig_count = orig_cnt;
        entry.base_vec.orig_cap = orig_cap;
        entry.has_ext_vec = has_ext;
        entry.is_job_catalog_npc = true;
        if (has_ext) {
            entry.ext_vec.orig_ptr = ext_orig_ptr;
            entry.ext_vec.orig_count = ext_orig_cnt;
            entry.ext_vec.orig_cap = ext_orig_cap;
        }
        patched_entries_.emplace(rec.char_idx, entry);

        catalog_by_char_idx_[rec.char_idx] = catalog_.size();
        catalog_.push_back(std::move(rec));
    }

    catalog_built_ = true;
    nax::Logger::instance().info(
        "Catalog built: %zu marriageable job NPCs (%zu Witch stores), %zu vanilla romance interactions. Job interactions: Npc_Shop_360=%u Npc_Shop_120=%u Npc_FuncNpcTalk_360=%u",
        catalog_.size(),
        witch_count,
        vanilla_romance_interactions_.size(),
        static_cast<unsigned>(job_keys_.shop_360_idx),
        static_cast<unsigned>(job_keys_.shop_120_idx),
        static_cast<unsigned>(job_keys_.func_talk_360_idx));
    for (const auto& re : vanilla_romance_interactions_) {
        nax::Logger::instance().info("  Vanilla romance interaction: idx=%u key=%u name='%s'",
            static_cast<unsigned>(re.index), re.key, re.name.c_str());
    }
    return true;
}

bool SpouseJobsBridge::apply_char_vec_keys(
    uint8_t* char_info_ptr,
    size_t vec_offset,
    CharInteractionVecPatch& vec,
    const uint16_t* desired_keys,
    size_t desired_count,
    bool dedup_job_family,
    bool& out_already_present) {
    out_already_present = false;
    if (!char_info_ptr || !desired_keys || desired_count == 0) {
        return false;
    }

    uint64_t sig = 14695981039346656037ull;
    for (size_t i = 0; i < desired_count; ++i) {
        sig ^= static_cast<uint64_t>(desired_keys[i]);
        sig *= 1099511628211ull;
    }
    if (vec.is_patched && vec.applied_sig == sig) {
        return true;
    }

    uint16_t orig_copy[kMaxSaneCharInteractions] = {};
    if (vec.orig_count > 0 && !seh_copy_char_interactions(vec.orig_ptr, vec.orig_count, orig_copy)) {
        return false;
    }

    std::vector<uint16_t> augmented;
    augmented.reserve(std::min<size_t>(kMaxSaneCharInteractions, vec.orig_count + desired_count));
    for (uint32_t i = 0; i < vec.orig_count && i < kMaxSaneCharInteractions; ++i) {
        augmented.push_back(orig_copy[i]);
    }
    size_t newly_added = 0;
    for (size_t i = 0; i < desired_count && augmented.size() < kMaxSaneCharInteractions; ++i) {
        const uint16_t dk = desired_keys[i];
        if (dk == kInvalidIndex16) continue;
        const bool cand_is_job = dedup_job_family && is_job_interaction_key(dk, job_keys_);
        bool exists = false;
        for (uint16_t ex : augmented) {
            if (ex == dk || (cand_is_job && is_job_interaction_key(ex, job_keys_))) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            augmented.push_back(dk);
            ++newly_added;
        }
    }
    if (newly_added == 0) {
        out_already_present = true;
        return false;
    }

    const uint32_t new_cnt = static_cast<uint32_t>(augmented.size());
    if (vec.orig_ptr != nullptr && vec.orig_cap >= new_cnt && !vec.uses_foreign_buffer) {
        if (seh_append_char_interactions_inplace(
                char_info_ptr, vec_offset, vec.orig_ptr, vec.orig_count, augmented.data(), new_cnt)) {
            vec.active_ptr = vec.orig_ptr;
            vec.active_count = new_cnt;
            vec.active_cap = vec.orig_cap;
            vec.applied_sig = sig;
            vec.is_patched = true;
            return true;
        }
        return false;
    }

    if (vec.active_ptr != nullptr && vec.active_cap >= new_cnt && vec.uses_foreign_buffer) {
        if (seh_append_char_interactions_inplace(
                char_info_ptr, vec_offset, vec.active_ptr, vec.orig_count, augmented.data(), new_cnt)) {
            vec.active_count = new_cnt;
            vec.applied_sig = sig;
            vec.is_patched = true;
            return true;
        }
        return false;
    }

    uint16_t* raw_ptr = vec.active_ptr;
    uint32_t raw_cap = vec.active_cap;
    if (!raw_ptr || raw_cap < new_cnt) {
        auto owned = std::make_unique<uint16_t[]>(augmented.size());
        std::memcpy(owned.get(), augmented.data(), augmented.size() * sizeof(uint16_t));
        raw_ptr = owned.get();
        raw_cap = new_cnt;
        retired_interaction_buffers_.push_back(std::move(owned));
    } else {
        std::memcpy(raw_ptr, augmented.data(), augmented.size() * sizeof(uint16_t));
    }

    if (seh_apply_char_interaction_array(char_info_ptr, vec_offset, raw_ptr, new_cnt, raw_cap)) {
        vec.active_ptr = raw_ptr;
        vec.active_count = new_cnt;
        vec.active_cap = raw_cap;
        vec.applied_sig = sig;
        vec.uses_foreign_buffer = true;
        vec.is_patched = true;
        return true;
    }
    return false;
}

bool SpouseJobsBridge::restore_char_vec(
    uint8_t* char_info_ptr,
    size_t vec_offset,
    CharInteractionVecPatch& vec,
    bool allow_pointer_restore) noexcept {
    if (!char_info_ptr) return false;
    if (vec.is_patched) {
        const bool ok = allow_pointer_restore
            ? seh_restore_char_interaction_array(char_info_ptr, vec_offset, vec.orig_ptr, vec.orig_count, vec.orig_cap)
            : seh_shrink_char_interaction_count_live(char_info_ptr, vec_offset, vec.orig_count);
        if (ok) {
            vec.is_patched = false;
            vec.applied_sig = 0;
            if (allow_pointer_restore) {
                vec.uses_foreign_buffer = false;
            }
            return true;
        }
        return false;
    }
    if (allow_pointer_restore && vec.uses_foreign_buffer) {
        if (seh_restore_char_interaction_array(char_info_ptr, vec_offset, vec.orig_ptr, vec.orig_count, vec.orig_cap)) {
            vec.uses_foreign_buffer = false;
            vec.applied_sig = 0;
            return true;
        }
    }
    return false;
}

bool SpouseJobsBridge::ensure_married_spouse_char_table_extras(
    uint16_t char_idx,
    const uint16_t* desired_keys,
    size_t desired_count) {
    if (char_idx == kInvalidIndex16 || !desired_keys || desired_count == 0) {
        return false;
    }
    auto it = patched_entries_.find(char_idx);
    if (it == patched_entries_.end()) {
        // Married spouse outside the 171 job NPC catalog: snapshot her CharacterInfo + 0x208/+0x218 now so disable/exit restores cleanly.
        InfoMgrView char_view{};
        if (!seh_get_info_mgr_view(syms_.g_char_info_mgr, char_view) || char_idx >= char_view.count) {
            return false;
        }
        uint32_t ckey = 0;
        const uint8_t* nm_obj = nullptr;
        uint8_t* cp = nullptr;
        if (!seh_read_info_entry(char_view, char_idx, ckey, nm_obj, cp) || !cp) {
            return false;
        }
        uint16_t* orig_ptr = nullptr;
        uint32_t orig_cnt = 0;
        uint32_t orig_cap = 0;
        if (!seh_read_char_interaction_array(cp, kCharInfoInteractionsPtrOffset, orig_ptr, orig_cnt, orig_cap)) {
            return false;
        }
        uint16_t* ext_ptr = nullptr;
        uint32_t ext_cnt = 0;
        uint32_t ext_cap = 0;
        const bool has_ext = seh_read_char_interaction_array(cp, kCharInfoExtInteractionsPtrOffset, ext_ptr, ext_cnt, ext_cap);
        PatchedCharTableEntry entry{};
        entry.char_idx = char_idx;
        entry.char_info_ptr = cp;
        entry.base_vec.orig_ptr = orig_ptr;
        entry.base_vec.orig_count = orig_cnt;
        entry.base_vec.orig_cap = orig_cap;
        entry.has_ext_vec = has_ext;
        entry.is_job_catalog_npc = false;
        if (has_ext) {
            entry.ext_vec.orig_ptr = ext_ptr;
            entry.ext_vec.orig_count = ext_cnt;
            entry.ext_vec.orig_cap = ext_cap;
        }
        it = patched_entries_.emplace(char_idx, entry).first;
    }

    auto& entry = it->second;
    bool already_base = false;
    bool already_ext = false;
    const bool base_ok = apply_char_vec_keys(
        entry.char_info_ptr, kCharInfoInteractionsPtrOffset, entry.base_vec,
        desired_keys, desired_count, true, already_base);
    bool ext_ok = false;
    if (entry.has_ext_vec) {
        ext_ok = apply_char_vec_keys(
            entry.char_info_ptr, kCharInfoExtInteractionsPtrOffset, entry.ext_vec,
            desired_keys, desired_count, true, already_ext);
    }
    return base_ok || ext_ok || already_base || already_ext;
}

namespace {

bool seh_write_u8_checked(uint8_t* ptr, uint8_t val) noexcept {
    if (!ptr || reinterpret_cast<uintptr_t>(ptr) < 0x10000u) return false;
    __try {
        *ptr = val;
        MemoryBarrier();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_u8_checked(const uint8_t* ptr, uint8_t& out_val) noexcept {
    out_val = 0;
    if (!ptr || reinterpret_cast<uintptr_t>(ptr) < 0x10000u) return false;
    __try {
        out_val = *ptr;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Safely decodes a ConditionData object's UTF-16LE name from vtable[+0xA0] ("lea rax, [rip+disp]; ret") without invoking virtual code.
bool seh_read_condition_node_name_buf(
    const ResolvedSpouseSymbols& syms,
    const uint8_t* cond_node,
    char* out_buf,
    size_t out_buf_cap) noexcept {
    if (!out_buf || out_buf_cap == 0) return false;
    out_buf[0] = '\0';
    if (!cond_node || reinterpret_cast<uintptr_t>(cond_node) < 0x10000u) return false;
    __try {
        const uintptr_t vt_addr = *reinterpret_cast<const uintptr_t*>(cond_node);
        if (!is_in_module(vt_addr, syms.module_base, syms.image_size)) return false;
        const auto* vt = reinterpret_cast<const uintptr_t*>(vt_addr);
        const uintptr_t fn_get_name = vt[0xA0 / sizeof(uintptr_t)];
        if (!is_in_range(fn_get_name, syms.code_base, syms.code_size)) return false;
        const auto* code = reinterpret_cast<const uint8_t*>(fn_get_name);
        if (code[0] != 0x48u || code[1] != 0x8Du || code[2] != 0x05u || code[7] != 0xC3u) return false;
        int32_t disp = 0;
        std::memcpy(&disp, code + 3, sizeof(disp));
        const uintptr_t str_addr = fn_get_name + 7u + static_cast<intptr_t>(disp);
        if (!is_in_module(str_addr, syms.module_base, syms.image_size)) return false;
        const auto* ws = reinterpret_cast<const uint16_t*>(str_addr);
        size_t pos = 0;
        const size_t max_chars = out_buf_cap - 1u;
        for (size_t i = 0; i < 240 && pos < max_chars && ws[i] != 0; ++i) {
            if (ws[i] >= 0x20u && ws[i] < 0x7Fu) {
                out_buf[pos++] = static_cast<char>(ws[i]);
            }
        }
        out_buf[pos] = '\0';
        return pos > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_buf[0] = '\0';
        return false;
    }
}

struct ConditionNodeProbe {
    const uint8_t* node = nullptr;
    uintptr_t vt = 0;
    uint8_t param_byte_18 = 0;
};

bool seh_probe_condition_entry_branch(
    const ResolvedSpouseSymbols& syms,
    const uint8_t* cond_entry,
    size_t branch_off,
    ConditionNodeProbe& out_probe) noexcept {
    out_probe = ConditionNodeProbe{};
    if (!cond_entry || reinterpret_cast<uintptr_t>(cond_entry) < 0x10000u) return false;
    __try {
        const auto* wrapper = *reinterpret_cast<const uint8_t* const*>(cond_entry + branch_off);
        if (!wrapper || reinterpret_cast<uintptr_t>(wrapper) < 0x10000u) return false;
        const auto* node = *reinterpret_cast<const uint8_t* const*>(wrapper);
        if (!node || reinterpret_cast<uintptr_t>(node) < 0x10000u) return false;
        const uintptr_t vt = *reinterpret_cast<const uintptr_t*>(node);
        if (!is_in_module(vt, syms.module_base, syms.image_size)) return false;
        out_probe.node = node;
        out_probe.vt = vt;
        out_probe.param_byte_18 = node[0x18];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_probe = ConditionNodeProbe{};
        return false;
    }
}

bool seh_read_interaction_info_conds(
    const uint8_t* inter_info,
    uint8_t**& out_ptrs,
    uint32_t& out_cnt) noexcept {
    out_ptrs = nullptr;
    out_cnt = 0;
    if (!inter_info || reinterpret_cast<uintptr_t>(inter_info) < 0x10000u) return false;
    __try {
        out_ptrs = *reinterpret_cast<uint8_t***>(const_cast<uint8_t*>(inter_info + kInteractionInfoCondsPtrOffset));
        out_cnt = *reinterpret_cast<const uint32_t*>(inter_info + kInteractionInfoCondsCountOffset);
        return out_ptrs != nullptr && out_cnt > 0 && out_cnt <= 64u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_ptrs = nullptr;
        out_cnt = 0;
        return false;
    }
}

uint8_t* seh_read_ptr_elem(uint8_t* const* arr, uint32_t idx) noexcept {
    if (!arr || reinterpret_cast<uintptr_t>(arr) < 0x10000u) return nullptr;
    __try {
        return arr[idx];
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool seh_read_char_interact_entries_vec(
    const uint8_t* char_info,
    uint8_t**& out_entries,
    uint32_t& out_cnt) noexcept {
    out_entries = nullptr;
    out_cnt = 0;
    if (!char_info || reinterpret_cast<uintptr_t>(char_info) < 0x10000u) return false;
    __try {
        const auto* vec = *reinterpret_cast<const uint8_t* const*>(char_info + kCharInfoInteractEntriesPtrOffset);
        if (!vec || reinterpret_cast<uintptr_t>(vec) < 0x10000u) return false;
        out_entries = *reinterpret_cast<uint8_t***>(const_cast<uint8_t*>(vec));
        out_cnt = *reinterpret_cast<const uint32_t*>(vec + 8u);
        return out_entries != nullptr && out_cnt > 0 && out_cnt <= kMaxSaneCharInteractions;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_entries = nullptr;
        out_cnt = 0;
        return false;
    }
}

bool seh_read_char_interact_entry_header(
    uint8_t* const* entries_ptr,
    uint32_t idx,
    uint16_t& out_inter_idx,
    uint8_t*& out_conds_arr,
    uint32_t& out_conds_cnt) noexcept {
    out_inter_idx = kInvalidIndex16;
    out_conds_arr = nullptr;
    out_conds_cnt = 0;
    if (!entries_ptr || reinterpret_cast<uintptr_t>(entries_ptr) < 0x10000u) return false;
    __try {
        uint8_t* ie = entries_ptr[idx];
        if (!ie || reinterpret_cast<uintptr_t>(ie) < 0x10000u) return false;
        out_inter_idx = *reinterpret_cast<const uint16_t*>(ie);
        out_conds_arr = *reinterpret_cast<uint8_t**>(ie + kCharInteractEntryCondsPtrOffset);
        out_conds_cnt = *reinterpret_cast<const uint32_t*>(ie + kCharInteractEntryCondsCountOffset);
        return out_inter_idx != kInvalidIndex16 && out_conds_cnt <= 64u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_inter_idx = kInvalidIndex16;
        out_conds_arr = nullptr;
        out_conds_cnt = 0;
        return false;
    }
}

// Inspects a 0x20-byte ConditionEntry (used in InteractionInfo + 0xA0 and CharacterInfo + 0x2E0 [entry + 0x50])
// to check whether either branch (+0x00 or +0x08) is ConditionData_CheckMaritalState requiring a non-married state
// (node[0x18] != 2) or ConditionData_HasLivingTogether (when include_has_lt is true).
bool is_marital_blocking_condition_entry(
    const ResolvedSpouseSymbols& syms,
    const uint8_t* cond_entry,
    bool include_has_lt,
    std::string& out_desc) {
    out_desc.clear();
    for (size_t off : {size_t{0x00}, size_t{0x08}}) {
        ConditionNodeProbe pr{};
        if (!seh_probe_condition_entry_branch(syms, cond_entry, off, pr)) continue;

        if (syms.vt_check_marital_state != 0 && pr.vt == syms.vt_check_marital_state) {
            if (pr.param_byte_18 != kMaritalStateMarried) {
                out_desc = "CheckMaritalState(expected=" + std::to_string(static_cast<unsigned>(pr.param_byte_18)) + ")";
                return true;
            }
            continue;
        }
        if (include_has_lt && syms.vt_has_living_together != 0 && pr.vt == syms.vt_has_living_together) {
            out_desc = "HasLivingTogether";
            return true;
        }
        char name_buf[192] = {};
        if (seh_read_condition_node_name_buf(syms, pr.node, name_buf, sizeof(name_buf))) {
            const std::string nm(name_buf);
            if (nm.find("CheckMaritalState") != std::string::npos) {
                if (pr.param_byte_18 != kMaritalStateMarried) {
                    out_desc = nm + "(expected=" + std::to_string(static_cast<unsigned>(pr.param_byte_18)) + ")";
                    return true;
                }
            } else if (include_has_lt && nm.find("HasLivingTogether") != std::string::npos) {
                out_desc = nm;
                return true;
            }
        }
    }
    return false;
}

std::string describe_condition_entry(const ResolvedSpouseSymbols& syms, const uint8_t* cond_entry) {
    std::string out;
    for (size_t off : {size_t{0x00}, size_t{0x08}}) {
        ConditionNodeProbe pr{};
        if (!seh_probe_condition_entry_branch(syms, cond_entry, off, pr)) continue;
        char name_buf[192] = {};
        std::string part;
        if (seh_read_condition_node_name_buf(syms, pr.node, name_buf, sizeof(name_buf))) {
            part = name_buf;
        } else {
            char hex_buf[32] = {};
            std::snprintf(hex_buf, sizeof(hex_buf), "vt+0x%llX",
                static_cast<unsigned long long>(pr.vt - syms.module_base));
            part = hex_buf;
        }
        if (!out.empty()) out += " | ";
        uint32_t arg18 = 0;
        if (seh_read_u32_val(pr.node + 0x18u, arg18) && arg18 != 0) {
            char arg_buf[32] = {};
            std::snprintf(arg_buf, sizeof(arg_buf), "%s[0x%X]", (off == 0x00u ? "S:" : "T:"), arg18);
            part += " ";
            part += arg_buf;
        }
        out += part;
    }
    return out.empty() ? "<unknown>" : out;
}

bool is_romance_or_marriage_interaction_name(const std::string& name) noexcept {
    if (name.empty()) return false;
    std::string lower = name;
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    static constexpr const char* kSkipTokens[] = {
        "hug", "kiss", "wedding", "marry", "marriage", "divorce", "propose",
        "confess", "sleep", "bed", "romance", "dating", "breakup", "livingtogether"
    };
    for (const char* tok : kSkipTokens) {
        if (lower.find(tok) != std::string::npos) return true;
    }
    return false;
}

bool is_shop_or_workshop_interaction_name(const std::string& name) noexcept {
    if (name.empty()) return false;
    std::string lower = name;
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    static constexpr const char* kShopTokens[] = {
        "shop", "store", "workshop", "witch", "craft", "trade", "merchant", "blacksmith", "stable", "funcnpctalk"
    };
    for (const char* tok : kShopTokens) {
        if (lower.find(tok) != std::string::npos) return true;
    }
    return false;
}

} // namespace

bool SpouseJobsBridge::record_and_bypass_condition(uint8_t* cond_entry_ptr) {
    if (!cond_entry_ptr || reinterpret_cast<uintptr_t>(cond_entry_ptr) < 0x10000u) return false;
    uint8_t* flag_ptr = cond_entry_ptr + kConditionEntryBypassOffset;
    auto it = patched_conditions_by_ptr_.find(flag_ptr);
    if (it != patched_conditions_by_ptr_.end()) {
        auto& rec = patched_conditions_[it->second];
        if (!rec.is_patched && seh_write_u8_checked(flag_ptr, 1u)) {
            rec.is_patched = true;
            return true;
        }
        return false;
    }
    uint8_t orig = 0;
    if (!seh_read_u8_checked(flag_ptr, orig)) return false;
    if (orig != 0u) return false; // Already bypassed by engine.
    if (!seh_write_u8_checked(flag_ptr, 1u)) return false;
    PatchedConditionEntry pce{};
    pce.bypass_flag_ptr = flag_ptr;
    pce.orig_val = orig;
    pce.is_patched = true;
    patched_conditions_by_ptr_[flag_ptr] = patched_conditions_.size();
    patched_conditions_.push_back(pce);
    return true;
}

void SpouseJobsBridge::restore_all_marital_conditions() noexcept {
    size_t restored = 0;
    for (auto& rec : patched_conditions_) {
        if (rec.is_patched && seh_write_u8_checked(rec.bypass_flag_ptr, rec.orig_val)) {
            rec.is_patched = false;
            ++restored;
        }
    }
    if (restored > 0) {
        nax::Logger::instance().info("Restored %zu neutralized marital interaction condition(s).", restored);
    }
}

void SpouseJobsBridge::reconcile_marital_shop_conditions(const SpouseJobsConfig& cfg) {
    if (!cfg.enabled) {
        restore_all_marital_conditions();
        return;
    }
    if (!syms_.g_interaction_info_mgr) return;

    InfoMgrView ii_view{};
    if (!seh_get_info_mgr_view(syms_.g_interaction_info_mgr, ii_view)) return;

    size_t global_bypassed = 0;
    size_t char_bypassed = 0;

    // 1. Inspect global InteractionInfo + 0xA0 condition arrays for shop/workshop/job interactions.
    const uint32_t ii_limit = std::min<uint32_t>(ii_view.count, 0xFFFEu);
    for (uint32_t idx = 0; idx < ii_limit; ++idx) {
        uint32_t ikey = 0;
        const uint8_t* nm_obj = nullptr;
        uint8_t* ip = nullptr;
        if (!seh_read_info_entry(ii_view, idx, ikey, nm_obj, ip) || !ip) continue;
        const bool is_core_job = (idx == job_keys_.shop_360_idx || idx == job_keys_.shop_120_idx || idx == job_keys_.func_talk_360_idx);
        const std::string iname = read_pa_str(nm_obj);
        if (!is_core_job && !is_shop_or_workshop_interaction_name(iname)) continue;
        if (is_romance_or_marriage_interaction_name(iname)) continue;

        uint8_t** cond_ptrs = nullptr;
        uint32_t cond_cnt = 0;
        if (!seh_read_interaction_info_conds(ip, cond_ptrs, cond_cnt)) continue;
        for (uint32_t c = 0; c < cond_cnt; ++c) {
            uint8_t* ce = seh_read_ptr_elem(cond_ptrs, c);
            if (!ce) continue;
            std::string desc;
            if (is_marital_blocking_condition_entry(syms_, ce, is_core_job, desc)) {
                if (record_and_bypass_condition(ce)) {
                    ++global_bypassed;
                    nax::Logger::instance().info(
                        "MaritalConditionGuard: bypassed global condition #%u (%s) on InteractionInfo[%u] '%s'.",
                        c, desc.c_str(), idx, iname.c_str());
                }
            }
        }
    }

    // 2. Inspect per-character CharacterInfo + 0x2E0 condition arrays ([entry + 0x50], stride 0x20) on preserved job NPCs.
    for (const auto& rec : catalog_) {
        if (!should_preserve_character_job(rec, cfg)) continue;
        const auto pit = patched_entries_.find(rec.char_idx);
        if (pit == patched_entries_.end() || !pit->second.char_info_ptr) continue;
        uint8_t* cp = pit->second.char_info_ptr;

        uint8_t** entries_ptr = nullptr;
        uint32_t entries_cnt = 0;
        if (!seh_read_char_interact_entries_vec(cp, entries_ptr, entries_cnt)) continue;

        for (uint32_t e = 0; e < entries_cnt; ++e) {
            uint16_t inter_idx = kInvalidIndex16;
            uint8_t* conds_arr = nullptr;
            uint32_t conds_cnt = 0;
            if (!seh_read_char_interact_entry_header(entries_ptr, e, inter_idx, conds_arr, conds_cnt)) continue;
            if (!conds_arr || conds_cnt == 0) continue;

            std::string iname;
            uint32_t ikey = 0;
            const uint8_t* inm = nullptr;
            uint8_t* iptr = nullptr;
            if (inter_idx < ii_view.count && seh_read_info_entry(ii_view, inter_idx, ikey, inm, iptr)) {
                iname = read_pa_str(inm);
            }
            if (is_romance_or_marriage_interaction_name(iname)) continue;
            const bool is_shop = (inter_idx == job_keys_.shop_360_idx || inter_idx == job_keys_.shop_120_idx ||
                                  is_shop_or_workshop_interaction_name(iname));

            for (uint32_t c = 0; c < conds_cnt; ++c) {
                uint8_t* ce = conds_arr + static_cast<size_t>(c) * kConditionEntryStride;
                std::string desc;
                if (is_marital_blocking_condition_entry(syms_, ce, is_shop, desc)) {
                    if (record_and_bypass_condition(ce)) {
                        ++char_bypassed;
                        nax::Logger::instance().info(
                            "MaritalConditionGuard: bypassed per-character condition #%u (%s) on '%s' (charIdx=%u) for interaction[%u] '%s'.",
                            c, desc.c_str(), rec.char_name.c_str(), static_cast<unsigned>(rec.char_idx),
                            static_cast<unsigned>(inter_idx), iname.c_str());
                    }
                }
            }
        }
    }

    if (global_bypassed > 0 || char_bypassed > 0) {
        nax::Logger::instance().info(
            "MaritalConditionGuard: neutralized %zu global and %zu per-character marriage-blocking shop/job condition(s).",
            global_bypassed, char_bypassed);
    }
}

bool SpouseJobsBridge::reconcile_character_tables(const SpouseJobsConfig& cfg, bool allow_pointer_restore, ReconcileSummary& out_summary) {
    out_summary = ReconcileSummary{};
    if (!build_static_catalog_once()) {
        return false;
    }

    out_summary.total_marriageable_job_npcs = catalog_.size();
    size_t ext_patched_count = 0;
    for (const auto& rec : catalog_) {
        if (rec.is_witch_store) {
            ++out_summary.witch_store_npcs;
        }
        auto it = patched_entries_.find(rec.char_idx);
        if (it == patched_entries_.end()) continue;
        auto& entry = it->second;

        const bool want_patch = should_preserve_character_job(rec, cfg);
        if (!want_patch) {
            const bool r_base = restore_char_vec(entry.char_info_ptr, kCharInfoInteractionsPtrOffset, entry.base_vec, allow_pointer_restore);
            const bool r_ext = entry.has_ext_vec
                ? restore_char_vec(entry.char_info_ptr, kCharInfoExtInteractionsPtrOffset, entry.ext_vec, allow_pointer_restore)
                : false;
            if (r_base || r_ext) {
                entry.injected_key = kInvalidIndex16;
                ++out_summary.restored_count;
            }
            continue;
        }

        const uint16_t job_key = select_job_interaction_key(rec, job_keys_);
        if (job_key == kInvalidIndex16) {
            continue;
        }

        // Preserve any extra married-spouse keys if this char_idx is currently augmented as the active married spouse.
        if (married_char_table_sig_.count(rec.char_idx) != 0 && entry.base_vec.is_patched) {
            ++out_summary.patched_count;
            if (entry.ext_vec.is_patched) ++ext_patched_count;
            continue;
        }

        bool already_base = false;
        bool already_ext = false;
        const bool ok_base = apply_char_vec_keys(
            entry.char_info_ptr, kCharInfoInteractionsPtrOffset, entry.base_vec,
            &job_key, 1u, true, already_base);
        bool ok_ext = false;
        if (entry.has_ext_vec) {
            ok_ext = apply_char_vec_keys(
                entry.char_info_ptr, kCharInfoExtInteractionsPtrOffset, entry.ext_vec,
                &job_key, 1u, true, already_ext);
        }
        if (ok_ext) {
            ++ext_patched_count;
        }
        if (ok_base || ok_ext) {
            entry.injected_key = job_key;
            ++out_summary.patched_count;
        } else if (already_base && (!entry.has_ext_vec || already_ext)) {
            ++out_summary.already_had_job_count;
        } else {
            ++out_summary.skipped_capacity_count;
        }
    }

    // If mod is disabled, also restore any non-catalog married spouse CharacterInfo entries we augmented live.
    if (!cfg.enabled) {
        for (auto& kv : patched_entries_) {
            auto& entry = kv.second;
            if (!entry.is_job_catalog_npc) {
                restore_char_vec(entry.char_info_ptr, kCharInfoInteractionsPtrOffset, entry.base_vec, allow_pointer_restore);
                if (entry.has_ext_vec) {
                    restore_char_vec(entry.char_info_ptr, kCharInfoExtInteractionsPtrOffset, entry.ext_vec, allow_pointer_restore);
                }
            }
        }
        married_char_table_sig_.clear();
    }

    nax::Logger::instance().info(
        "Reconciled CharacterInfo fallback interactions (Enabled=%d Witches=%d AllJobs=%d quiesced=%d): patched=%zu (ext218=%zu) alreadyHadJob=%zu skippedCap=%zu restored=%zu total=%zu",
        cfg.enabled ? 1 : 0,
        cfg.preserve_witches ? 1 : 0,
        cfg.preserve_all_job_npcs ? 1 : 0,
        allow_pointer_restore ? 1 : 0,
        out_summary.patched_count,
        ext_patched_count,
        out_summary.already_had_job_count,
        out_summary.skipped_capacity_count,
        out_summary.restored_count,
        out_summary.total_marriageable_job_npcs);
    reconcile_marital_shop_conditions(cfg);
    reconcile_radial_kiss_interaction(cfg, allow_pointer_restore);
    reconcile_vehicle_seats(cfg, allow_pointer_restore);
    return true;
}

namespace {

struct alignas(8) KissLocalStringObj {
    uintptr_t* vtable = nullptr;
    uint8_t payload[24]{}; // preserves +0x08..+0x1F fields cloned from the original LocalString
};

void* __fastcall nax_kiss_label_dtor(void* self, uint32_t /*flags*/) noexcept {
    return self; // Static object; never heap-freed.
}

const char* __fastcall nax_kiss_label_get_text(void* /*self*/) noexcept {
    return "Kiss";
}

uintptr_t g_kiss_label_vtable[3]{}; // [0]=RTTI COL, [1]=dtor, [2]=getText
KissLocalStringObj g_kiss_label_obj30{};
KissLocalStringObj g_kiss_label_obj70{};
bool g_kiss_label_vt_ready = false;

bool seh_read_local_string_text(const ResolvedSpouseSymbols& syms, void* loc, char* out_buf, size_t out_cap) noexcept {
    if (!out_buf || out_cap == 0) return false;
    out_buf[0] = '\0';
    if (!loc || reinterpret_cast<uintptr_t>(loc) < 0x10000u) return false;
    __try {
        const auto* vt = *reinterpret_cast<const uintptr_t* const*>(loc);
        if (!vt || reinterpret_cast<uintptr_t>(vt) < 0x10000u) return false;
        const uintptr_t fn_va = vt[1];
        if (!is_in_range(fn_va, syms.code_base, syms.code_size)) return false;
        using FnLocGet = const char*(__fastcall*)(void*);
        const char* txt = reinterpret_cast<FnLocGet>(fn_va)(loc);
        if (!txt || reinterpret_cast<uintptr_t>(txt) < 0x10000u) return false;
        size_t i = 0;
        for (; i + 1 < out_cap && txt[i] != '\0'; ++i) {
            out_buf[i] = txt[i];
        }
        out_buf[i] = '\0';
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_buf[0] = '\0';
        return false;
    }
}

bool seh_prepare_kiss_local_string(void* orig_loc, KissLocalStringObj& dst_obj) noexcept {
    if (!orig_loc || reinterpret_cast<uintptr_t>(orig_loc) < 0x10000u) return false;
    __try {
        const auto* orig_vt = *reinterpret_cast<const uintptr_t* const*>(orig_loc);
        if (!orig_vt || reinterpret_cast<uintptr_t>(orig_vt) < 0x10000u) return false;
        if (!g_kiss_label_vt_ready) {
            g_kiss_label_vtable[0] = orig_vt[-1];
            g_kiss_label_vtable[1] = reinterpret_cast<uintptr_t>(&nax_kiss_label_dtor);
            g_kiss_label_vtable[2] = reinterpret_cast<uintptr_t>(&nax_kiss_label_get_text);
            g_kiss_label_vt_ready = true;
        }
        std::memcpy(dst_obj.payload, reinterpret_cast<const uint8_t*>(orig_loc) + 8u, sizeof(dst_obj.payload));
        dst_obj.vtable = &g_kiss_label_vtable[1];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_write_ptr_field(uint8_t* obj, size_t off, void* val) noexcept {
    if (!obj || reinterpret_cast<uintptr_t>(obj) < 0x10000u) return false;
    __try {
        InterlockedExchangePointer(reinterpret_cast<PVOID*>(obj + off), val);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_ptr_field(const uint8_t* obj, size_t off, void*& out_val) noexcept {
    out_val = nullptr;
    if (!obj || reinterpret_cast<uintptr_t>(obj) < 0x10000u) return false;
    __try {
        out_val = *reinterpret_cast<void* const*>(obj + off);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_val = nullptr;
        return false;
    }
}

} // namespace

void SpouseJobsBridge::restore_radial_kiss_label() noexcept {
    if (!radial_kiss_label_patched_ || !radial_kiss_info_ptr_) {
        return;
    }
    if (radial_kiss_orig_loc30_) {
        seh_write_ptr_field(radial_kiss_info_ptr_, 0x30u, radial_kiss_orig_loc30_);
    }
    if (radial_kiss_orig_loc70_) {
        seh_write_ptr_field(radial_kiss_info_ptr_, 0x70u, radial_kiss_orig_loc70_);
    }
    radial_kiss_label_patched_ = false;
}

void SpouseJobsBridge::restore_radial_kiss_group_quiesced() noexcept {
    restore_radial_kiss_label();
    if (radial_kiss_group_initialized_ && radial_kiss_group_ptr_) {
        if (restore_char_vec(radial_kiss_group_ptr_, 0xE8u, radial_kiss_group_vec_, true)) {
            nax::Logger::instance().info(
                "Quiesced world exit: restored InteractionGroup (+0xE8) radial sub-interaction array to original engine pointer.");
        }
    }
}

void SpouseJobsBridge::reconcile_radial_kiss_interaction(const SpouseJobsConfig& cfg, bool allow_pointer_restore) {
    if (!syms_.g_interaction_info_mgr) {
        return;
    }
    InfoMgrView ii_view{};
    if (!seh_get_info_mgr_view(syms_.g_interaction_info_mgr, ii_view)) {
        return;
    }

    const bool want_radial_kiss = cfg.enabled && cfg.enable_romance_interactions && cfg.enable_real_lip_kiss;

    // Resolve InteractionGroup (radial spouse menu container, verified idx=14) and CheekKiss (verified idx=27).
    uint16_t group_idx = kInvalidIndex16;
    uint8_t* group_ptr = nullptr;
    uint16_t kiss_idx = kInvalidIndex16;
    uint8_t* kiss_ptr = nullptr;
    const uint32_t ii_limit = std::min<uint32_t>(ii_view.count, 0xFFFEu);
    for (uint32_t i = 0; i < ii_limit; ++i) {
        uint32_t ikey = 0;
        const uint8_t* nm_obj = nullptr;
        uint8_t* ip = nullptr;
        if (!seh_read_info_entry(ii_view, i, ikey, nm_obj, ip) || !ip) continue;
        const std::string iname = read_pa_str(nm_obj);
        if (group_idx == kInvalidIndex16 && iname == "InteractionGroup") {
            uint16_t* sarr = nullptr;
            uint32_t scnt = 0, scap = 0;
            if (seh_read_char_interaction_array(ip, 0xE8u, sarr, scnt, scap) && scnt > 0) {
                group_idx = static_cast<uint16_t>(i);
                group_ptr = ip;
            }
        } else if (kiss_idx == kInvalidIndex16) {
            std::string low = iname;
            for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (low == "cheekkiss") {
                kiss_idx = static_cast<uint16_t>(i);
                kiss_ptr = ip;
            }
        }
        if (group_idx != kInvalidIndex16 && kiss_idx != kInvalidIndex16) {
            break;
        }
    }

    if (group_ptr && !radial_kiss_group_initialized_) {
        uint16_t* sarr = nullptr;
        uint32_t scnt = 0, scap = 0;
        if (seh_read_char_interaction_array(group_ptr, 0xE8u, sarr, scnt, scap)) {
            radial_kiss_group_ptr_ = group_ptr;
            radial_kiss_group_vec_.orig_ptr = sarr;
            radial_kiss_group_vec_.orig_count = scnt;
            radial_kiss_group_vec_.orig_cap = scap;
            radial_kiss_group_initialized_ = true;
        }
    }

    if (!want_radial_kiss) {
        restore_radial_kiss_label();
        if (radial_kiss_group_initialized_ && radial_kiss_group_ptr_) {
            restore_char_vec(radial_kiss_group_ptr_, 0xE8u, radial_kiss_group_vec_, allow_pointer_restore);
        }
        return;
    }

    // 1. Add CheekKiss into InteractionGroup (+0xE8) so Kiss appears directly on the married spouse radial menu.
    if (radial_kiss_group_initialized_ && radial_kiss_group_ptr_ && kiss_idx != kInvalidIndex16) {
        bool already = false;
        const uint16_t desired[1] = {kiss_idx};
        if (apply_char_vec_keys(radial_kiss_group_ptr_, 0xE8u, radial_kiss_group_vec_, desired, 1u, true, already) && !already) {
            nax::Logger::instance().info(
                "RadialKiss: added CheekKiss (idx=%u) into InteractionGroup (idx=%u, +0xE8) spouse radial menu.",
                static_cast<unsigned>(kiss_idx), static_cast<unsigned>(group_idx));
        }
    }

    // 1b. Relabel ONLY CheekKiss's own LocalString display text (+0x30 _interactionName and +0x70
    // _interactionNameWithOutPostFix, which vanilla labels "Greet") to "Kiss" without affecting any other
    // "Greet" interaction in the game.
    if (kiss_ptr && kiss_idx != kInvalidIndex16) {
        if (!cfg.relabel_cheek_kiss_prompt) {
            restore_radial_kiss_label();
        } else if (!radial_kiss_label_patched_) {
            void* loc30 = nullptr;
            void* loc70 = nullptr;
            seh_read_ptr_field(kiss_ptr, 0x30u, loc30);
            seh_read_ptr_field(kiss_ptr, 0x70u, loc70);
            char txt30[96]{};
            char txt70[96]{};
            if (loc30 && loc30 != &g_kiss_label_obj30) {
                seh_read_local_string_text(syms_, loc30, txt30, sizeof(txt30));
            }
            if (loc70 && loc70 != &g_kiss_label_obj70) {
                seh_read_local_string_text(syms_, loc70, txt70, sizeof(txt70));
            }
            radial_kiss_info_ptr_ = kiss_ptr;
            if (loc30 && loc30 != &g_kiss_label_obj30 && seh_prepare_kiss_local_string(loc30, g_kiss_label_obj30)) {
                radial_kiss_orig_loc30_ = loc30;
                seh_write_ptr_field(kiss_ptr, 0x30u, &g_kiss_label_obj30);
                radial_kiss_label_patched_ = true;
            }
            if (loc70 && loc70 != &g_kiss_label_obj70 && seh_prepare_kiss_local_string(loc70, g_kiss_label_obj70)) {
                radial_kiss_orig_loc70_ = loc70;
                seh_write_ptr_field(kiss_ptr, 0x70u, &g_kiss_label_obj70);
                radial_kiss_label_patched_ = true;
            }
            if (radial_kiss_label_patched_) {
                nax::Logger::instance().info(
                    "RadialKiss: relabeled CheekKiss (idx=%u) display text from '%s' / '%s' -> 'Kiss'.",
                    static_cast<unsigned>(kiss_idx), txt30, txt70);
            }
        }
    }

    // 2. Bypass ONLY CheckBuffTag condition(s) on CheekKiss (never bypassing CheckMaritalState / HasLivingTogether,
    // so Kiss remains exclusively available on confirmed married spouses and never appears on unmarried NPCs).
    if (kiss_ptr && kiss_idx != kInvalidIndex16) {
        uint8_t** cond_ptrs = nullptr;
        uint32_t cond_cnt = 0;
        if (seh_read_interaction_info_conds(kiss_ptr, cond_ptrs, cond_cnt)) {
            size_t bypassed = 0;
            for (uint32_t c = 0; c < cond_cnt; ++c) {
                uint8_t* ce = seh_read_ptr_elem(cond_ptrs, c);
                if (!ce) continue;
                const std::string desc = describe_condition_entry(syms_, ce);
                if (!logged_cheekkiss_conds_) {
                    nax::Logger::instance().info(
                        "RadialKiss: CheekKiss (idx=%u) cond[%u] = '%s'",
                        static_cast<unsigned>(kiss_idx), c, desc.c_str());
                }
                std::string low = desc;
                for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                const bool is_buff_tag = (low.find("checkbufftag") != std::string::npos || low.find("bufftag") != std::string::npos);
                const bool is_marital = (low.find("marital") != std::string::npos ||
                                         low.find("livingtogether") != std::string::npos ||
                                         low.find("spouse") != std::string::npos ||
                                         low.find("wedding") != std::string::npos ||
                                         low.find("marriage") != std::string::npos);
                if (is_buff_tag && !is_marital) {
                    if (record_and_bypass_condition(ce)) {
                        ++bypassed;
                        nax::Logger::instance().info(
                            "RadialKiss: bypassed CheckBuffTag cond #%u (%s) on CheekKiss (idx=%u) so Kiss shows in spouse radial menu.",
                            c, desc.c_str(), static_cast<unsigned>(kiss_idx));
                    }
                }
            }
            logged_cheekkiss_conds_ = true;
            (void)bypassed;
        }
    }
}

namespace {

bool seh_read_vehicle_seat_array(const uint8_t* vinfo, uint8_t*& out_ptr, uint32_t& out_count, uint32_t& out_cap) noexcept {
    out_ptr = nullptr;
    out_count = 0;
    out_cap = 0;
    __try {
        if (!vinfo) return false;
        out_ptr = *reinterpret_cast<uint8_t* const*>(vinfo + kVehicleInfoSeatsPtrOffset);
        out_count = *reinterpret_cast<const uint32_t*>(vinfo + kVehicleInfoSeatsCountOffset);
        out_cap = *reinterpret_cast<const uint32_t*>(vinfo + kVehicleInfoSeatsCapOffset);
        if (out_count > kMaxSaneVehicleSeats || out_cap > 64u || (out_count > 0 && !out_ptr)) {
            return false;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_apply_vehicle_seat_array(uint8_t* vinfo, uint8_t* new_ptr, uint32_t new_count, uint32_t new_cap) noexcept {
    __try {
        if (!vinfo || !new_ptr || new_count == 0 || new_cap < new_count) return false;
        *reinterpret_cast<uint8_t**>(vinfo + kVehicleInfoSeatsPtrOffset) = new_ptr;
        *reinterpret_cast<uint32_t*>(vinfo + kVehicleInfoSeatsCapOffset) = new_cap;
        MemoryBarrier();
        *reinterpret_cast<uint32_t*>(vinfo + kVehicleInfoSeatsCountOffset) = new_count;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_set_vehicle_seat_count_inplace(uint8_t* vinfo, uint32_t new_count) noexcept {
    __try {
        if (!vinfo) return false;
        MemoryBarrier();
        *reinterpret_cast<uint32_t*>(vinfo + kVehicleInfoSeatsCountOffset) = new_count;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_restore_vehicle_seat_array(uint8_t* vinfo, uint8_t* orig_ptr, uint32_t orig_count, uint32_t orig_cap) noexcept {
    __try {
        if (!vinfo) return false;
        *reinterpret_cast<uint32_t*>(vinfo + kVehicleInfoSeatsCountOffset) = orig_count;
        MemoryBarrier();
        *reinterpret_cast<uint8_t**>(vinfo + kVehicleInfoSeatsPtrOffset) = orig_ptr;
        *reinterpret_cast<uint32_t*>(vinfo + kVehicleInfoSeatsCapOffset) = orig_cap;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_copy_vehicle_seat_bytes(const uint8_t* src_ptr, uint8_t* dst_buf) noexcept {
    __try {
        if (!src_ptr || !dst_buf) return false;
        std::memcpy(dst_buf, src_ptr, kVehicleSeatStride);
        std::memcpy(dst_buf + kVehicleSeatStride, src_ptr, kVehicleSeatStride);
        // Set physical seat_index = 1 on cloned step/seat 1 (verified at 0x02443428).
        dst_buf[kVehicleSeatStride + 0x98] = 1u;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint32_t seh_read_skill_effect_count(const uint8_t* skill_info) noexcept {
    if (!skill_info) return 0;
    __try {
        return *reinterpret_cast<const uint32_t*>(skill_info + 0xA8);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

const uint8_t* seh_read_misc_comp_ptr(const void* self_comps) noexcept {
    __try {
        if (!self_comps) return nullptr;
        return *reinterpret_cast<const uint8_t* const*>(reinterpret_cast<const uint8_t*>(self_comps) + 0x168);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool seh_read_actor_riding_vehicle(const uint8_t* actor, uint32_t& out_veh_key) noexcept {
    out_veh_key = 0;
    __try {
        if (!actor) return false;
        const auto* comps = *reinterpret_cast<const uint8_t* const*>(actor + 0x68);
        const auto* ride_comp = comps ? *reinterpret_cast<const uint8_t* const*>(comps + 0x48) : nullptr;
        const auto* active_info = ride_comp ? *reinterpret_cast<const uint8_t* const*>(ride_comp + 0x18) : nullptr;
        if (active_info) {
            out_veh_key = *reinterpret_cast<const uint32_t*>(active_info + 0x10);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_veh_key = 0;
        return false;
    }
}

bool seh_read_vehicle_actor_keys(const uint8_t* vehicle_actor, uint16_t& out_direct_idx, uint32_t& out_char_key) noexcept {
    out_direct_idx = kInvalidIndex16;
    out_char_key = 0;
    __try {
        if (!vehicle_actor) return false;
        const auto* comps = *reinterpret_cast<const uint8_t* const*>(vehicle_actor + 0x68);
        const auto* comp98 = comps ? *reinterpret_cast<const uint8_t* const*>(comps + 0x98) : nullptr;
        if (comp98) {
            const uint16_t idx = *reinterpret_cast<const uint16_t*>(comp98 + 0x50);
            if (idx != kInvalidIndex16) {
                out_direct_idx = idx;
            }
        }
        const auto* cinfo = *reinterpret_cast<const uint8_t* const*>(vehicle_actor + 0x88);
        if (cinfo) {
            out_char_key = *reinterpret_cast<const uint32_t*>(cinfo + 0x00);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_direct_idx = kInvalidIndex16;
        out_char_key = 0;
        return false;
    }
}

const uint8_t* seh_find_client_actor_by_key(uint8_t* const* actors, uint32_t actor_cnt, uint32_t actor_key) noexcept {
    if (!actors || actor_key == 0) return nullptr;
    __try {
        for (uint32_t i = 0; i < actor_cnt; ++i) {
            const uint8_t* actor = actors[i];
            if (!actor) continue;
            if (*reinterpret_cast<const uint32_t*>(actor + 0x60) == actor_key) {
                return actor;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return nullptr;
}

bool seh_read_client_actor_char_idx(const uint8_t* actor, uint16_t& out_char_idx) noexcept {
    out_char_idx = kInvalidIndex16;
    if (!actor) return false;
    __try {
        const auto* comps = *reinterpret_cast<const uint8_t* const*>(actor + 0x68);
        if (!comps || reinterpret_cast<uintptr_t>(comps) < 0x10000u) return false;
        const auto* status = *reinterpret_cast<const uint8_t* const*>(comps + 0x20);
        if (!status || reinterpret_cast<uintptr_t>(status) < 0x10000u) return false;
        out_char_idx = *reinterpret_cast<const uint16_t*>(status + 0x30);
        return out_char_idx != kInvalidIndex16;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_char_idx = kInvalidIndex16;
        return false;
    }
}

} // namespace

void SpouseJobsBridge::reconcile_vehicle_seats(const SpouseJobsConfig& cfg, bool allow_pointer_restore) {
    if (!syms_.g_vehicle_info_mgr) {
        return;
    }
    InfoMgrView vview{};
    if (!seh_get_info_mgr_view(syms_.g_vehicle_info_mgr, vview)) {
        return;
    }

    const bool want_seats = cfg.enabled && cfg.enable_ride_together;
    const uint32_t limit = std::min<uint32_t>(vview.count, 0xFFFEu);
    size_t augmented_count = 0;
    size_t restored_count = 0;

    for (uint32_t i = 0; i < limit; ++i) {
        uint32_t vkey = 0;
        const uint8_t* vnm = nullptr;
        uint8_t* vinfo = nullptr;
        if (!seh_read_info_entry(vview, i, vkey, vnm, vinfo) || !vinfo) {
            continue;
        }
        // Only InteractionType == 1 || InteractionType == 2 (+0x1A) are Ride interactions
        // (verified in RideOnContext::checkCanRideOn at 0x0C6B57E0). Never modify chests, drawers, wardrobes, or puzzles.
        uint8_t inter_type = 0;
        if (!seh_read_u8(vinfo + 0x1Au, inter_type) || (inter_type != 1u && inter_type != 2u)) {
            continue;
        }
        if (vkey != 0) {
            vehicle_idx_by_key_[vkey] = static_cast<uint16_t>(i);
        }

        const uint16_t vidx = static_cast<uint16_t>(i);
        auto it = patched_vehicle_seats_.find(vidx);
        if (it == patched_vehicle_seats_.end()) {
            uint8_t* orig_ptr = nullptr;
            uint32_t orig_cnt = 0;
            uint32_t orig_cap = 0;
            if (!seh_read_vehicle_seat_array(vinfo, orig_ptr, orig_cnt, orig_cap)) {
                continue;
            }
            if (orig_cnt != 1u || !orig_ptr) {
                continue;
            }
            PatchedVehicleSeatEntry e{};
            e.vehicle_idx = vidx;
            e.vehicle_info_ptr = vinfo;
            e.orig_ptr = orig_ptr;
            e.orig_count = orig_cnt;
            e.orig_cap = orig_cap;
            it = patched_vehicle_seats_.emplace(vidx, e).first;
        }

        auto& entry = it->second;
        if (!want_seats) {
            if (entry.is_patched) {
                if (seh_set_vehicle_seat_count_inplace(entry.vehicle_info_ptr, entry.orig_count)) {
                    entry.is_patched = false;
                    ++restored_count;
                }
            }
            if (allow_pointer_restore && entry.uses_foreign_buffer) {
                if (seh_restore_vehicle_seat_array(entry.vehicle_info_ptr, entry.orig_ptr, entry.orig_count, entry.orig_cap)) {
                    entry.uses_foreign_buffer = false;
                }
            }
            continue;
        }

        if (entry.is_patched) {
            ++augmented_count;
            continue;
        }

        if (entry.active_ptr != nullptr && entry.active_cap >= 2u && entry.uses_foreign_buffer) {
            if (seh_set_vehicle_seat_count_inplace(entry.vehicle_info_ptr, 2u)) {
                entry.is_patched = true;
                ++augmented_count;
            }
            continue;
        }

        uint8_t* raw_ptr = entry.active_ptr;
        uint32_t raw_cap = entry.active_cap;
        if (!raw_ptr || raw_cap < 2u) {
            auto owned = std::make_unique<uint8_t[]>(kVehicleSeatStride * 2u);
            if (!seh_copy_vehicle_seat_bytes(entry.orig_ptr, owned.get())) {
                continue;
            }
            raw_ptr = owned.get();
            raw_cap = 2u;
            retired_vehicle_seat_buffers_.push_back(std::move(owned));
        } else {
            if (!seh_copy_vehicle_seat_bytes(entry.orig_ptr, raw_ptr)) {
                continue;
            }
        }

        if (seh_apply_vehicle_seat_array(entry.vehicle_info_ptr, raw_ptr, 2u, raw_cap)) {
            entry.active_ptr = raw_ptr;
            entry.active_cap = raw_cap;
            entry.uses_foreign_buffer = true;
            entry.is_patched = true;
            ++augmented_count;
        }
    }

    for (size_t i = 0; i < kMaxLazyPatchedRideStats; ++i) {
        uint8_t* p = g_lazy_patched_ride_stats[i].ptr.load(std::memory_order_acquire);
        const uint16_t rs_idx = g_lazy_patched_ride_stats[i].idx;
        if (p && rs_idx != kInvalidIndex16 && patched_ride_stats_.find(rs_idx) == patched_ride_stats_.end()) {
            PatchedRideStatEntry re{};
            re.ride_stat_idx = rs_idx;
            re.ride_stat_ptr = p;
            re.orig_max_seats = g_lazy_patched_ride_stats[i].orig_max_seats;
            re.is_patched = true;
            patched_ride_stats_.emplace(rs_idx, re);
        }
    }

    size_t ride_stat_bumped = 0;
    size_t ride_stat_restored = 0;
    if (syms_.g_ride_stat_info_mgr) {
        InfoMgrView rs_view{};
        if (seh_get_info_mgr_view(syms_.g_ride_stat_info_mgr, rs_view)) {
            const uint32_t rs_limit = std::min<uint32_t>(rs_view.count, 0xFFFEu);
            for (uint32_t i = 0; i < rs_limit; ++i) {
                uint32_t rkey = 0;
                const uint8_t* rnm = nullptr;
                uint8_t* rinfo = nullptr;
                if (!seh_read_info_entry(rs_view, i, rkey, rnm, rinfo) || !rinfo) {
                    continue;
                }
                const uint16_t rs_idx = static_cast<uint16_t>(i);
                if (patched_ride_stats_.find(rs_idx) == patched_ride_stats_.end()) {
                    uint8_t cur_max = 0;
                    if (seh_read_u8(rinfo + 0x12u, cur_max) && cur_max == 1u) {
                        PatchedRideStatEntry re{};
                        re.ride_stat_idx = rs_idx;
                        re.ride_stat_ptr = rinfo;
                        re.orig_max_seats = cur_max;
                        re.is_patched = false;
                        patched_ride_stats_.emplace(rs_idx, re);
                    }
                }
            }
        }
    }
    for (auto& kv : patched_ride_stats_) {
        auto& rse = kv.second;
        if (want_seats) {
            if (!rse.is_patched && seh_write_u8(rse.ride_stat_ptr + 0x12u, 2u)) {
                rse.is_patched = true;
                ++ride_stat_bumped;
            }
        } else {
            if (rse.is_patched && seh_write_u8(rse.ride_stat_ptr + 0x12u, rse.orig_max_seats)) {
                rse.is_patched = false;
                ++ride_stat_restored;
            }
        }
    }

    if (augmented_count > 0 || restored_count > 0 || ride_stat_bumped > 0 || ride_stat_restored > 0) {
        nax::Logger::instance().info(
            "Reconciled Ride passenger seats (EnableRideTogether=%d quiesced=%d): rideInfos=%zu/%zu (restored=%zu) rideStats=%zu (bumped=%zu restored=%zu).",
            want_seats ? 1 : 0, allow_pointer_restore ? 1 : 0,
            augmented_count, patched_vehicle_seats_.size(), restored_count,
            patched_ride_stats_.size(), ride_stat_bumped, ride_stat_restored);
    }
}

void SpouseJobsBridge::restore_all_vehicle_seats_quiesced() noexcept {
    for (size_t i = 0; i < kMaxLazyPatchedRideStats; ++i) {
        uint8_t* p = g_lazy_patched_ride_stats[i].ptr.load(std::memory_order_acquire);
        const uint16_t rs_idx = g_lazy_patched_ride_stats[i].idx;
        if (p && rs_idx != kInvalidIndex16 && patched_ride_stats_.find(rs_idx) == patched_ride_stats_.end()) {
            PatchedRideStatEntry re{};
            re.ride_stat_idx = rs_idx;
            re.ride_stat_ptr = p;
            re.orig_max_seats = g_lazy_patched_ride_stats[i].orig_max_seats;
            re.is_patched = true;
            patched_ride_stats_.emplace(rs_idx, re);
        }
    }
    size_t rs_restored = 0;
    for (auto& kv : patched_ride_stats_) {
        auto& rse = kv.second;
        if (rse.is_patched && seh_write_u8(rse.ride_stat_ptr + 0x12u, rse.orig_max_seats)) {
            rse.is_patched = false;
            ++rs_restored;
        }
    }
    size_t restored = 0;
    for (auto& kv : patched_vehicle_seats_) {
        auto& entry = kv.second;
        if (entry.is_patched || entry.uses_foreign_buffer) {
            if (seh_restore_vehicle_seat_array(entry.vehicle_info_ptr, entry.orig_ptr, entry.orig_count, entry.orig_cap)) {
                entry.is_patched = false;
                entry.uses_foreign_buffer = false;
                ++restored;
            }
        }
    }
    if (restored > 0 || rs_restored > 0) {
        nax::Logger::instance().info(
            "Quiesced world exit: restored %zu Ride InteractionInfo table(s) and %zu RideStatInfo max_seats entry(s).",
            restored, rs_restored);
    }
}

uint16_t SpouseJobsBridge::resolve_item_idx_by_key(uint32_t item_key) {
    if (item_key == 0 || !syms_.g_item_info_mgr) {
        return kInvalidIndex16;
    }
    if (cached_weapon_item_key_ == item_key) {
        return cached_weapon_item_idx_;
    }
    InfoMgrView iview{};
    if (!seh_get_info_mgr_view(syms_.g_item_info_mgr, iview)) {
        return kInvalidIndex16;
    }
    const uint32_t limit = std::min<uint32_t>(iview.count, 0xFFFEu);
    for (uint32_t i = 0; i < limit; ++i) {
        uint32_t key = 0;
        const uint8_t* nm = nullptr;
        uint8_t* ptr = nullptr;
        if (seh_read_info_entry(iview, i, key, nm, ptr) && key == item_key) {
            cached_weapon_item_key_ = item_key;
            cached_weapon_item_idx_ = static_cast<uint16_t>(i);
            return cached_weapon_item_idx_;
        }
    }
    // Cache negative lookups too so nonexistent keys do not rescan ItemInfoManager every tick.
    cached_weapon_item_key_ = item_key;
    cached_weapon_item_idx_ = kInvalidIndex16;
    return kInvalidIndex16;
}

uint16_t SpouseJobsBridge::resolve_vehicle_idx_for_actor(const uint8_t* vehicle_actor) const noexcept {
    if (!vehicle_actor) {
        return kInvalidIndex16;
    }
    uint16_t direct_idx = kInvalidIndex16;
    uint32_t char_key = 0;
    if (!seh_read_vehicle_actor_keys(vehicle_actor, direct_idx, char_key)) {
        return kInvalidIndex16;
    }
    if (direct_idx != kInvalidIndex16) {
        return direct_idx;
    }
    if (char_key != 0) {
        const auto it = vehicle_idx_by_key_.find(char_key);
        if (it != vehicle_idx_by_key_.end()) {
            return it->second;
        }
    }
    return kInvalidIndex16;
}

void SpouseJobsBridge::restore_all_character_tables_quiesced() noexcept {
    exit_spouse_shop_session(false);
    size_t restored = 0;
    for (auto& kv : patched_entries_) {
        auto& entry = kv.second;
        const bool r_base = restore_char_vec(entry.char_info_ptr, kCharInfoInteractionsPtrOffset, entry.base_vec, true);
        const bool r_ext = entry.has_ext_vec
            ? restore_char_vec(entry.char_info_ptr, kCharInfoExtInteractionsPtrOffset, entry.ext_vec, true)
            : false;
        if (r_base || r_ext) {
            entry.injected_key = kInvalidIndex16;
            ++restored;
        }
    }
    married_char_table_sig_.clear();
    if (restored > 0) {
        nax::Logger::instance().info("Quiesced world exit: restored %zu CharacterInfo (+0x208/+0x218) interaction tables to original engine pointers.", restored);
    }
    restore_all_marital_conditions();
    restore_radial_kiss_group_quiesced();
    restore_all_vehicle_seats_quiesced();
}

bool SpouseJobsBridge::init_server_handler_once() noexcept {
    if (g_spouse_handler_ready.load(std::memory_order_acquire)) {
        return true;
    }
    if (!syms_.can_dispatch_server_dynamic_guard()) {
        return false;
    }
    if (seh_init_cloned_server_handler(syms_)) {
        g_spouse_handler_ready.store(true, std::memory_order_release);
        return true;
    }
    return false;
}

bool SpouseJobsBridge::ensure_do_step_vtable_hook_once() noexcept {
    if (g_dostep_handler_obj.load(std::memory_order_acquire) != nullptr) {
        return true;
    }
    if (!syms_.can_dispatch_server_dynamic_guard()) {
        return false;
    }
    if (seh_install_dostep_vtable_hook(syms_)) {
        nax::Logger::instance().info(
            "Installed zero-code-patch TrocTrInteractionDoStepReq (0x0B3D) vtable hook for Affection Buff & Speak.");
        return true;
    }
    return false;
}

void SpouseJobsBridge::sync_romance_settings(const SpouseJobsConfig& cfg) {
    if (!catalog_built_) {
        return;
    }

    // 1. Rebuild active_romance_interactions_ from vanilla discoveries + optional ExtraSpouseInteractions CSV.
    active_romance_interactions_.clear();
    if (cfg.enabled && cfg.enable_romance_interactions) {
        for (const auto& re : vanilla_romance_interactions_) {
            if (active_romance_interactions_.size() >= kMaxTrackedAffectionKeys) break;
            active_romance_interactions_.push_back(re);
        }
        const auto extras = parse_extra_interactions_csv(cfg.extra_spouse_interactions);
        if (!extras.empty()) {
            InfoMgrView ii_view{};
            if (seh_get_info_mgr_view(syms_.g_interaction_info_mgr, ii_view)) {
                const uint32_t ii_limit = std::min<uint32_t>(ii_view.count, 0xFFFEu);
                for (uint32_t i = 0; i < ii_limit && active_romance_interactions_.size() < kMaxTrackedAffectionKeys; ++i) {
                    uint32_t ikey = 0;
                    const uint8_t* nm_obj = nullptr;
                    uint8_t* ip = nullptr;
                    if (!seh_read_info_entry(ii_view, i, ikey, nm_obj, ip)) continue;
                    const std::string nm = read_pa_str(nm_obj);
                    bool matched = false;
                    for (const auto& tok : extras) {
                        if (matches_extra_interaction_token(tok, ikey, nm)) {
                            matched = true;
                            break;
                        }
                    }
                    if (!matched) continue;
                    bool already = false;
                    for (const auto& existing : active_romance_interactions_) {
                        if (existing.index == static_cast<uint16_t>(i)) {
                            already = true;
                            break;
                        }
                    }
                    if (!already) {
                        RomanceInteractionEntry re{};
                        re.index = static_cast<uint16_t>(i);
                        re.key = ikey;
                        re.name = nm;
                        active_romance_interactions_.push_back(std::move(re));
                    }
                }
            }
        }
    }

    // 2. Publish lock-free affection interaction keys for server-shard DoStepReq hook.
    // Even if EnableRomanceInteractions=0, still track vanilla romance keys so Affection Buff works on vanilla hugs/pets.
    const auto& buff_source = !active_romance_interactions_.empty()
        ? active_romance_interactions_
        : vanilla_romance_interactions_;
    uint32_t pub_cnt = 0;
    for (const auto& re : buff_source) {
        if (re.key == 0 || pub_cnt >= kMaxTrackedAffectionKeys) continue;
        g_affection_keys[pub_cnt].store(re.key, std::memory_order_relaxed);
        ++pub_cnt;
    }
    g_affection_key_count.store(pub_cnt, std::memory_order_release);

    uint32_t cheekkiss_key = 0u;
    for (const auto& re : vanilla_romance_interactions_) {
        std::string low = re.name;
        for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (low.find("cheekkiss") != std::string::npos || low.find("kiss") != std::string::npos) {
            cheekkiss_key = re.key;
            break;
        }
    }
    g_cheekkiss_interaction_key.store(cheekkiss_key, std::memory_order_release);

    // 3. Resolve AffectionBuffSkillKey against SkillInfoManager.
    affection_buff_skill_idx_ = kInvalidIndex16;
    affection_buff_skill_name_.clear();
    if (cfg.enabled && cfg.enable_affection_buff && cfg.affection_buff_skill_key != 0 && syms_.g_skill_info_mgr) {
        InfoMgrView sk_view{};
        if (seh_get_info_mgr_view(syms_.g_skill_info_mgr, sk_view)) {
            const uint32_t sk_limit = std::min<uint32_t>(sk_view.count, 0xFFFEu);
            for (uint32_t i = 0; i < sk_limit; ++i) {
                uint32_t skey = 0;
                const uint8_t* nm_obj = nullptr;
                uint8_t* sp = nullptr;
                if (!seh_read_info_entry(sk_view, i, skey, nm_obj, sp)) continue;
                if (skey == cfg.affection_buff_skill_key) {
                    affection_buff_skill_idx_ = static_cast<uint16_t>(i);
                    affection_buff_skill_name_ = read_pa_str(nm_obj);
                    break;
                }
            }
        }
        if (affection_buff_skill_idx_ == kInvalidIndex16) {
            nax::Logger::instance().warn(
                "AffectionBuff: SkillInfo key %u not found in SkillInfoManager; affection buff stays inactive.",
                cfg.affection_buff_skill_key);
        } else {
            nax::Logger::instance().info(
                "AffectionBuff ready: skillKey=%u skillIdx=%u name='%s' trackedKeys=%u cooldown=%us",
                cfg.affection_buff_skill_key,
                static_cast<unsigned>(affection_buff_skill_idx_),
                affection_buff_skill_name_.c_str(),
                pub_cnt,
                cfg.affection_buff_cooldown_seconds);
        }
    }

    g_affection_buff_skill_idx.store(affection_buff_skill_idx_, std::memory_order_release);
    g_affection_buff_cooldown_ms.store(
        static_cast<uint64_t>(cfg.affection_buff_cooldown_seconds) * 1000ull,
        std::memory_order_relaxed);
    const bool buff_on = cfg.enabled && cfg.enable_affection_buff &&
        affection_buff_skill_idx_ != kInvalidIndex16 && pub_cnt > 0 && syms_.can_apply_affection_buff();
    const bool speak_on = cfg.enabled && cfg.enable_banter &&
        g_spouse_talk_key_count.load(std::memory_order_acquire) > 0 && syms_.can_summon_spouse();
    const bool lip_kiss_on = cfg.enabled && cfg.enable_real_lip_kiss && syms_.can_run_real_lip_kiss();
    g_affection_buff_enabled.store(buff_on, std::memory_order_release);
    g_spouse_speak_hook_enabled.store(speak_on, std::memory_order_release);
    g_real_lip_kiss_enabled.store(lip_kiss_on, std::memory_order_release);
    if (buff_on || speak_on || (lip_kiss_on && cheekkiss_key != 0u)) {
        ensure_do_step_vtable_hook_once();
    }

    resolve_witch_magic_skills(cfg);
}

void SpouseJobsBridge::resolve_witch_magic_skills(const SpouseJobsConfig& cfg) {
    witch_spells_ = {};
    if (!cfg.enabled || !cfg.enable_spouse_combat || !cfg.enable_witch_combat_magic || !syms_.g_skill_info_mgr) {
        return;
    }
    InfoMgrView sk_view{};
    if (!seh_get_info_mgr_view(syms_.g_skill_info_mgr, sk_view)) {
        return;
    }
    const uint32_t sk_limit = std::min<uint32_t>(sk_view.count, 0xFFFEu);
    const uint32_t override_keys[5] = {
        0u,
        cfg.witch_power_spell_key,
        cfg.witch_wisdom_spell_key,
        cfg.witch_goodness_spell_key,
        cfg.witch_modesty_spell_key,
    };
    int best_off_score[5] = {};
    int best_bl_score[5] = {};

    for (uint32_t i = 0; i < sk_limit; ++i) {
        uint32_t skey = 0;
        const uint8_t* nm_obj = nullptr;
        uint8_t* sp = nullptr;
        if (!seh_read_info_entry(sk_view, i, skey, nm_obj, sp)) continue;
        const std::string sname = read_pa_str(nm_obj);
        if (sname.empty()) continue;

        for (int s = 1; s <= 4; ++s) {
            const auto school = static_cast<WitchSchool>(s);
            if (override_keys[s] != 0u && skey == override_keys[s]) {
                witch_spells_[s].offense_skill_idx = static_cast<uint16_t>(i);
                witch_spells_[s].offense_skill_key = skey;
                witch_spells_[s].offense_skill_name = sname;
                best_off_score[s] = 10000;
            } else if (best_off_score[s] < 10000) {
                int sc = score_witch_offense_skill(school, sname);
                if (sc > 0 && sp != nullptr && seh_read_skill_effect_count(sp) > 0u) {
                    sc += 25;
                }
                if (sc > best_off_score[s]) {
                    best_off_score[s] = sc;
                    witch_spells_[s].offense_skill_idx = static_cast<uint16_t>(i);
                    witch_spells_[s].offense_skill_key = skey;
                    witch_spells_[s].offense_skill_name = sname;
                }
            }
            const int bsc = score_witch_blessing_skill(school, sname);
            if (bsc > best_bl_score[s]) {
                best_bl_score[s] = bsc;
                witch_spells_[s].blessing_skill_idx = static_cast<uint16_t>(i);
                witch_spells_[s].blessing_skill_key = skey;
                witch_spells_[s].blessing_skill_name = sname;
            }
        }
    }

    size_t ready_cnt = 0;
    for (int s = 1; s <= 4; ++s) {
        const auto& ws = witch_spells_[s];
        if (ws.offense_skill_idx != kInvalidIndex16) {
            ++ready_cnt;
            nax::Logger::instance().info(
                "WitchMagic [%s]: spell='%s' (idx=%u key=%u) blessing='%s' (idx=%u key=%u)",
                witch_school_name(static_cast<WitchSchool>(s)),
                ws.offense_skill_name.c_str(),
                static_cast<unsigned>(ws.offense_skill_idx),
                ws.offense_skill_key,
                ws.blessing_skill_name.empty() ? "none" : ws.blessing_skill_name.c_str(),
                static_cast<unsigned>(ws.blessing_skill_idx),
                ws.blessing_skill_key);
        }
    }
    if (ready_cnt == 0) {
        nax::Logger::instance().warn("WitchMagic: no matching elemental combat skills resolved in SkillInfoManager.");
    }
}

bool SpouseJobsBridge::request_cast_witch_magic(const SpouseJobsConfig& cfg, WitchSchool school, uint64_t now_ms) {
    const int sidx = static_cast<int>(school);
    if (sidx < 1 || sidx > 4 || !syms_.can_dispatch_server_dynamic_guard() || !syms_.fn_apply_self_skill) {
        return false;
    }
    const auto& ws = witch_spells_[sidx];
    if (ws.offense_skill_idx == kInvalidIndex16) {
        return false;
    }
    RawPlayerState ps{};
    if (!seh_read_player_state(syms_, ps) || !ps.ready || ps.self_char_idx == kInvalidIndex16) {
        return false;
    }
    if (!init_server_handler_once()) {
        return false;
    }

    const uint32_t seq = g_server_cmd_seq.fetch_add(1u, std::memory_order_relaxed);
    const uint16_t slot_idx = static_cast<uint16_t>(seq & (kServerCmdSlotCount - 1u));
    auto& slot = g_server_cmd_slots[slot_idx];
    const uint32_t existing = slot.ready_seq.load(std::memory_order_acquire);
    if (existing != 0) {
        const uint64_t age = slot.dispatched_ms.load(std::memory_order_relaxed);
        if (age != 0 && now_ms >= age && (now_ms - age) < kServerCmdSlotTimeoutMs) {
            return false;
        }
        slot.ready_seq.store(0, std::memory_order_release);
    }

    NaxServerSpouseCmd cmd{};
    cmd.seq = seq;
    cmd.cmd_kind = static_cast<uint8_t>(ServerCmdKind::CastWitchMagic);
    cmd.witch_offense_skill_idx = ws.offense_skill_idx;
    cmd.witch_blessing_skill_idx = ws.blessing_skill_idx;
    cmd.witch_school = static_cast<uint8_t>(school);
    cmd.witch_blessing_enabled = cfg.witch_magic_blessing_player ? 1u : 0u;

    slot.data = cmd;
    slot.dispatched_ms.store(now_ms, std::memory_order_relaxed);
    slot.ready_seq.store(seq, std::memory_order_release);

    NaxServerSpouseWireToken tok{};
    tok.seq = seq;
    tok.slot_idx = slot_idx;
    if (!seh_post_server_token(syms_, ps.self_actor_key, ps.self_session_id, tok)) {
        slot.dispatched_ms.store(0, std::memory_order_relaxed);
        slot.ready_seq.store(0, std::memory_order_release);
        return false;
    }
    last_witch_magic_ms_ = now_ms;
    return true;
}

bool SpouseJobsBridge::request_summon_spouse(bool auto_follow, uint64_t now_ms) {
    if (!syms_.can_summon_spouse()) {
        nax::Logger::instance().warn("SummonSpouse unavailable: required server symbols did not resolve.");
        return false;
    }
    if (last_summon_ms_ != 0 && now_ms >= last_summon_ms_ && (now_ms - last_summon_ms_) < kSummonSpouseCooldownMs) {
        return false;
    }

    RawPlayerState ps{};
    if (!seh_read_player_state(syms_, ps) || !ps.ready || ps.self_char_idx == kInvalidIndex16) {
        return false;
    }
    if (!init_server_handler_once()) {
        return false;
    }

    const uint32_t seq = g_server_cmd_seq.fetch_add(1u, std::memory_order_relaxed);
    const uint16_t slot_idx = static_cast<uint16_t>(seq & (kServerCmdSlotCount - 1u));
    auto& slot = g_server_cmd_slots[slot_idx];
    const uint32_t existing_seq = slot.ready_seq.load(std::memory_order_acquire);
    if (existing_seq != 0) {
        const uint64_t prev_ms = slot.dispatched_ms.load(std::memory_order_relaxed);
        const bool expired = (prev_ms == 0 || now_ms < prev_ms || (now_ms - prev_ms) >= kServerCmdSlotTimeoutMs);
        if (!expired) {
            return false;
        }
        slot.ready_seq.store(0, std::memory_order_release);
    }

    NaxServerSpouseCmd cmd{};
    cmd.seq = seq;
    cmd.cmd_kind = static_cast<uint8_t>(ServerCmdKind::SummonSpouse);
    cmd.auto_follow = auto_follow ? 1u : 0u;
    cmd.self_char_idx = ps.self_char_idx;
    slot.data = cmd;
    slot.dispatched_ms.store(now_ms, std::memory_order_relaxed);
    slot.ready_seq.store(seq, std::memory_order_release);

    NaxServerSpouseWireToken tok{};
    tok.seq = seq;
    tok.slot_idx = slot_idx;

    if (!seh_post_server_token(syms_, ps.self_actor_key, ps.self_session_id, tok)) {
        slot.dispatched_ms.store(0, std::memory_order_relaxed);
        slot.ready_seq.store(0, std::memory_order_release);
        return false;
    }
    last_summon_ms_ = now_ms;
    if (auto_follow) {
        spouse_following_ = true;
    }
    nax::Logger::instance().info("SummonSpouse: dispatched server-shard summon request (charIdx=%u autoFollow=%d).",
        static_cast<unsigned>(ps.self_char_idx), auto_follow ? 1 : 0);
    return true;
}

bool SpouseJobsBridge::request_toggle_spouse_follow(uint64_t now_ms) {
    if (!syms_.can_summon_spouse()) {
        nax::Logger::instance().warn("ToggleSpouseFollow unavailable: required server symbols did not resolve.");
        return false;
    }
    if (last_follow_toggle_ms_ != 0 && now_ms >= last_follow_toggle_ms_ && (now_ms - last_follow_toggle_ms_) < 1500u) {
        return false;
    }

    RawPlayerState ps{};
    if (!seh_read_player_state(syms_, ps) || !ps.ready || ps.self_char_idx == kInvalidIndex16) {
        return false;
    }
    if (!init_server_handler_once()) {
        return false;
    }

    const uint32_t seq = g_server_cmd_seq.fetch_add(1u, std::memory_order_relaxed);
    const uint16_t slot_idx = static_cast<uint16_t>(seq & (kServerCmdSlotCount - 1u));
    auto& slot = g_server_cmd_slots[slot_idx];
    const uint32_t existing_seq = slot.ready_seq.load(std::memory_order_acquire);
    if (existing_seq != 0) {
        const uint64_t prev_ms = slot.dispatched_ms.load(std::memory_order_relaxed);
        const bool expired = (prev_ms == 0 || now_ms < prev_ms || (now_ms - prev_ms) >= kServerCmdSlotTimeoutMs);
        if (!expired) {
            return false;
        }
        slot.ready_seq.store(0, std::memory_order_release);
    }

    const bool want_join = !spouse_following_;
    NaxServerSpouseCmd cmd{};
    cmd.seq = seq;
    cmd.cmd_kind = static_cast<uint8_t>(want_join ? ServerCmdKind::JoinSpouseParty : ServerCmdKind::LeaveSpouseParty);
    cmd.self_char_idx = ps.self_char_idx;
    slot.data = cmd;
    slot.dispatched_ms.store(now_ms, std::memory_order_relaxed);
    slot.ready_seq.store(seq, std::memory_order_release);

    NaxServerSpouseWireToken tok{};
    tok.seq = seq;
    tok.slot_idx = slot_idx;

    if (!seh_post_server_token(syms_, ps.self_actor_key, ps.self_session_id, tok)) {
        slot.dispatched_ms.store(0, std::memory_order_relaxed);
        slot.ready_seq.store(0, std::memory_order_release);
        return false;
    }
    last_follow_toggle_ms_ = now_ms;
    spouse_following_ = want_join;
    nax::Logger::instance().info("ToggleSpouseFollow: dispatched %s request (charIdx=%u).",
        want_join ? "JoinSpouseParty (follow + combat)" : "LeaveSpouseParty (dismiss)",
        static_cast<unsigned>(ps.self_char_idx));
    return true;
}

bool SpouseJobsBridge::request_equip_spouse_weapon(const SpouseJobsConfig& cfg, uint64_t now_ms, bool force) {
    if (!syms_.can_equip_spouse_weapon() || cfg.spouse_weapon_item_key == 0) {
        return false;
    }
    if (!force && last_weapon_equip_ms_ != 0 && now_ms >= last_weapon_equip_ms_ && (now_ms - last_weapon_equip_ms_) < 2000u) {
        return false;
    }
    const uint16_t item_idx = resolve_item_idx_by_key(cfg.spouse_weapon_item_key);
    if (item_idx == kInvalidIndex16) {
        if (force) {
            nax::Logger::instance().warn("EquipSpouseWeapon: ItemKey %u was not found in ItemInfoManager.", cfg.spouse_weapon_item_key);
        }
        return false;
    }

    RawPlayerState ps{};
    if (!seh_read_player_state(syms_, ps) || !ps.ready || ps.self_char_idx == kInvalidIndex16) {
        return false;
    }
    if (!init_server_handler_once()) {
        return false;
    }

    const uint32_t seq = g_server_cmd_seq.fetch_add(1u, std::memory_order_relaxed);
    const uint16_t slot_idx = static_cast<uint16_t>(seq & (kServerCmdSlotCount - 1u));
    auto& slot = g_server_cmd_slots[slot_idx];
    const uint32_t existing_seq = slot.ready_seq.load(std::memory_order_acquire);
    if (existing_seq != 0) {
        const uint64_t prev_ms = slot.dispatched_ms.load(std::memory_order_relaxed);
        if (prev_ms != 0 && now_ms >= prev_ms && (now_ms - prev_ms) < kServerCmdSlotTimeoutMs) {
            return false;
        }
        slot.ready_seq.store(0, std::memory_order_release);
    }

    NaxServerSpouseCmd cmd{};
    cmd.seq = seq;
    cmd.cmd_kind = static_cast<uint8_t>(ServerCmdKind::EquipSpouseWeapon);
    cmd.self_char_idx = ps.self_char_idx;
    cmd.item_idx = item_idx;
    slot.data = cmd;
    slot.dispatched_ms.store(now_ms, std::memory_order_relaxed);
    slot.ready_seq.store(seq, std::memory_order_release);

    NaxServerSpouseWireToken tok{};
    tok.seq = seq;
    tok.slot_idx = slot_idx;
    if (!seh_post_server_token(syms_, ps.self_actor_key, ps.self_session_id, tok)) {
        slot.dispatched_ms.store(0, std::memory_order_relaxed);
        slot.ready_seq.store(0, std::memory_order_release);
        return false;
    }
    last_weapon_equip_ms_ = now_ms;
    return true;
}

bool SpouseJobsBridge::request_sync_spouse_combat(const SpouseJobsConfig& cfg, uint64_t now_ms) {
    if (!syms_.can_control_spouse_combat()) {
        return false;
    }
    RawPlayerState ps{};
    if (!seh_read_player_state(syms_, ps) || !ps.ready || ps.self_char_idx == kInvalidIndex16) {
        return false;
    }
    if (!init_server_handler_once()) {
        return false;
    }

    const uint32_t seq = g_server_cmd_seq.fetch_add(1u, std::memory_order_relaxed);
    const uint16_t slot_idx = static_cast<uint16_t>(seq & (kServerCmdSlotCount - 1u));
    auto& slot = g_server_cmd_slots[slot_idx];
    const uint32_t existing_seq = slot.ready_seq.load(std::memory_order_acquire);
    if (existing_seq != 0) {
        const uint64_t prev_ms = slot.dispatched_ms.load(std::memory_order_relaxed);
        if (prev_ms != 0 && now_ms >= prev_ms && (now_ms - prev_ms) < kServerCmdSlotTimeoutMs) {
            return false;
        }
        slot.ready_seq.store(0, std::memory_order_release);
    }

    NaxServerSpouseCmd cmd{};
    cmd.seq = seq;
    cmd.cmd_kind = static_cast<uint8_t>(ServerCmdKind::SyncSpouseCombat);
    cmd.self_char_idx = ps.self_char_idx;
    cmd.combat_passive = (cfg.spouse_combat_mode == SpouseCombatMode::Passive) ? 1u : 0u;
    cmd.sync_aggro = cfg.sync_player_aggro_in_fight_mode ? 1u : 0u;
    slot.data = cmd;
    slot.dispatched_ms.store(now_ms, std::memory_order_relaxed);
    slot.ready_seq.store(seq, std::memory_order_release);

    NaxServerSpouseWireToken tok{};
    tok.seq = seq;
    tok.slot_idx = slot_idx;
    if (!seh_post_server_token(syms_, ps.self_actor_key, ps.self_session_id, tok)) {
        slot.dispatched_ms.store(0, std::memory_order_relaxed);
        slot.ready_seq.store(0, std::memory_order_release);
        return false;
    }
    last_combat_sync_ms_ = now_ms;
    return true;
}

bool SpouseJobsBridge::request_toggle_spouse_ride(uint64_t now_ms) {
    if (!syms_.can_ride_together()) {
        nax::Logger::instance().warn("ToggleSpouseRide unavailable: required vehicle/ride symbols did not resolve.");
        return false;
    }
    if (last_ride_cmd_ms_ != 0 && now_ms >= last_ride_cmd_ms_ && (now_ms - last_ride_cmd_ms_) < 1500u) {
        return false;
    }

    RawPlayerState ps{};
    if (!seh_read_player_state(syms_, ps) || !ps.ready || ps.self_char_idx == kInvalidIndex16) {
        return false;
    }
    if (!init_server_handler_once()) {
        return false;
    }

    uint32_t player_veh_key = 0;
    seh_read_actor_riding_vehicle(reinterpret_cast<const uint8_t*>(ps.self_player), player_veh_key);

    uint8_t* const* actors = nullptr;
    uint32_t actor_cnt = 0;
    seh_get_actor_container(ps.actor_mgr, actors, actor_cnt);

    // Always refresh the live spouse actor's riding vehicle key before deciding mount vs dismount.
    uint32_t live_spouse_veh_key = 0;
    const auto* misc_comp = seh_read_misc_comp_ptr(ps.self_comps);
    if (misc_comp) {
        bool married = false;
        uint32_t npc_id = 0;
        uint32_t spouse_actor_key = 0;
        if (seh_query_active_spouse_locked(syms_, reinterpret_cast<const uint8_t*>(ps.self_player),
                misc_comp, ps.self_char_idx, married, npc_id, spouse_actor_key) &&
            married && spouse_actor_key != 0) {
            const uint8_t* spouse_client = seh_find_client_actor_by_key(actors, actor_cnt, spouse_actor_key);
            if (spouse_client) {
                seh_read_actor_riding_vehicle(spouse_client, live_spouse_veh_key);
            }
        }
    }
    spouse_mounted_vehicle_key_ = live_spouse_veh_key;

    // Determine whether to dismount (spouse currently mounted) or mount (player mounted and spouse not mounted).
    const bool want_dismount = (live_spouse_veh_key != 0 || player_veh_key == 0);
    if (want_dismount && live_spouse_veh_key == 0) {
        nax::Logger::instance().info("ToggleSpouseRide: neither player nor spouse is currently mounted.");
        return false;
    }
    uint16_t veh_info_idx = kInvalidIndex16;
    if (!want_dismount) {
        const uint8_t* veh_actor = seh_find_client_actor_by_key(actors, actor_cnt, player_veh_key);
        veh_info_idx = resolve_vehicle_idx_for_actor(veh_actor);
    }

    const uint32_t seq = g_server_cmd_seq.fetch_add(1u, std::memory_order_relaxed);
    const uint16_t slot_idx = static_cast<uint16_t>(seq & (kServerCmdSlotCount - 1u));
    auto& slot = g_server_cmd_slots[slot_idx];
    const uint32_t existing_seq = slot.ready_seq.load(std::memory_order_acquire);
    if (existing_seq != 0) {
        const uint64_t prev_ms = slot.dispatched_ms.load(std::memory_order_relaxed);
        if (prev_ms != 0 && now_ms >= prev_ms && (now_ms - prev_ms) < kServerCmdSlotTimeoutMs) {
            return false;
        }
        slot.ready_seq.store(0, std::memory_order_release);
    }

    NaxServerSpouseCmd cmd{};
    cmd.seq = seq;
    cmd.cmd_kind = static_cast<uint8_t>(want_dismount ? ServerCmdKind::DismountSpouseFromVehicle : ServerCmdKind::MountSpouseOnVehicle);
    cmd.self_char_idx = ps.self_char_idx;
    cmd.vehicle_actor_key = want_dismount ? spouse_mounted_vehicle_key_ : player_veh_key;
    cmd.vehicle_info_idx = veh_info_idx;
    slot.data = cmd;
    slot.dispatched_ms.store(now_ms, std::memory_order_relaxed);
    slot.ready_seq.store(seq, std::memory_order_release);

    NaxServerSpouseWireToken tok{};
    tok.seq = seq;
    tok.slot_idx = slot_idx;
    if (!seh_post_server_token(syms_, ps.self_actor_key, ps.self_session_id, tok)) {
        slot.dispatched_ms.store(0, std::memory_order_relaxed);
        slot.ready_seq.store(0, std::memory_order_release);
        return false;
    }
    last_ride_cmd_ms_ = now_ms;
    nax::Logger::instance().info("ToggleSpouseRide: dispatched %s (vehicle=0x%X vehIdx=%u).",
        want_dismount ? "DismountSpouseFromVehicle" : "MountSpouseOnVehicle",
        cmd.vehicle_actor_key, static_cast<unsigned>(veh_info_idx));
    return true;
}

void SpouseJobsBridge::update_spouse_combat_and_mount(const SpouseJobsConfig& cfg, uint64_t now_ms) {
    if (!cfg.enabled || !catalog_built_) {
        return;
    }

    RawPlayerState ps{};
    if (!seh_read_player_state(syms_, ps) || !ps.ready || ps.self_char_idx == kInvalidIndex16) {
        return;
    }
    const auto* misc_comp = seh_read_misc_comp_ptr(ps.self_comps);
    if (!misc_comp) {
        return;
    }
    bool married = false;
    uint32_t npc_id = 0;
    uint32_t spouse_actor_key = 0;
    if (!seh_query_active_spouse_locked(syms_, reinterpret_cast<const uint8_t*>(ps.self_player),
            misc_comp, ps.self_char_idx, married, npc_id, spouse_actor_key) || !married || spouse_actor_key == 0) {
        spouse_mounted_vehicle_key_ = 0;
        return;
    }

    uint8_t* const* actors = nullptr;
    uint32_t actor_cnt = 0;
    seh_get_actor_container(ps.actor_mgr, actors, actor_cnt);
    const uint8_t* spouse_client = (actors != nullptr && actor_cnt > 0)
        ? seh_find_client_actor_by_key(actors, actor_cnt, spouse_actor_key)
        : nullptr;

    // 1. Auto-equip configured combat weapon when spouse spawns in Fight mode.
    if (cfg.enable_spouse_combat && cfg.auto_equip_weapon && cfg.spouse_weapon_item_key != 0 &&
        cfg.spouse_combat_mode == SpouseCombatMode::Fight && syms_.can_equip_spouse_weapon()) {
        const uint16_t desired_idx = resolve_item_idx_by_key(cfg.spouse_weapon_item_key);
        const bool already_failed = (failed_auto_equip_actor_key_ == spouse_actor_key &&
            failed_auto_equip_item_idx_ == desired_idx);
        if (desired_idx != kInvalidIndex16 && !already_failed &&
            (last_equipped_actor_key_ != spouse_actor_key || last_equipped_item_idx_ != desired_idx)) {
            request_equip_spouse_weapon(cfg, now_ms, false);
        }
    }

    // 2. Periodic combat mode sync (Passive clears aggro; Fight mirrors player aggro while actively following
    // unless Companion Mind is holding the injured spouse back during a tactical pullback).
    if (cfg.enable_spouse_combat && syms_.can_control_spouse_combat()) {
        const bool is_passive = (cfg.spouse_combat_mode == SpouseCombatMode::Passive);
        const bool hold_back_active = (mind_hold_back_until_ms_ != 0 && now_ms < mind_hold_back_until_ms_);
        const bool want_sync = is_passive || (spouse_following_ && cfg.sync_player_aggro_in_fight_mode && !hold_back_active);
        const uint64_t interval_ms = is_passive ? 1500u : 2000u;
        if (want_sync && (last_combat_sync_ms_ == 0 || (now_ms >= last_combat_sync_ms_ && (now_ms - last_combat_sync_ms_) >= interval_ms))) {
            request_sync_spouse_combat(cfg, now_ms);
        }
    }

    // 2b. v1.7.0 Witch Spouse Elemental Combat Magic: if married spouse is one of the 4 Witches in Fight mode,
    // periodically cast her school's elemental spell on engaged hostile enemies on the server shard.
    if (cfg.enable_spouse_combat && cfg.enable_witch_combat_magic &&
        cfg.spouse_combat_mode == SpouseCombatMode::Fight && syms_.fn_apply_self_skill) {
        const uint64_t cd_ms = static_cast<uint64_t>(cfg.witch_magic_cooldown_seconds) * 1000ull;
        if (last_witch_magic_ms_ == 0 || (now_ms >= last_witch_magic_ms_ && (now_ms - last_witch_magic_ms_) >= cd_ms)) {
            uint16_t sp_char_idx = kInvalidIndex16;
            if (spouse_client && seh_read_client_actor_char_idx(spouse_client, sp_char_idx)) {
                WitchSchool school = WitchSchool::None;
                for (const auto& rec : catalog_) {
                    if (rec.char_idx == sp_char_idx) {
                        school = classify_witch_school(rec.char_name, rec.store_name);
                        break;
                    }
                }
                if (school != WitchSchool::None) {
                    request_cast_witch_magic(cfg, school, now_ms);
                }
            }
        }
    }

    // 3. Track live spouse mount state whenever EnableRideTogether is on, and auto-mount/dismount if AutoRideWithPlayer=1.
    if (cfg.enable_ride_together && syms_.can_ride_together()) {
        if (!actors || actor_cnt == 0) {
            return;
        }
        uint32_t player_veh_key = 0;
        seh_read_actor_riding_vehicle(reinterpret_cast<const uint8_t*>(ps.self_player), player_veh_key);

        uint32_t spouse_veh_key = 0;
        if (spouse_client) {
            seh_read_actor_riding_vehicle(spouse_client, spouse_veh_key);
            if (spouse_veh_key != 0) {
                spouse_mounted_vehicle_key_ = spouse_veh_key;
            }
        }
        if (player_veh_key != failed_auto_mount_vehicle_key_) {
            failed_auto_mount_spouse_key_ = 0;
            failed_auto_mount_vehicle_key_ = 0;
        }
        if (player_veh_key == 0 || player_veh_key != auto_mounted_vehicle_key_) {
            auto_mounted_spouse_key_ = 0;
            auto_mounted_vehicle_key_ = 0;
        }
        if (!cfg.auto_ride_with_player) {
            return;
        }

        const bool ride_cooldown_ok = (last_ride_cmd_ms_ == 0 ||
            (now_ms >= last_ride_cmd_ms_ && (now_ms - last_ride_cmd_ms_) >= 2500u));
        if (!ride_cooldown_ok) {
            return;
        }

        const bool mount_already_failed = (failed_auto_mount_spouse_key_ == spouse_actor_key &&
            failed_auto_mount_vehicle_key_ == player_veh_key);
        const bool already_auto_mounted = (auto_mounted_spouse_key_ == spouse_actor_key &&
            auto_mounted_vehicle_key_ == player_veh_key);
        // Only auto-mount when the spouse is actively following so a non-following spouse at home/after load is never yanked onto a mount.
        const bool spouse_eligible_for_auto_ride = spouse_following_;
        if (player_veh_key != 0 && spouse_eligible_for_auto_ride &&
            spouse_veh_key != player_veh_key && !already_auto_mounted && !mount_already_failed) {
            const uint8_t* veh_actor = seh_find_client_actor_by_key(actors, actor_cnt, player_veh_key);
            const uint16_t veh_idx = resolve_vehicle_idx_for_actor(veh_actor);
            if (init_server_handler_once()) {
                const uint32_t seq = g_server_cmd_seq.fetch_add(1u, std::memory_order_relaxed);
                const uint16_t slot_idx = static_cast<uint16_t>(seq & (kServerCmdSlotCount - 1u));
                auto& slot = g_server_cmd_slots[slot_idx];
                const uint32_t existing_seq = slot.ready_seq.load(std::memory_order_acquire);
                bool slot_free = (existing_seq == 0);
                if (!slot_free) {
                    const uint64_t prev_ms = slot.dispatched_ms.load(std::memory_order_relaxed);
                    if (prev_ms == 0 || now_ms < prev_ms || (now_ms - prev_ms) >= kServerCmdSlotTimeoutMs) {
                        slot.ready_seq.store(0, std::memory_order_release);
                        slot_free = true;
                    }
                }
                if (slot_free) {
                    NaxServerSpouseCmd cmd{};
                    cmd.seq = seq;
                    cmd.cmd_kind = static_cast<uint8_t>(ServerCmdKind::MountSpouseOnVehicle);
                    cmd.self_char_idx = ps.self_char_idx;
                    cmd.vehicle_actor_key = player_veh_key;
                    cmd.vehicle_info_idx = veh_idx;
                    slot.data = cmd;
                    slot.dispatched_ms.store(now_ms, std::memory_order_relaxed);
                    slot.ready_seq.store(seq, std::memory_order_release);
                    NaxServerSpouseWireToken tok{};
                    tok.seq = seq;
                    tok.slot_idx = slot_idx;
                    if (seh_post_server_token(syms_, ps.self_actor_key, ps.self_session_id, tok)) {
                        last_ride_cmd_ms_ = now_ms;
                        nax::Logger::instance().info(
                            "AutoRideWithPlayer: dispatched MountSpouseOnVehicle (vehicle=0x%X vehIdx=%u following=%d).",
                            player_veh_key,
                            static_cast<unsigned>(veh_idx),
                            spouse_following_ ? 1 : 0);
                    } else {
                        slot.dispatched_ms.store(0, std::memory_order_relaxed);
                        slot.ready_seq.store(0, std::memory_order_release);
                    }
                }
            }
        } else if (player_veh_key == 0 && (spouse_veh_key != 0 || spouse_mounted_vehicle_key_ != 0)) {
            const uint32_t dismount_veh_key = (spouse_veh_key != 0) ? spouse_veh_key : spouse_mounted_vehicle_key_;
            if (init_server_handler_once()) {
                const uint32_t seq = g_server_cmd_seq.fetch_add(1u, std::memory_order_relaxed);
                const uint16_t slot_idx = static_cast<uint16_t>(seq & (kServerCmdSlotCount - 1u));
                auto& slot = g_server_cmd_slots[slot_idx];
                const uint32_t existing_seq = slot.ready_seq.load(std::memory_order_acquire);
                bool slot_free = (existing_seq == 0);
                if (!slot_free) {
                    const uint64_t prev_ms = slot.dispatched_ms.load(std::memory_order_relaxed);
                    if (prev_ms == 0 || now_ms < prev_ms || (now_ms - prev_ms) >= kServerCmdSlotTimeoutMs) {
                        slot.ready_seq.store(0, std::memory_order_release);
                        slot_free = true;
                    }
                }
                if (slot_free) {
                    NaxServerSpouseCmd cmd{};
                    cmd.seq = seq;
                    cmd.cmd_kind = static_cast<uint8_t>(ServerCmdKind::DismountSpouseFromVehicle);
                    cmd.self_char_idx = ps.self_char_idx;
                    cmd.vehicle_actor_key = dismount_veh_key;
                    slot.data = cmd;
                    slot.dispatched_ms.store(now_ms, std::memory_order_relaxed);
                    slot.ready_seq.store(seq, std::memory_order_release);
                    NaxServerSpouseWireToken tok{};
                    tok.seq = seq;
                    tok.slot_idx = slot_idx;
                    if (seh_post_server_token(syms_, ps.self_actor_key, ps.self_session_id, tok)) {
                        last_ride_cmd_ms_ = now_ms;
                        spouse_mounted_vehicle_key_ = 0;
                    } else {
                        slot.dispatched_ms.store(0, std::memory_order_relaxed);
                        slot.ready_seq.store(0, std::memory_order_release);
                    }
                }
            }
        }
    }
}

bool SpouseJobsBridge::dispatch_server_dynamic_append(uint32_t self_actor_key, uint32_t self_session_id,
    uint32_t target_actor_key, uint16_t expected_char_idx,
    const uint16_t* inject_keys, size_t inject_count, bool allow_seed_from_char_info, uint64_t now_ms) {
    static bool s_logged_dispatch_fail = false;
    auto log_fail_once = [&](const char* reason) {
        if (!s_logged_dispatch_fail) {
            s_logged_dispatch_fail = true;
            nax::Logger::instance().warn(
                "ServerShard dispatch failed (%s): selfActor=0x%X selfSess=0x%X targetActor=0x%X tls=%d serverNet=%d.",
                reason,
                self_actor_key,
                self_session_id,
                target_actor_key,
                has_valid_engine_tls() ? 1 : 0,
                (syms_.g_server_net && *syms_.g_server_net != nullptr) ? 1 : 0);
        }
    };
    if (self_actor_key == 0 || self_session_id == 0 || target_actor_key == 0 ||
        expected_char_idx == kInvalidIndex16 || !inject_keys || inject_count == 0) {
        log_fail_once("invalid_ids_or_session");
        return false;
    }
    const auto cit = server_dispatch_cooldown_ms_.find(target_actor_key);
    if (cit != server_dispatch_cooldown_ms_.end() && now_ms >= cit->second &&
        (now_ms - cit->second) < kServerDynamicCooldownMs) {
        return false;
    }
    if (!init_server_handler_once()) {
        log_fail_once("init_server_handler_once");
        return false;
    }

    const uint32_t seq = g_server_cmd_seq.fetch_add(1u, std::memory_order_relaxed);
    const uint16_t slot_idx = static_cast<uint16_t>(seq & (kServerCmdSlotCount - 1u));
    auto& slot = g_server_cmd_slots[slot_idx];
    const uint32_t existing_seq = slot.ready_seq.load(std::memory_order_acquire);
    if (existing_seq != 0) {
        const uint64_t prev_ms = slot.dispatched_ms.load(std::memory_order_relaxed);
        const bool expired = (prev_ms == 0 || now_ms < prev_ms || (now_ms - prev_ms) >= kServerCmdSlotTimeoutMs);
        if (!expired) {
            return false;
        }
        slot.ready_seq.store(0, std::memory_order_release);
    }

    NaxServerSpouseCmd cmd{};
    cmd.seq = seq;
    cmd.cmd_kind = static_cast<uint8_t>(ServerCmdKind::MirrorDynamicInteractions);
    cmd.seed_from_char_info = allow_seed_from_char_info ? 1u : 0u;
    cmd.target_actor_key = target_actor_key;
    cmd.expected_char_idx = expected_char_idx;
    cmd.shop_360_idx = job_keys_.shop_360_idx;
    cmd.shop_120_idx = job_keys_.shop_120_idx;
    cmd.func_talk_360_idx = job_keys_.func_talk_360_idx;
    const size_t copy_cnt = std::min<size_t>(inject_count, kMaxRomanceKeysPerCmd);
    cmd.inject_count = static_cast<uint8_t>(copy_cnt);
    for (size_t i = 0; i < copy_cnt; ++i) {
        cmd.inject_keys[i] = inject_keys[i];
    }
    slot.data = cmd;
    slot.dispatched_ms.store(now_ms, std::memory_order_relaxed);
    slot.ready_seq.store(seq, std::memory_order_release);

    NaxServerSpouseWireToken tok{};
    tok.seq = seq;
    tok.slot_idx = slot_idx;

    if (!seh_post_server_token(syms_, self_actor_key, self_session_id, tok)) {
        slot.dispatched_ms.store(0, std::memory_order_relaxed);
        slot.ready_seq.store(0, std::memory_order_release);
        log_fail_once("seh_post_server_token");
        return false;
    }
    server_dispatch_cooldown_ms_[target_actor_key] = now_ms;
    return true;
}

// Verified 5-argument ABI at ClientInteractionActorComponent::checkCanInteract (0x00B5C530, caller 0x00B5D2A3..0x00B5D2D4):
//   rcx = player ClientInteractionActorComponent, rdx = target_actor,
//   r8 = const DynamicInteractionData* (0x38 bytes), r9b = mode (0), [rsp+0x20] = EngineInteractionCheckResult*.
using FnClientCheckInteraction = void(__fastcall*)(
    void* client_inter_comp, const void* target_actor, const void* dyn_entry_0x38, uint8_t mode, EngineInteractionCheckResult* out_res);

bool seh_probe_client_check_interaction(const ResolvedSpouseSymbols& syms, const void* self_player,
    const void* target_actor, uint16_t inter_key, EngineInteractionCheckResult& out_res, uint8_t check_mode = 0u) noexcept {
    out_res = EngineInteractionCheckResult{};
    if (!self_player || !target_actor || inter_key == kInvalidIndex16 || !syms.g_empty_pa_string_sentinel) return false;
    __try {
        const auto* sp = reinterpret_cast<const uint8_t*>(self_player);
        const auto* comps = *reinterpret_cast<const uint8_t* const*>(sp + 0x68);
        void* inter_comp = comps ? *reinterpret_cast<void* const*>(comps + 0x98) : nullptr;
        if (!inter_comp) return false;
        const auto* vt = *reinterpret_cast<const uintptr_t* const*>(inter_comp);
        if (!vt || !is_in_range(vt[0x170 / 8], syms.code_base, syms.code_size)) return false;

        alignas(8) uint8_t dyn_entry[kDynamicInteractionStride] = {};
        *reinterpret_cast<uintptr_t*>(dyn_entry + 0x00) = syms.g_empty_pa_string_sentinel;
        *reinterpret_cast<uint64_t*>(dyn_entry + 0x08) = 0;
        *reinterpret_cast<uint16_t*>(dyn_entry + 0x10) = inter_key;
        *reinterpret_cast<uintptr_t*>(dyn_entry + 0x18) = syms.g_empty_pa_string_sentinel;
        *reinterpret_cast<uint64_t*>(dyn_entry + 0x20) = 0;
        *reinterpret_cast<uint32_t*>(dyn_entry + 0x28) = 0xFFFFFFFFu;
        dyn_entry[0x2C] = 2u;
        *reinterpret_cast<uint16_t*>(dyn_entry + 0x2E) = kInvalidIndex16;
        dyn_entry[0x30] = 0u;

        reinterpret_cast<FnClientCheckInteraction>(vt[0x170 / 8])(inter_comp, target_actor, dyn_entry, check_mode, &out_res);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void SpouseJobsBridge::run_live_dynamic_guard(const SpouseJobsConfig& cfg, uint64_t now_ms) {
    if (!cfg.enabled || !cfg.live_dynamic_guard || !catalog_built_ || !syms_.can_run_live_dynamic_guard()) {
        return;
    }

    RawPlayerState ps{};
    if (!seh_read_player_state(syms_, ps) || !ps.ready || ps.self_char_idx == kInvalidIndex16) {
        return;
    }

    uint8_t* const* actors = nullptr;
    uint32_t actor_cnt = 0;
    if (!seh_get_actor_container(ps.actor_mgr, actors, actor_cnt)) {
        return;
    }

    const bool want_romance = cfg.enable_romance_interactions && !active_romance_interactions_.empty();
    const bool want_companion_orders = cfg.enable_companion_orders && !companion_order_interactions_.empty();
    const bool want_extra_interactions = want_romance || want_companion_orders;

    for (uint32_t i = 0; i < actor_cnt; ++i) {
        LiveNpcProbe npc{};
        if (!seh_probe_loaded_npc(actors, i, ps.self_actor_key, npc)) {
            continue;
        }
        if (npc.npc_id == 0) {
            continue;
        }

        const auto cit = catalog_by_char_idx_.find(npc.char_idx);
        uint16_t job_key = kInvalidIndex16;
        const char* cname = "<spouse>";
        if (cit != catalog_by_char_idx_.end()) {
            const auto& rec = catalog_[cit->second];
            cname = rec.char_name.c_str();
            if (should_preserve_character_job(rec, cfg)) {
                const uint16_t selected = select_job_interaction_key(rec, job_keys_);
                // Inject Shop interactions (Handler[5] UIShop) on married spouses; skip Npc_FuncNpcTalk_360 (Handler[3])
                // because Handler[3] finds no married dialog lines (0x01D4C780) and would shadow Stage 3 Speak.
                if (selected == job_keys_.shop_360_idx || selected == job_keys_.shop_120_idx) {
                    job_key = selected;
                }
            }
        }

        if (job_key == kInvalidIndex16 && !want_extra_interactions) {
            continue;
        }

        bool found_lt = false;
        uint8_t marital_state = 0;
        if (!seh_query_marital_state(syms_, ps.self_player, ps.self_comps, ps.self_char_idx, npc.npc_id,
                found_lt, marital_state)) {
            continue;
        }
        if (!found_lt || !is_marital_state_married(marital_state)) {
            continue;
        }

        // Build desired key list (job key first if any, then active romance keys and companion orders, deduplicated).
        uint16_t desired[kMaxRomanceKeysPerCmd] = {};
        size_t desired_cnt = 0;
        auto push_unique = [&](uint16_t k) {
            if (k == kInvalidIndex16 || desired_cnt >= kMaxRomanceKeysPerCmd) return;
            for (size_t j = 0; j < desired_cnt; ++j) {
                if (desired[j] == k) return;
            }
            desired[desired_cnt++] = k;
        };
        if (job_key != kInvalidIndex16) {
            push_unique(job_key);
        }
        if (want_romance) {
            for (const auto& re : active_romance_interactions_) {
                push_unique(re.index);
            }
        }
        if (want_companion_orders) {
            for (const auto& ce : companion_order_interactions_) {
                push_unique(ce.index);
            }
        }
        if (desired_cnt == 0) {
            continue;
        }

        uint64_t desired_sig = 14695981039346656037ull;
        for (size_t j = 0; j < desired_cnt; ++j) {
            desired_sig ^= static_cast<uint64_t>(desired[j]);
            desired_sig *= 1099511628211ull;
        }

        // Verified in CommonInteractionActorComponent::getInteractions (0x0244D487..0x0244DE28):
        // - If inter_comp + 0x88 > 0 (or Stage 3 AI interactions are non-empty), getInteractions stops before Stage 4,
        //   so we append desired keys onto inter_comp + 0x80 (seeding ONLY from non-empty Stage 3, NEVER from +0x208!).
        // - If inter_comp + 0x88 == 0 and Stage 3 is empty, getInteractions runs Stage 4 natively: reading
        //   CharacterInfo + 0x218 (include_ext == 1) PLUS CharacterInfo + 0x2E0 (all married chat/talk options).
        //   In that case we keep inter_comp + 0x88 == 0 and augment CharacterInfo + 0x208/+0x218 so 100% of +0x2E0 stays intact!
        const bool allow_seed = true;
        uint32_t new_cnt = 0;
        const uint8_t st = seh_ensure_dynamic_interactions_locked(
            syms_, npc.actor, npc.inter_comp, npc.char_idx, desired, desired_cnt, job_keys_, allow_seed, new_cnt);
        if (st == 0) {
            const auto msit = married_char_table_sig_.find(npc.char_idx);
            if (msit == married_char_table_sig_.end() || msit->second != desired_sig) {
                if (ensure_married_spouse_char_table_extras(npc.char_idx, desired, desired_cnt)) {
                    married_char_table_sig_[npc.char_idx] = desired_sig;
                    nax::Logger::instance().info(
                        "LiveDynamicGuard: augmented CharacterInfo (+0x208/+0x218) with %zu interaction(s) (primary=%u, romance=%d) on married spouse '%s' (actor=0x%X charIdx=%u npcId=%u), preserving native +0x2E0 chat options.",
                        desired_cnt,
                        static_cast<unsigned>(desired[0]),
                        want_romance ? 1 : 0,
                        cname,
                        npc.actor_key,
                        static_cast<unsigned>(npc.char_idx),
                        npc.npc_id);
                }
            }
        } else if (st == 1) {
            client_appended_actors_.insert(npc.actor_key);
            actor_injected_sig_[npc.actor_key] = desired_sig;
            server_mirrored_actors_.erase(npc.actor_key);
            const bool mirrored = dispatch_server_dynamic_append(
                ps.self_actor_key, ps.self_session_id, npc.actor_key, npc.char_idx,
                desired, desired_cnt, allow_seed, now_ms);
            nax::Logger::instance().info(
                "LiveDynamicGuard: ensured %zu interaction(s) (primary=%u, romance=%d) on married spouse '%s' (actor=0x%X npcId=%u clientDynCount=%u serverDispatched=%d).",
                desired_cnt,
                static_cast<unsigned>(desired[0]),
                want_romance ? 1 : 0,
                cname,
                npc.actor_key,
                npc.npc_id,
                new_cnt,
                mirrored ? 1 : 0);
        } else if (st == 2 && client_appended_actors_.count(npc.actor_key) != 0) {
            const auto sig_it = actor_injected_sig_.find(npc.actor_key);
            const bool sig_changed = (sig_it == actor_injected_sig_.end() || sig_it->second != desired_sig);
            if (sig_changed) {
                server_mirrored_actors_.erase(npc.actor_key);
            }
            if (server_mirrored_actors_.count(npc.actor_key) == 0) {
                if (dispatch_server_dynamic_append(
                        ps.self_actor_key, ps.self_session_id, npc.actor_key, npc.char_idx,
                        desired, desired_cnt, allow_seed, now_ms)) {
                    actor_injected_sig_[npc.actor_key] = desired_sig;
                }
            }
        }

        // Single-shot real 5-arg ClientInteractionActorComponent::checkCanInteract audit + live shop condition check.
        if (!interaction_check_probed_) {
            interaction_check_probed_ = true;
            InfoMgrView ii_view{};
            const bool has_ii = seh_get_info_mgr_view(syms_.g_interaction_info_mgr, ii_view);
            auto get_ii_name = [&](uint16_t k) -> std::string {
                if (!has_ii || k >= ii_view.count) return "<unknown>";
                uint32_t ikey = 0;
                const uint8_t* inm = nullptr;
                uint8_t* iptr = nullptr;
                return seh_read_info_entry(ii_view, k, ikey, inm, iptr) ? read_pa_str(inm) : "<unknown>";
            };

            // Log CharacterInfo + 0x208, +0x218, and +0x2E0 counts for this married spouse.
            InfoMgrView char_view{};
            uint8_t* spouse_cp = nullptr;
            if (seh_get_info_mgr_view(syms_.g_char_info_mgr, char_view) && npc.char_idx < char_view.count) {
                uint32_t ckey = 0;
                const uint8_t* cnm = nullptr;
                seh_read_info_entry(char_view, npc.char_idx, ckey, cnm, spouse_cp);
            }
            if (spouse_cp) {
                uint16_t* p208 = nullptr; uint32_t c208 = 0, cap208 = 0;
                uint16_t* p218 = nullptr; uint32_t c218 = 0, cap218 = 0;
                uint8_t** p2e0 = nullptr; uint32_t c2e0 = 0;
                seh_read_char_interaction_array(spouse_cp, kCharInfoInteractionsPtrOffset, p208, c208, cap208);
                seh_read_char_interaction_array(spouse_cp, kCharInfoExtInteractionsPtrOffset, p218, c218, cap218);
                seh_read_char_interact_entries_vec(spouse_cp, p2e0, c2e0);
                nax::Logger::instance().info(
                    "SpouseInteractionAudit '%s' (charIdx=%u dyn=%u): base208=%u ext218=%u custom2E0=%u",
                    cname, static_cast<unsigned>(npc.char_idx), new_cnt, c208, c218, c2e0);
                for (uint32_t e = 0; e < c2e0 && e < 24u; ++e) {
                    uint16_t ek = kInvalidIndex16;
                    uint8_t* ec = nullptr;
                    uint32_t ec_cnt = 0;
                    if (!seh_read_char_interact_entry_header(p2e0, e, ek, ec, ec_cnt)) continue;
                    EngineInteractionCheckResult er{};
                    seh_probe_client_check_interaction(syms_, ps.self_player, npc.actor, ek, er);
                    nax::Logger::instance().info(
                        "  custom2E0[%u]: key=%u '%s' conds=%u -> state=%u err=0x%X failedCond=%d condSrc=%u",
                        e, static_cast<unsigned>(ek), get_ii_name(ek).c_str(), ec_cnt,
                        static_cast<unsigned>(er.state), er.err_code, er.failed_cond_idx,
                        static_cast<unsigned>(er.cond_source));
                }
            }

            for (size_t j = 0; j < desired_cnt; ++j) {
                const uint16_t dk = desired[j];
                EngineInteractionCheckResult res{};
                if (seh_probe_client_check_interaction(syms_, ps.self_player, npc.actor, dk, res)) {
                    const std::string dname = get_ii_name(dk);
                    std::string cond_desc;
                    if (res.state <= 1 && res.failed_cond_idx >= 0) {
                        uint8_t* failed_ce = nullptr;
                        if (res.cond_source == 0 && has_ii && dk < ii_view.count) {
                            uint32_t ikey = 0; const uint8_t* inm = nullptr; uint8_t* iptr = nullptr;
                            if (seh_read_info_entry(ii_view, dk, ikey, inm, iptr)) {
                                uint8_t** cptrs = nullptr; uint32_t ccnt = 0;
                                if (seh_read_interaction_info_conds(iptr, cptrs, ccnt) &&
                                    static_cast<uint32_t>(res.failed_cond_idx) < ccnt) {
                                    failed_ce = seh_read_ptr_elem(cptrs, static_cast<uint32_t>(res.failed_cond_idx));
                                }
                            }
                        } else if (res.cond_source == 1 && spouse_cp) {
                            uint8_t** p2e0 = nullptr; uint32_t c2e0 = 0;
                            if (seh_read_char_interact_entries_vec(spouse_cp, p2e0, c2e0)) {
                                for (uint32_t e = 0; e < c2e0; ++e) {
                                    uint16_t ek = kInvalidIndex16; uint8_t* ec = nullptr; uint32_t ec_cnt = 0;
                                    if (seh_read_char_interact_entry_header(p2e0, e, ek, ec, ec_cnt) &&
                                        ek == dk && ec && static_cast<uint32_t>(res.failed_cond_idx) < ec_cnt) {
                                        failed_ce = ec + static_cast<size_t>(res.failed_cond_idx) * kConditionEntryStride;
                                        break;
                                    }
                                }
                            }
                        }
                        if (failed_ce) {
                            cond_desc = describe_condition_entry(syms_, failed_ce);
                            // If a core Shop interaction (Npc_Shop_360 / Npc_Shop_120) failed on a marital condition
                            // (or per-character Shop condition), neutralize it live and re-probe immediately.
                            const bool is_core_shop = (dk == job_keys_.shop_360_idx || dk == job_keys_.shop_120_idx);
                            std::string mdesc;
                            if (is_core_shop &&
                                (is_marital_blocking_condition_entry(syms_, failed_ce, true, mdesc) ||
                                 res.cond_source == 1)) {
                                if (record_and_bypass_condition(failed_ce)) {
                                    EngineInteractionCheckResult res2{};
                                    seh_probe_client_check_interaction(syms_, ps.self_player, npc.actor, dk, res2);
                                    nax::Logger::instance().info(
                                        "InteractionCheckAudit: bypassed failing Shop condition #%d (%s, condSrc=%u) on key=%u '%s' -> newState=%u err=0x%X",
                                        res.failed_cond_idx, cond_desc.c_str(), static_cast<unsigned>(res.cond_source),
                                        static_cast<unsigned>(dk), dname.c_str(),
                                        static_cast<unsigned>(res2.state), res2.err_code);
                                    res = res2;
                                }
                            }
                        }
                    }
                    nax::Logger::instance().info(
                        "InteractionCheckAudit: key=%u '%s' state=%u err=0x%X failedCond=%d condSrc=%u cond='%s'",
                        static_cast<unsigned>(dk),
                        dname.c_str(),
                        static_cast<unsigned>(res.state),
                        res.err_code,
                        res.failed_cond_idx,
                        static_cast<unsigned>(res.cond_source),
                        cond_desc.c_str());
                }
            }
            // Audit native Greet / Hug / Interact / greyed-out (state==1) interactions in spouse's base208 table.
            if (spouse_cp && has_ii) {
                uint16_t* p208_all = nullptr;
                uint32_t c208_all = 0, cap208_all = 0;
                uint16_t copy208[kMaxSaneCharInteractions]{};
                if (seh_read_char_interaction_array(spouse_cp, kCharInfoInteractionsPtrOffset, p208_all, c208_all, cap208_all) &&
                    c208_all > 0 && seh_copy_char_interactions(p208_all, c208_all, copy208)) {
                    for (uint32_t bi = 0; bi < c208_all && bi < kMaxSaneCharInteractions; ++bi) {
                        const uint16_t bk = copy208[bi];
                        const std::string bname = get_ii_name(bk);
                        std::string blower = bname;
                        for (char& ch : blower) {
                            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + ('a' - 'A'));
                        }
                        const bool interesting_name =
                            (blower.find("greet") != std::string::npos ||
                             blower.find("hug") != std::string::npos ||
                             blower.find("kiss") != std::string::npos ||
                             blower.find("wedding") != std::string::npos ||
                             blower.find("living") != std::string::npos ||
                             blower.find("interact") != std::string::npos);
                        EngineInteractionCheckResult bres{};
                        if (!seh_probe_client_check_interaction(syms_, ps.self_player, npc.actor, bk, bres)) {
                            continue;
                        }
                        if (!interesting_name && bres.state != 1) {
                            continue;
                        }
                        uint8_t show_targeted = 0;
                        std::string bcond;
                        if (bk < ii_view.count) {
                            uint32_t ikey = 0; const uint8_t* inm = nullptr; uint8_t* iptr = nullptr;
                            if (seh_read_info_entry(ii_view, bk, ikey, inm, iptr) && iptr) {
                                uint16_t tmp16 = 0;
                                if (seh_read_u16_val(iptr + 8u, tmp16)) {
                                    show_targeted = static_cast<uint8_t>((tmp16 >> 8) & 0xFFu);
                                }
                                if (bres.state <= 1 && bres.failed_cond_idx >= 0 && bres.cond_source == 0) {
                                    uint8_t** cptrs = nullptr; uint32_t ccnt = 0;
                                    if (seh_read_interaction_info_conds(iptr, cptrs, ccnt) &&
                                        static_cast<uint32_t>(bres.failed_cond_idx) < ccnt) {
                                        if (uint8_t* ce = seh_read_ptr_elem(cptrs, static_cast<uint32_t>(bres.failed_cond_idx))) {
                                            bcond = describe_condition_entry(syms_, ce);
                                        }
                                    }
                                }
                            }
                        }
                        nax::Logger::instance().info(
                            "  Base208Audit[%u]: key=%u '%s' showTargeted=%u state=%u err=0x%X failedCond=%d condSrc=%u cond='%s'",
                            bi, static_cast<unsigned>(bk), bname.c_str(),
                            static_cast<unsigned>(show_targeted),
                            static_cast<unsigned>(bres.state), bres.err_code,
                            bres.failed_cond_idx, static_cast<unsigned>(bres.cond_source),
                            bcond.c_str());
                    }
                }
            }
        }
    }
}

bool SpouseJobsBridge::request_open_spouse_shop(const SpouseJobsConfig& cfg, uint64_t now_ms) {
    return request_open_spouse_service(SpouseServiceKind::BuyShop, cfg, now_ms);
}

bool SpouseJobsBridge::request_open_spouse_service(SpouseServiceKind kind, const SpouseJobsConfig& cfg, uint64_t now_ms) {
    if (!cfg.enabled) {
        return false;
    }

    const bool is_socket_service =
        (kind == SpouseServiceKind::SocketAdd ||
         kind == SpouseServiceKind::SocketEquip ||
         kind == SpouseServiceKind::SocketUnequip);
    const char* service_tag = "OpenSpouseShop";
    const char* socket_type_cstr = nullptr;
    size_t target_slot = 0u;
    uintptr_t target_vt498 = syms_.fn_npc_buy_store_on_open;
    const char* fallback_root = "NpcStoreBuyView";
    const char* fallback_child = "UIGamePlayControlRootNpcBuyStore2";

    switch (kind) {
        case SpouseServiceKind::BuyShop:
            service_tag = "OpenSpouseShop";
            target_slot = 0u;
            target_vt498 = syms_.fn_npc_buy_store_on_open;
            fallback_root = "NpcStoreBuyView";
            fallback_child = "UIGamePlayControlRootNpcBuyStore2";
            if (!syms_.can_open_spouse_shop()) {
                nax::Logger::instance().warn("OpenSpouseShop unavailable: native Store UI symbols did not resolve.");
                return false;
            }
            break;
        case SpouseServiceKind::SellShop:
            service_tag = "OpenSpouseSellShop";
            target_slot = 1u;
            target_vt498 = syms_.fn_npc_sell_store_on_open;
            fallback_root = "NpcStoreSellView";
            fallback_child = "UIGamePlayControlRootNpcSellStore";
            if (!syms_.can_open_spouse_sell_shop()) {
                nax::Logger::instance().warn("OpenSpouseSellShop unavailable: native Sell Store UI symbol did not resolve.");
                return false;
            }
            break;
        case SpouseServiceKind::SocketAdd:
            service_tag = "OpenWitchWorkshop(AddSocket)";
            socket_type_cstr = "Add";
            target_slot = 2u;
            target_vt498 = syms_.fn_item_socket_on_open;
            fallback_root = "ItemSocketView";
            fallback_child = "ItemSocketPanel";
            if (!syms_.can_open_witch_workshop()) {
                nax::Logger::instance().warn("OpenWitchWorkshop unavailable: native ItemSocket UI symbol did not resolve.");
                return false;
            }
            break;
        case SpouseServiceKind::SocketEquip:
            service_tag = "OpenWitchWorkshop(Embed)";
            socket_type_cstr = "Equip";
            target_slot = 2u;
            target_vt498 = syms_.fn_item_socket_on_open;
            fallback_root = "ItemSocketView";
            fallback_child = "ItemSocketPanel";
            if (!syms_.can_open_witch_workshop()) {
                nax::Logger::instance().warn("OpenWitchWorkshop unavailable: native ItemSocket UI symbol did not resolve.");
                return false;
            }
            break;
        case SpouseServiceKind::SocketUnequip:
            service_tag = "OpenWitchWorkshop(Extract)";
            socket_type_cstr = "Unequip";
            target_slot = 2u;
            target_vt498 = syms_.fn_item_socket_on_open;
            fallback_root = "ItemSocketView";
            fallback_child = "ItemSocketPanel";
            if (!syms_.can_open_witch_workshop()) {
                nax::Logger::instance().warn("OpenWitchWorkshop unavailable: native ItemSocket UI symbol did not resolve.");
                return false;
            }
            break;
    }

    if (last_open_shop_ms_ != 0 && now_ms >= last_open_shop_ms_ && (now_ms - last_open_shop_ms_) < 750u) {
        return false;
    }

    RawPlayerState ps{};
    if (!seh_read_player_state(syms_, ps) || !ps.ready || ps.self_char_idx == kInvalidIndex16) {
        return false;
    }
    uint8_t* const* actors = nullptr;
    uint32_t actor_cnt = 0;
    if (!seh_get_actor_container(ps.actor_mgr, actors, actor_cnt)) {
        return false;
    }

    LiveNpcProbe best_spouse{};
    uint16_t best_store_idx = kInvalidIndex16;
    bool best_is_witch = false;
    std::string best_name;
    double best_dist_sq = 1e30;
    bool best_same_sector = false;
    EngineWorldPosition self_pos{};
    const bool has_self_pos = seh_read_actor_world_pos_locked(syms_, ps.self_player, self_pos);

    InfoMgrView char_view{};
    InfoMgrView npc_view{};
    const bool has_char_view = syms_.g_char_info_mgr && seh_get_info_mgr_view(syms_.g_char_info_mgr, char_view);
    const bool has_npc_view = syms_.g_npc_info_mgr && seh_get_info_mgr_view(syms_.g_npc_info_mgr, npc_view);

    for (uint32_t i = 0; i < actor_cnt; ++i) {
        LiveNpcProbe npc{};
        if (!seh_probe_loaded_npc(actors, i, ps.self_actor_key, npc) || npc.npc_id == 0) {
            continue;
        }
        bool found_lt = false;
        uint8_t marital_state = 0;
        if (!seh_query_marital_state(syms_, ps.self_player, ps.self_comps, ps.self_char_idx, npc.npc_id,
                found_lt, marital_state) ||
            !found_lt || !is_marital_state_married(marital_state)) {
            continue;
        }

        uint16_t store_idx = kInvalidIndex16;
        bool is_witch = false;
        std::string nm = "<spouse>";
        const auto cit = catalog_by_char_idx_.find(npc.char_idx);
        if (cit != catalog_by_char_idx_.end()) {
            store_idx = catalog_[cit->second].store_idx;
            is_witch = catalog_[cit->second].is_witch_store;
            nm = catalog_[cit->second].char_name;
        }
        if (store_idx == kInvalidIndex16 && has_char_view && has_npc_view && npc.char_idx < char_view.count) {
            uint32_t ckey = 0;
            const uint8_t* cnm = nullptr;
            uint8_t* cptr = nullptr;
            uint16_t npc_idx = kInvalidIndex16;
            if (seh_read_info_entry(char_view, npc.char_idx, ckey, cnm, cptr) && cptr &&
                seh_read_u16_val(cptr + kCharInfoNpcIdxOffset, npc_idx) &&
                npc_idx != kInvalidIndex16 && npc_idx < npc_view.count) {
                uint32_t nkey = 0;
                const uint8_t* nnm = nullptr;
                uint8_t* nptr = nullptr;
                if (seh_read_info_entry(npc_view, npc_idx, nkey, nnm, nptr) && nptr) {
                    seh_read_u16_val(nptr + 0x12u, store_idx);
                }
            }
        }

        double dist_sq = 0.0;
        bool same_sector = false;
        if (has_self_pos) {
            EngineWorldPosition npc_pos{};
            if (seh_read_actor_world_pos_locked(syms_, npc.actor, npc_pos)) {
                same_sector = (npc_pos.sector_x == self_pos.sector_x && npc_pos.sector_z == self_pos.sector_z);
                if (same_sector) {
                    const double dx = static_cast<double>(npc_pos.x) - static_cast<double>(self_pos.x);
                    const double dy = static_cast<double>(npc_pos.y) - static_cast<double>(self_pos.y);
                    const double dz = static_cast<double>(npc_pos.z) - static_cast<double>(self_pos.z);
                    dist_sq = dx * dx + dy * dy + dz * dz;
                }
            }
        }
        if (best_spouse.actor == nullptr ||
            (best_store_idx == kInvalidIndex16 && store_idx != kInvalidIndex16) ||
            (store_idx != kInvalidIndex16 && dist_sq < best_dist_sq)) {
            best_spouse = npc;
            best_store_idx = store_idx;
            best_is_witch = is_witch;
            best_name = std::move(nm);
            best_dist_sq = dist_sq;
            best_same_sector = same_sector;
        }
    }

    if (best_spouse.actor == nullptr) {
        nax::Logger::instance().info("%s: no spawned married spouse nearby (summon her first).", service_tag);
        return false;
    }
    if (is_socket_service && !best_is_witch) {
        nax::Logger::instance().info(
            "%s: married spouse '%s' (charIdx=%u actor=0x%X) is not a Witch Workshop NPC.",
            service_tag, best_name.c_str(), static_cast<unsigned>(best_spouse.char_idx), best_spouse.actor_key);
        return false;
    }
    if (!is_socket_service && best_store_idx == kInvalidIndex16) {
        nax::Logger::instance().info(
            "%s: married spouse '%s' (charIdx=%u actor=0x%X) has no NpcInfo store inventory.",
            service_tag, best_name.c_str(), static_cast<unsigned>(best_spouse.char_idx), best_spouse.actor_key);
        return false;
    }
    if (has_self_pos && best_same_sector && best_dist_sq > (25.0 * 25.0)) {
        nax::Logger::instance().info(
            "%s: married spouse '%s' is %.1fm away; move closer or use Summon to Me first so server actions succeed.",
            service_tag, best_name.c_str(), std::sqrt(best_dist_sq));
        return false;
    }

    auto& cached = service_ui_targets_[target_slot];
    if (!cached.discovered) {
        char rbuf[128]{};
        char cbuf[128]{};
        uint32_t hcount = 0;
        uint32_t srecv = 0;
        if (seh_discover_ui_target_by_vt498(syms_, target_vt498, rbuf, sizeof(rbuf), cbuf, sizeof(cbuf), hcount, srecv)) {
            cached.root_name = rbuf;
            cached.child_name = cbuf;
            cached.discovered = true;
            nax::Logger::instance().info(
                "%s: discovered native UI target root='%s' child='%s' (handlers=%u storeReceivers=%u).",
                service_tag, cached.root_name.c_str(), cached.child_name.c_str(), hcount, srecv);
        } else {
            cached.root_name = fallback_root;
            cached.child_name = fallback_child;
            nax::Logger::instance().warn(
                "%s: dynamic UI target scan returned no match (handlers=%u storeReceivers=%u); trying fallback root='%s' child='%s'.",
                service_tag, hcount, srecv, cached.root_name.c_str(), cached.child_name.c_str());
        }
    }

    if (spouse_shop_session_active_) {
        exit_spouse_shop_session(true);
    }

    hide_wardrobe_overlay();
    last_open_shop_mode_ok_ = seh_set_ui_mode(syms_, 5u /*Store*/, true);
    last_open_shop_view_ok_ = seh_dispatch_open_ui_from_item(syms_, cached.root_name, 5u /*Store*/);
    if (!seh_dispatch_open_service_ui(
            syms_, ps.self_actor_key, best_spouse.actor_key, cached.root_name, cached.child_name, socket_type_cstr)) {
        if (last_open_shop_mode_ok_) {
            seh_set_ui_mode(syms_, 5u /*Store*/, false);
        }
        nax::Logger::instance().warn(
            "%s: native UIRequestOpenUIEvent::notify dispatch failed for '%s' (actor=0x%X).",
            service_tag, best_name.c_str(), best_spouse.actor_key);
        return false;
    }

    last_open_shop_ms_ = now_ms;
    active_service_kind_ = kind;
    active_service_vt498_ = target_vt498;
    active_service_root_name_ = cached.root_name;
    active_service_child_name_ = cached.child_name;
    spouse_shop_session_active_ = true;
    spouse_shop_seen_open_ = false;
    spouse_shop_opened_ms_ = now_ms;
    spouse_shop_esc_was_down_ = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
    spouse_shop_esc_pressed_ms_ = 0;
    spouse_shop_self_actor_key_ = ps.self_actor_key;
    pending_open_shop_audit_ = true;
    pending_open_shop_audit_after_ms_ = now_ms + 300u;
    nax::Logger::instance().info(
        "%s: dispatched setUIMode(Store,ok=%d)+openUIFromItem(ok=%d)+bind(op=9)%s+show(op=16) for spouse '%s' (actor=0x%X charIdx=%u storeIdx=%u).",
        service_tag,
        last_open_shop_mode_ok_ ? 1 : 0,
        last_open_shop_view_ok_ ? 1 : 0,
        socket_type_cstr ? "+socketMode(op=0x13)" : "",
        best_name.c_str(),
        best_spouse.actor_key,
        static_cast<unsigned>(best_spouse.char_idx),
        static_cast<unsigned>(best_store_idx));
    if (cfg.enable_companion_mind && best_spouse.char_idx != kInvalidIndex16) {
        const WitchSchool ws = lookup_witch_school(best_spouse.char_idx);
        uint32_t shop_visits = 0;
        {
            std::lock_guard<std::mutex> lock(mind_mutex_);
            last_mind_emotion_ = mind_engine_.record_event(best_spouse.char_idx, ws, MindEvent::ShopVisit, now_ms);
            if (const auto* st = mind_engine_.find(best_spouse.char_idx)) {
                shop_visits = st->shop_visits_without_affection;
            }
        }
        last_mind_spouse_char_idx_ = best_spouse.char_idx;
        if (cfg.enable_mind_reactions && shop_visits >= 3u) {
            fire_spouse_banter(BanterEvent::ShopTease, cfg, now_ms);
        }
    }
    return true;
}

void SpouseJobsBridge::exit_spouse_shop_session(bool force_close_view) noexcept {
    if (!spouse_shop_session_active_) {
        return;
    }
    spouse_shop_session_active_ = false;
    spouse_shop_seen_open_ = false;
    spouse_shop_esc_pressed_ms_ = 0;
    if (force_close_view && !active_service_root_name_.empty()) {
        if (!active_service_child_name_.empty() && spouse_shop_self_actor_key_ != 0) {
            seh_dispatch_hide_store_ui(syms_, spouse_shop_self_actor_key_, active_service_root_name_, active_service_child_name_);
        }
        seh_dispatch_activate_ui_view(syms_, active_service_root_name_, false, kInvalidIndex16);
    }
    seh_set_ui_mode(syms_, 5u /*Store*/, false);
}

void SpouseJobsBridge::drain_server_feedback(const SpouseJobsConfig& cfg, uint64_t now_ms) noexcept {
    if (spouse_shop_session_active_) {
        BuyStorePanelAudit audit{};
        const bool have_audit = seh_read_service_panel_audit(syms_, active_service_vt498_, audit);
        if (have_audit) {
            if (pending_open_shop_audit_ && now_ms >= pending_open_shop_audit_after_ms_) {
                pending_open_shop_audit_ = false;
                nax::Logger::instance().info(
                    "OpenSpouseService audit (root='%s'): modeOk=%d openItemOk=%d viewOpen=%d rootActive=%u rootMode=%u vflags=0x%04X boundActor=0x%X boundCharIdx=%u sockMode=%u panelVis=%u panelHid=%u.",
                    active_service_root_name_.c_str(),
                    last_open_shop_mode_ok_ ? 1 : 0,
                    last_open_shop_view_ok_ ? 1 : 0,
                    audit.view_open ? 1 : 0,
                    static_cast<unsigned>(audit.root_active),
                    static_cast<unsigned>(audit.root_mode),
                    static_cast<unsigned>(audit.view_flags_27c),
                    audit.actor_key,
                    static_cast<unsigned>(audit.char_idx),
                    static_cast<unsigned>(audit.socket_mode),
                    static_cast<unsigned>(audit.panel_vis),
                    static_cast<unsigned>(audit.panel_hid));
            }
            const bool view_live = audit.view_open || (audit.root_active != 0 && (audit.view_flags_27c & 0x0100u) != 0);
            if (view_live) {
                spouse_shop_seen_open_ = true;
            } else if (spouse_shop_seen_open_) {
                exit_spouse_shop_session(false);
                nax::Logger::instance().info("OpenSpouseService: native view '%s' closed; exited Store UIMode cleanly.",
                    active_service_root_name_.c_str());
            }
        }
        if (spouse_shop_session_active_) {
            const bool esc_down = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
            if (esc_down && !spouse_shop_esc_was_down_ &&
                now_ms >= spouse_shop_opened_ms_ && (now_ms - spouse_shop_opened_ms_) >= 250u) {
                spouse_shop_esc_pressed_ms_ = now_ms;
            }
            spouse_shop_esc_was_down_ = esc_down;
            if (spouse_shop_esc_pressed_ms_ != 0 && now_ms >= spouse_shop_esc_pressed_ms_ &&
                (now_ms - spouse_shop_esc_pressed_ms_) >= 150u) {
                exit_spouse_shop_session(true);
                nax::Logger::instance().info("OpenSpouseService: closed native view '%s' on ESC and exited Store UIMode.",
                    active_service_root_name_.c_str());
            } else if (!spouse_shop_seen_open_ && now_ms >= spouse_shop_opened_ms_ &&
                       (now_ms - spouse_shop_opened_ms_) >= 2500u) {
                exit_spouse_shop_session(false);
                nax::Logger::instance().warn("OpenSpouseService: view '%s' did not report open within 2.5s; exited Store UIMode safely.",
                    active_service_root_name_.c_str());
            }
        }
    } else if (pending_open_shop_audit_ && now_ms >= pending_open_shop_audit_after_ms_) {
        pending_open_shop_audit_ = false;
    }
    auto& ring = feedback_ring();
    for (;;) {
        const uint32_t r = ring.read_idx.load(std::memory_order_relaxed);
        const uint32_t w = ring.write_idx.load(std::memory_order_acquire);
        if (r == w) break;
        const auto fb = ring.items[r & (kFeedbackRingCap - 1u)];
        ring.read_idx.store(r + 1u, std::memory_order_release);

        if (fb.kind == static_cast<uint8_t>(FeedbackKind::CheekKissStarted)) {
            if (cfg.enabled && cfg.enable_real_lip_kiss && syms_.can_run_real_lip_kiss() && !is_lip_kiss_active()) {
                start_lip_kiss_sequence(
                    KissSequenceMode::CheekKissOverride,
                    fb.actor_key,
                    7.4f,
                    static_cast<float>(cfg.kiss_head_tilt_degrees),
                    now_ms);
                nax::Logger::instance().info(
                    "RealLipKiss: upgraded radial CheekKiss (key=%u) on spouse actor=0x%X to lip-to-lip embrace.",
                    fb.detail, fb.actor_key);
            }
            continue;
        } else if (fb.kind == static_cast<uint8_t>(FeedbackKind::SummonSpouse)) {
            if (fb.status == 1) {
                nax::Logger::instance().info(
                    "SummonSpouse: spouse summoned (npcId=%u prevActor=0x%X).",
                    fb.new_count, fb.actor_key);
                pending_summon_banter_ = true;
                pending_summon_banter_after_ms_ = now_ms + 900u;
                spouse_was_near_for_greeting_ = true;
                if (cfg.enable_companion_mind) {
                    record_mind_event_for_active_spouse(MindEvent::Summon, now_ms);
                }
            } else if (fb.status == 2) {
                nax::Logger::instance().info("SummonSpouse: no active married spouse found for current character.");
            } else {
                nax::Logger::instance().warn("SummonSpouse: failed on server shard (err=0x%X).", fb.detail);
            }
            continue;
        }

        if (fb.kind == static_cast<uint8_t>(FeedbackKind::SpouseParty)) {
            const char* action = (fb.primary_key != 0) ? "JoinSpouseParty" : "LeaveSpouseParty";
            if (fb.status == 1) {
                nax::Logger::instance().info(
                    "%s: completed on spouse actor=0x%X (npcId=%u err=0x%X).",
                    action, fb.actor_key, fb.new_count, fb.detail);
                if (cfg.enable_companion_mind) {
                    record_mind_event_for_active_spouse(
                        fb.primary_key != 0 ? MindEvent::FollowStart : MindEvent::FollowStop, now_ms);
                }
                if (!pending_summon_banter_) {
                    try {
                        fire_spouse_banter(
                            fb.primary_key != 0 ? BanterEvent::FollowStart : BanterEvent::FollowStop,
                            cfg, now_ms);
                    } catch (...) {
                    }
                }
            } else if (fb.status == 2) {
                nax::Logger::instance().info("%s: no active married spouse found for current character.", action);
                spouse_following_ = false;
            } else if (fb.status == 3) {
                nax::Logger::instance().info("%s: married spouse is not currently spawned; use SummonSpouse first.", action);
                spouse_following_ = false;
            } else {
                nax::Logger::instance().warn("%s: failed on server shard (err=0x%X).", action, fb.detail);
            }
            continue;
        }

        if (fb.kind == static_cast<uint8_t>(FeedbackKind::SpouseSpeak)) {
            if (fb.status == 1) {
                nax::Logger::instance().info(
                    "SpouseSpeak: radial Talk/Speak interactionKey=%u triggered banter on spouse actor=0x%X.",
                    fb.detail, fb.actor_key);
                if (cfg.enable_companion_mind) {
                    record_mind_event_for_active_spouse(MindEvent::ManualBanter, now_ms);
                }
                try {
                    fire_spouse_banter(BanterEvent::ManualBanter, cfg, now_ms, true);
                } catch (...) {
                }
            }
            continue;
        }

        if (fb.kind == static_cast<uint8_t>(FeedbackKind::AffectionBuff) ||
            fb.kind == static_cast<uint8_t>(FeedbackKind::AffectionBanterOnly)) {
            const bool banter_only = (fb.kind == static_cast<uint8_t>(FeedbackKind::AffectionBanterOnly));
            if (fb.status == 1) {
                if (!banter_only) {
                    nax::Logger::instance().info(
                        "AffectionBuff: applied skillIdx=%u after interactionKey=%u on spouse actor=0x%X.",
                        static_cast<unsigned>(fb.primary_key), fb.detail, fb.actor_key);
                }
                BanterEvent aff_ev = BanterEvent::AffectionHug;
                for (const auto& rint : active_romance_interactions_) {
                    if (rint.key == fb.detail) {
                        std::string lname = rint.name;
                        for (char& c : lname) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        if (lname.find("kiss") != std::string::npos) {
                            aff_ev = BanterEvent::AffectionKiss;
                        }
                        break;
                    }
                }
                try {
                    if (cfg.enable_companion_mind) {
                        record_mind_event_for_active_spouse(
                            aff_ev == BanterEvent::AffectionKiss ? MindEvent::Kiss : MindEvent::Hug, now_ms);
                    }
                    if (aff_ev == BanterEvent::AffectionKiss && cfg.enable_real_lip_kiss && syms_.can_run_real_lip_kiss()) {
                        // Stop any prior speech immediately and defer romantic post-kiss banter until lips part (~6.55s).
                        spouse_voice_player().stop();
                        banter_overlay_.clear();
                        pending_kiss_banter_ = true;
                        pending_kiss_banter_after_ms_ = now_ms + 6550u;
                    } else {
                        fire_spouse_banter(aff_ev, cfg, now_ms);
                    }
                } catch (...) {
                }
            } else if (!banter_only) {
                nax::Logger::instance().warn(
                    "AffectionBuff: failed to apply skillIdx=%u (err=0x%X) after interactionKey=%u.",
                    static_cast<unsigned>(fb.primary_key), fb.new_count, fb.detail);
            }
            continue;
        }

        if (fb.kind == static_cast<uint8_t>(FeedbackKind::EquipWeapon)) {
            if (fb.status == 1) {
                last_equipped_actor_key_ = fb.actor_key;
                last_equipped_item_idx_ = fb.primary_key;
                failed_auto_equip_actor_key_ = 0;
                failed_auto_equip_item_idx_ = kInvalidIndex16;
                nax::Logger::instance().info(
                    "EquipSpouseWeapon: equipped itemIdx=%u onto married spouse actor=0x%X (npcId=%u).",
                    static_cast<unsigned>(fb.primary_key), fb.actor_key, fb.new_count);
            } else if (fb.status == 2) {
                nax::Logger::instance().info("EquipSpouseWeapon: no active married spouse found.");
            } else if (fb.status == 3) {
                nax::Logger::instance().info("EquipSpouseWeapon: married spouse is not currently spawned.");
            } else {
                failed_auto_equip_actor_key_ = fb.actor_key;
                failed_auto_equip_item_idx_ = fb.primary_key;
                nax::Logger::instance().warn("EquipSpouseWeapon: failed on server shard (itemIdx=%u err=0x%X); auto-retry suppressed until item/actor changes.",
                    static_cast<unsigned>(fb.primary_key), fb.detail);
            }
            continue;
        }

        if (fb.kind == static_cast<uint8_t>(FeedbackKind::SpouseCombat)) {
            if (fb.status == 1) {
                g_observed_enemy_count.store(fb.detail, std::memory_order_relaxed);
                g_observed_enemy_count_ms.store(now_ms, std::memory_order_relaxed);
            } else if (fb.status == 2 || fb.status == 3) {
                g_observed_enemy_count.store(0u, std::memory_order_relaxed);
                g_observed_enemy_count_ms.store(now_ms, std::memory_order_relaxed);
            } else if (fb.status == 4) {
                nax::Logger::instance().warn("SpouseCombat: sync failed on server shard (passive=%u).",
                    static_cast<unsigned>(fb.primary_key));
            }
            continue;
        }

        if (fb.kind == static_cast<uint8_t>(FeedbackKind::SpouseRide)) {
            const bool is_mount = (fb.primary_key != 0);
            if (fb.status == 1) {
                spouse_mounted_vehicle_key_ = is_mount ? fb.new_count : 0u;
                failed_auto_mount_spouse_key_ = 0;
                failed_auto_mount_vehicle_key_ = 0;
                if (is_mount) {
                    auto_mounted_spouse_key_ = fb.actor_key;
                    auto_mounted_vehicle_key_ = fb.new_count;
                } else {
                    auto_mounted_spouse_key_ = 0;
                    auto_mounted_vehicle_key_ = 0;
                }
                // fb.detail == 0 on mount means the spouse was already seated on this vehicle on the server; skip duplicate logs/banter.
                const bool fresh_mount = is_mount && (fb.detail != 0u);
                if (!is_mount || fresh_mount) {
                    nax::Logger::instance().info(
                        "SpouseRide: %s married spouse actor=0x%X (vehicle=0x%X seat/err=%u).",
                        is_mount ? "mounted" : "dismounted", fb.actor_key, fb.new_count, fb.detail);
                    if (cfg.enable_companion_mind) {
                        record_mind_event_for_active_spouse(is_mount ? MindEvent::RideStart : MindEvent::RideStop, now_ms);
                        if (fresh_mount && cfg.enable_mind_reactions) {
                            try {
                                fire_spouse_banter(BanterEvent::RideStart, cfg, now_ms);
                            } catch (...) {
                            }
                        }
                    }
                }
            } else if (fb.status == 2 || fb.status == 3) {
                spouse_mounted_vehicle_key_ = 0u;
                auto_mounted_spouse_key_ = 0;
                auto_mounted_vehicle_key_ = 0;
            } else if (fb.status == 4) {
                if (is_mount) {
                    failed_auto_mount_spouse_key_ = fb.actor_key;
                    failed_auto_mount_vehicle_key_ = fb.new_count;
                } else {
                    spouse_mounted_vehicle_key_ = 0u;
                    auto_mounted_spouse_key_ = 0;
                    auto_mounted_vehicle_key_ = 0;
                }
                nax::Logger::instance().warn(
                    "SpouseRide: %s failed on server shard (vehicle=0x%X err=0x%X).",
                    is_mount ? "mount" : "dismount", fb.new_count, fb.detail);
            }
            continue;
        }
        if (fb.kind == static_cast<uint8_t>(FeedbackKind::WitchMagic)) {
            const int s = static_cast<int>(fb.new_count);
            const char* sname = (s >= 1 && s <= 4) ? witch_school_name(static_cast<WitchSchool>(s)) : "Witch";
            const char* sp_name = (s >= 1 && s <= 4 && !witch_spells_[s].offense_skill_name.empty())
                ? witch_spells_[s].offense_skill_name.c_str()
                : "ElementalSpell";
            if (fb.status == 1) {
                nax::Logger::instance().info(
                    "WitchMagic [%s]: cast '%s' (idx=%u) on enemy actor=0x%X.",
                    sname, sp_name, static_cast<unsigned>(fb.primary_key), fb.actor_key);
                if (cfg.enable_companion_mind) {
                    record_mind_event_for_active_spouse(MindEvent::WitchMagicCast, now_ms);
                }
            } else if (fb.status == 4) {
                nax::Logger::instance().warn(
                    "WitchMagic [%s]: spell '%s' failed on enemy actor=0x%X (err=0x%X).",
                    sname, sp_name, fb.actor_key, fb.detail);
            }
            continue;
        }

        if (fb.status == 0 || fb.status == 1 || fb.status == 2) {
            try {
                server_mirrored_actors_.insert(fb.actor_key);
            } catch (...) {
            }
            if (fb.status == 1) {
                nax::Logger::instance().info(
                    "ServerShard: mirrored spouse interactions (primary=%u) onto married spouse actor=0x%X (serverDynCount=%u).",
                    static_cast<unsigned>(fb.primary_key), fb.actor_key, fb.new_count);
            }
        } else if (fb.status == 4) {
            nax::Logger::instance().warn(
                "ServerShard: failed to mirror dynamic interaction %u onto actor=0x%X (will retry).",
                static_cast<unsigned>(fb.primary_key), fb.actor_key);
        }
    }
}

void SpouseJobsBridge::dump_diagnostics(const SpouseJobsConfig& cfg) {
    size_t active_patches = 0;
    size_t witch_patches = 0;
    for (const auto& rec : catalog_) {
        const auto it = patched_entries_.find(rec.char_idx);
        if (it != patched_entries_.end() && (it->second.base_vec.is_patched || it->second.ext_vec.is_patched)) {
            ++active_patches;
            if (rec.is_witch_store) {
                ++witch_patches;
            }
        }
    }
    nax::Logger::instance().info(
        "=== SpouseJobs Diagnostics === Enabled=%d Witches=%d AllJobs=%d LiveGuard=%d Romance=%d AffectionBuff=%d Banter=%d(Voice=%d Custom=%d NativeTypes=%zu) | Catalog=%zu Patched=%zu (Witches=%zu) RomanceKeys=%zu BuffSkillIdx=%u ('%s')",
        cfg.enabled ? 1 : 0,
        cfg.preserve_witches ? 1 : 0,
        cfg.preserve_all_job_npcs ? 1 : 0,
        cfg.live_dynamic_guard ? 1 : 0,
        cfg.enable_romance_interactions ? 1 : 0,
        cfg.enable_affection_buff ? 1 : 0,
        cfg.enable_banter ? 1 : 0,
        cfg.enable_native_voice_barks ? 1 : 0,
        cfg.enable_custom_banter ? 1 : 0,
        native_dialog_pool_.all_available.size(),
        catalog_.size(),
        active_patches,
        witch_patches,
        active_romance_interactions_.size(),
        static_cast<unsigned>(affection_buff_skill_idx_),
        affection_buff_skill_name_.c_str());
    for (const auto& re : active_romance_interactions_) {
        nax::Logger::instance().info("  Active romance interaction: idx=%u key=%u name='%s'",
            static_cast<unsigned>(re.index), re.key, re.name.c_str());
    }

    RawPlayerState ps{};
    if (!seh_read_player_state(syms_, ps) || !ps.ready) {
        nax::Logger::instance().info("World not ready; skipping live actor dump.");
        nax::Logger::instance().flush();
        return;
    }
    uint8_t* const* actors = nullptr;
    uint32_t actor_cnt = 0;
    if (!seh_get_actor_container(ps.actor_mgr, actors, actor_cnt)) {
        nax::Logger::instance().flush();
        return;
    }

    size_t married_seen = 0;
    for (uint32_t i = 0; i < actor_cnt; ++i) {
        LiveNpcProbe npc{};
        if (!seh_probe_loaded_npc(actors, i, ps.self_actor_key, npc)) continue;
        bool found_lt = false;
        uint8_t mst = 0;
        if (npc.npc_id != 0 &&
            seh_query_marital_state(syms_, ps.self_player, ps.self_comps, ps.self_char_idx, npc.npc_id, found_lt, mst) &&
            found_lt) {
            ++married_seen;
            const auto cit = catalog_by_char_idx_.find(npc.char_idx);
            const char* cname = (cit != catalog_by_char_idx_.end()) ? catalog_[cit->second].char_name.c_str() : "<non-job>";
            const char* sname = (cit != catalog_by_char_idx_.end()) ? catalog_[cit->second].store_name.c_str() : "";
            nax::Logger::instance().info(
                "  LivingTogether NPC: actor=0x%X charIdx=%u name='%s' store='%s' npcId=%u maritalState=%u dynCount=%u",
                npc.actor_key, static_cast<unsigned>(npc.char_idx), cname, sname, npc.npc_id,
                static_cast<unsigned>(mst), npc.dyn_count);

            // Live face-to-face prompt audit of base208, ext218, and InteractionInfo +0xE8 sub-interactions.
            InfoMgrView ii_view{};
            InfoMgrView ch_view{};
            uint8_t* sp_cp = nullptr;
            if (syms_.g_interaction_info_mgr && syms_.g_char_info_mgr &&
                seh_get_info_mgr_view(syms_.g_interaction_info_mgr, ii_view) &&
                seh_get_info_mgr_view(syms_.g_char_info_mgr, ch_view) &&
                npc.char_idx < ch_view.count) {
                uint32_t ck = 0; const uint8_t* cnm = nullptr;
                seh_read_info_entry(ch_view, npc.char_idx, ck, cnm, sp_cp);
            }
            if (sp_cp) {
                auto audit_vec = [&](const char* tag, size_t vec_off, uint8_t mode) {
                    uint16_t* arr = nullptr; uint32_t cnt = 0, cap = 0;
                    uint16_t copy[kMaxSaneCharInteractions]{};
                    if (!seh_read_char_interaction_array(sp_cp, vec_off, arr, cnt, cap) || cnt == 0 ||
                        !seh_copy_char_interactions(arr, cnt, copy)) {
                        return;
                    }
                    for (uint32_t k = 0; k < cnt && k < kMaxSaneCharInteractions; ++k) {
                        const uint16_t ik = copy[k];
                        if (ik >= ii_view.count) continue;
                        uint32_t ikey = 0; const uint8_t* inm = nullptr; uint8_t* iptr = nullptr;
                        if (!seh_read_info_entry(ii_view, ik, ikey, inm, iptr) || !iptr) continue;
                        const std::string iname = read_pa_str(inm);
                        std::string ilow = iname;
                        for (char& ch : ilow) {
                            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + ('a' - 'A'));
                        }
                        EngineInteractionCheckResult res{};
                        if (!seh_probe_client_check_interaction(syms_, ps.self_player, npc.actor, ik, res, mode)) continue;
                        const bool interesting = (res.state >= 1u) ||
                            (ilow.find("greet") != std::string::npos || ilow.find("hug") != std::string::npos ||
                             ilow.find("kiss") != std::string::npos || ilow.find("shop") != std::string::npos ||
                             ilow.find("interact") != std::string::npos || ilow.find("sub") != std::string::npos);
                        if (!interesting) continue;
                        uint16_t f16 = 0;
                        uint8_t show_tgt = 0;
                        if (seh_read_u16_val(iptr + 8u, f16)) {
                            show_tgt = static_cast<uint8_t>((f16 >> 8) & 0xFFu);
                        }
                        std::string cdesc;
                        if (res.state <= 1u && res.failed_cond_idx >= 0 && res.cond_source == 0) {
                            uint8_t** cptrs = nullptr; uint32_t ccnt = 0;
                            if (seh_read_interaction_info_conds(iptr, cptrs, ccnt) &&
                                static_cast<uint32_t>(res.failed_cond_idx) < ccnt) {
                                if (uint8_t* ce = seh_read_ptr_elem(cptrs, static_cast<uint32_t>(res.failed_cond_idx))) {
                                    cdesc = describe_condition_entry(syms_, ce);
                                }
                            }
                        }
                        nax::Logger::instance().info(
                            "    %s[%u]: key=%u '%s' mode=%u showTgt=%u state=%u err=0x%X failCond=%d cond='%s'",
                            tag, k, static_cast<unsigned>(ik), iname.c_str(),
                            static_cast<unsigned>(mode), static_cast<unsigned>(show_tgt),
                            static_cast<unsigned>(res.state), res.err_code, res.failed_cond_idx, cdesc.c_str());
                    }
                };
                audit_vec("LiveBase208", kCharInfoInteractionsPtrOffset, 0u);
                audit_vec("LiveExt218", kCharInfoExtInteractionsPtrOffset, 0u);
                audit_vec("LiveExt218M2", kCharInfoExtInteractionsPtrOffset, 2u);
                // Audit sub-interactions ([InteractionInfo + 0xE8], count +0xF0) on InteractionGroup (key=14) if present.
                if (14u < ii_view.count) {
                    uint32_t gkey = 0; const uint8_t* gnm = nullptr; uint8_t* gptr = nullptr;
                    uint16_t* sarr = nullptr; uint32_t scnt = 0, scap = 0;
                    uint16_t scopy[kMaxSaneCharInteractions]{};
                    if (seh_read_info_entry(ii_view, 14u, gkey, gnm, gptr) && gptr &&
                        seh_read_char_interaction_array(gptr, 0xE8u, sarr, scnt, scap) && scnt > 0 &&
                        seh_copy_char_interactions(sarr, scnt, scopy)) {
                        for (uint32_t s = 0; s < scnt && s < 16u; ++s) {
                            const uint16_t sk = scopy[s];
                            if (sk >= ii_view.count) continue;
                            uint32_t skey = 0; const uint8_t* snm = nullptr; uint8_t* sptr = nullptr;
                            if (!seh_read_info_entry(ii_view, sk, skey, snm, sptr) || !sptr) continue;
                            const std::string sub_name = read_pa_str(snm);
                            EngineInteractionCheckResult sr{};
                            if (!seh_probe_client_check_interaction(syms_, ps.self_player, npc.actor, sk, sr, 2u)) continue;
                            std::string scdesc;
                            if (sr.state <= 1u && sr.failed_cond_idx >= 0 && sr.cond_source == 0) {
                                uint8_t** cptrs = nullptr; uint32_t ccnt = 0;
                                if (seh_read_interaction_info_conds(sptr, cptrs, ccnt) &&
                                    static_cast<uint32_t>(sr.failed_cond_idx) < ccnt) {
                                    if (uint8_t* ce = seh_read_ptr_elem(cptrs, static_cast<uint32_t>(sr.failed_cond_idx))) {
                                        scdesc = describe_condition_entry(syms_, ce);
                                    }
                                }
                            }
                            nax::Logger::instance().info(
                                "    SubInteract[14][%u]: key=%u '%s' state=%u err=0x%X failCond=%d cond='%s'",
                                s, static_cast<unsigned>(sk), sub_name.c_str(),
                                static_cast<unsigned>(sr.state), sr.err_code, sr.failed_cond_idx, scdesc.c_str());
                        }
                    }
                }
            }
        }
    }
    nax::Logger::instance().info("Total loaded LivingTogether NPCs seen: %zu", married_seen);
    log_companion_mind_diagnostics(cfg);
    nax::Logger::instance().flush();
}

namespace {

bool seh_get_writable_l10n_pool(void** g_l10n_mgr, char*& out_buf, uint32_t& out_size) noexcept {
    out_buf = nullptr;
    out_size = 0;
    __try {
        if (!g_l10n_mgr) return false;
        const auto* mgr = reinterpret_cast<const uint8_t*>(*g_l10n_mgr);
        if (!mgr) return false;
        char* buf = *reinterpret_cast<char* const*>(mgr + 0x58);
        const uint32_t sz = *reinterpret_cast<const uint32_t*>(mgr + 0x60);
        if (!buf || sz == 0 || sz > 64u * 1024u * 1024u) return false;

        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(buf, &mbi, sizeof(mbi)) == 0) return false;
        if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) return false;
        const DWORD prot = mbi.Protect & 0xFFu;
        if (prot != PAGE_READWRITE && prot != PAGE_EXECUTE_READWRITE) {
            return false;
        }
        const uintptr_t region_end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        const uintptr_t buf_addr = reinterpret_cast<uintptr_t>(buf);
        if (region_end <= buf_addr || (region_end - buf_addr) < static_cast<uintptr_t>(sz)) {
            return false;
        }
        out_buf = buf;
        out_size = sz;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_buf = nullptr;
        out_size = 0;
        return false;
    }
}

bool seh_write_l10n_slot(char* pool_buf, uint32_t pool_size, uint32_t offset,
    size_t orig_len, const char* text, size_t text_len) noexcept {
    if (!pool_buf || !text || text_len > orig_len) return false;
    if (static_cast<uint64_t>(offset) + static_cast<uint64_t>(orig_len) + 1ull > static_cast<uint64_t>(pool_size)) {
        return false;
    }
    __try {
        char* dst = pool_buf + offset;
        if (text_len > 0) {
            std::memcpy(dst, text, text_len);
        }
        // Pad remaining bytes up to and including the original null terminator with '\0'.
        std::memset(dst + text_len, 0, (orig_len - text_len) + 1u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_probe_closest_npc_gender(const ResolvedSpouseSymbols& syms, float max_dist_sq,
    NpcGender& out_gender, uint16_t& out_char_idx) noexcept {
    out_gender = NpcGender::Unknown;
    out_char_idx = kInvalidIndex16;
    __try {
        if (!syms.g_game_client || !syms.g_char_info_mgr) return false;
        const auto* gc = reinterpret_cast<const uint8_t*>(*syms.g_game_client);
        if (!gc) return false;

        const auto* actor_mgr = *reinterpret_cast<const uint8_t* const*>(gc + 0x30);
        if (!actor_mgr) return false;
        const auto* sp = *reinterpret_cast<const uint8_t* const*>(actor_mgr + 0x50);
        if (!sp) return false;
        const uint32_t self_key = *reinterpret_cast<const uint32_t*>(sp + 0x60);
        if (self_key == 0) return false;

        const auto* prox_holder = *reinterpret_cast<const uint8_t* const*>(gc + 0xC8);
        if (!prox_holder) return false;
        const auto* prox_list = *reinterpret_cast<const uint8_t* const*>(prox_holder);
        if (!prox_list || prox_list[syms.prox_ready_off] == 0) return false;
        const auto* entries = *reinterpret_cast<const uint8_t* const*>(prox_list + syms.prox_entries_off);
        const uint32_t count = *reinterpret_cast<const uint32_t*>(prox_list + syms.prox_count_off);
        if (!entries || count == 0 || count > 16384u) return false;

        const auto* char_mgr = reinterpret_cast<const uint8_t*>(*syms.g_char_info_mgr);
        if (!char_mgr) return false;
        const auto* char_arr = *reinterpret_cast<const uint8_t* const*>(char_mgr + 0x18);
        const uint32_t char_cnt = *reinterpret_cast<const uint32_t*>(char_mgr + 0x20);
        if (!char_arr || char_cnt == 0 || char_cnt > 65535u) return false;

        for (uint32_t i = 0; i < count; ++i) {
            const uint8_t* pe = entries + static_cast<size_t>(i) * 0x28u;
            // Verified in ClientField proximity list: actor ptr at +0x08, dist_sq at +0x20.
            const auto* actor = *reinterpret_cast<const uint8_t* const*>(pe + 0x08);
            const float dist_sq = *reinterpret_cast<const float*>(pe + 0x20);
            if (!(dist_sq >= 0.0f)) continue;
            if (dist_sq > max_dist_sq) break;
            if (!actor || actor == sp) continue;

            const uint32_t akey = *reinterpret_cast<const uint32_t*>(actor + 0x60);
            if (akey == 0 || akey == self_key) continue;
            const auto* info = *reinterpret_cast<const uint8_t* const*>(actor + 0x88);
            const auto* comps = *reinterpret_cast<const uint8_t* const*>(actor + 0x68);
            if (!info || !comps) continue;
            const uint8_t atype = info[1];
            if (atype == kActorTypeGimmick || atype == 0 || atype == 1) continue; // Skip gimmicks and player actors.

            const auto* status_comp = *reinterpret_cast<const uint8_t* const*>(comps + 0x20);
            if (!status_comp) continue;
            if (status_comp[0x293] != 0) continue; // Skip dead actors.
            const uint16_t cidx = *reinterpret_cast<const uint16_t*>(status_comp + 0x30);
            if (cidx >= char_cnt) continue;

            const auto* ci = *reinterpret_cast<const uint8_t* const*>(
                char_arr + static_cast<size_t>(cidx) * 0x30u + 0x20u);
            if (!ci) continue;
            // Verified in ConditionData_CheckGender (0x257B6E0) and eGender registrar (0x1C0D6C..0x1C0DA0):
            // CharacterInfo + 0x53: 0=Unknown, 1=Male, 2=Female.
            const uint8_t g = ci[0x53];
            if (g == 1u || g == 2u) {
                out_gender = static_cast<NpcGender>(g);
                out_char_idx = cidx;
                return true;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_gender = NpcGender::Unknown;
        out_char_idx = kInvalidIndex16;
        return false;
    }
}

} // namespace

bool SpouseJobsBridge::build_pronoun_slots_once() {
    if (pronoun_slots_attempted_) {
        return !pronoun_slots_.empty();
    }
    if (!syms_.g_l10n_mgr) {
        pronoun_slots_attempted_ = true;
        return false;
    }
    char* buf = nullptr;
    uint32_t sz = 0;
    if (!seh_get_writable_l10n_pool(syms_.g_l10n_mgr, buf, sz)) {
        return false;
    }

    pronoun_slots_attempted_ = true;
    l10n_pool_buf_ = buf;
    l10n_pool_size_ = sz;
    pronoun_slots_.clear();
    cheek_kiss_prompt_slots_.clear();

    // Walk null-terminated UTF-8 strings in the writable heap localization pool once.
    uint32_t pos = 0;
    while (pos < sz) {
        const uint32_t start = pos;
        while (pos < sz && buf[pos] != '\0') {
            ++pos;
        }
        const uint32_t len = pos - start;
        if (pos < sz && len >= 6u && len <= 72u) {
            std::string_view sv(buf + start, len);
            std::string male_str;
            std::string female_str;
            if (try_build_gendered_prompt_variants(sv, male_str, female_str)) {
                GenderedPromptSlot slot{};
                slot.offset = start;
                slot.orig.assign(sv.data(), sv.size());
                slot.male = std::move(male_str);
                slot.female = std::move(female_str);
                pronoun_slots_.push_back(std::move(slot));
            }
            if (len <= 40u && sv.find('\n') == std::string_view::npos && sv.find('{') == std::string_view::npos &&
                sv.find('<') == std::string_view::npos) {
                std::string low(sv.data(), sv.size());
                for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                if (low.find("kiss") != std::string::npos && low.find("cheek") != std::string::npos) {
                    CheekKissPromptSlot kslot{};
                    kslot.offset = start;
                    kslot.orig.assign(sv.data(), sv.size());
                    kslot.replacement = "Kiss";
                    cheek_kiss_prompt_slots_.push_back(std::move(kslot));
                }
            }
        }
        ++pos;
    }

    nax::Logger::instance().info(
        "Indexed %zu singular NPC chat prompt(s) and %zu CheekKiss prompt(s) in g_l10n_mgr heap pool (size=%u bytes).",
        pronoun_slots_.size(), cheek_kiss_prompt_slots_.size(), sz);
    for (size_t i = 0; i < pronoun_slots_.size() && i < 12u; ++i) {
        const auto& s = pronoun_slots_[i];
        nax::Logger::instance().info(
            "  Pronoun prompt[%zu]: '%s' -> M:'%s' / F:'%s'",
            i, s.orig.c_str(), s.male.c_str(), s.female.c_str());
    }
    for (size_t i = 0; i < cheek_kiss_prompt_slots_.size() && i < 8u; ++i) {
        const auto& s = cheek_kiss_prompt_slots_[i];
        nax::Logger::instance().info(
            "  CheekKiss prompt[%zu]: '%s' -> '%s'",
            i, s.orig.c_str(), s.replacement.c_str());
    }
    return !pronoun_slots_.empty();
}

void SpouseJobsBridge::apply_npc_pronoun_gender(NpcGender target_gender) noexcept {
    if (target_gender == active_prompt_gender_ || !l10n_pool_buf_ || pronoun_slots_.empty()) {
        return;
    }
    for (const auto& s : pronoun_slots_) {
        const std::string* src = &s.orig;
        if (target_gender == NpcGender::Male) src = &s.male;
        else if (target_gender == NpcGender::Female) src = &s.female;
        seh_write_l10n_slot(l10n_pool_buf_, l10n_pool_size_, s.offset, s.orig.size(), src->c_str(), src->size());
    }
    active_prompt_gender_ = target_gender;
}

void SpouseJobsBridge::apply_cheek_kiss_prompt_relabel(bool relabel) noexcept {
    if (relabel == cheek_kiss_prompts_relabeled_ || !l10n_pool_buf_ || cheek_kiss_prompt_slots_.empty()) {
        return;
    }
    for (const auto& s : cheek_kiss_prompt_slots_) {
        const std::string& src = relabel ? s.replacement : s.orig;
        seh_write_l10n_slot(l10n_pool_buf_, l10n_pool_size_, s.offset, s.orig.size(), src.c_str(), src.size());
    }
    cheek_kiss_prompts_relabeled_ = relabel;
}

void SpouseJobsBridge::restore_npc_pronouns() noexcept {
    apply_npc_pronoun_gender(NpcGender::Unknown);
    apply_cheek_kiss_prompt_relabel(false);
}

void SpouseJobsBridge::update_npc_pronouns(const SpouseJobsConfig& cfg, uint64_t /*now_ms*/) {
    const bool want_pronouns = cfg.enabled && cfg.fix_npc_pronouns;
    const bool want_kiss_relabel = cfg.enabled && cfg.enable_real_lip_kiss && cfg.relabel_cheek_kiss_prompt;
    if (!want_pronouns && !want_kiss_relabel) {
        restore_npc_pronouns();
        return;
    }
    if (!build_pronoun_slots_once() && cheek_kiss_prompt_slots_.empty()) {
        return;
    }
    apply_cheek_kiss_prompt_relabel(want_kiss_relabel);
    if (!want_pronouns) {
        apply_npc_pronoun_gender(NpcGender::Unknown);
        return;
    }
    NpcGender desired = NpcGender::Unknown;
    uint16_t char_idx = kInvalidIndex16;
    // Match closest living NPC within 6.0 meters (1.0f = 1.0 meter in world units).
    if (!seh_probe_closest_npc_gender(syms_, 6.0f * 6.0f, desired, char_idx)) {
        return;
    }
    if (desired != active_prompt_gender_) {
        apply_npc_pronoun_gender(desired);
        static bool s_logged_first_pronoun_switch = false;
        if (!s_logged_first_pronoun_switch && desired != NpcGender::Unknown) {
            s_logged_first_pronoun_switch = true;
            const char* glabel = (desired == NpcGender::Female) ? "Female (her/she)" : "Male (him/he)";
            nax::Logger::instance().info("Dynamic NPC pronouns active (first switch: %s, charIdx=%u, %zu prompts).",
                glabel, static_cast<unsigned>(char_idx), pronoun_slots_.size());
        }
    }
}

namespace {

struct LiveMarriedSpouseInfo {
    const void* self_player = nullptr;
    const void* spouse_actor = nullptr;
    uint32_t spouse_actor_key = 0;
    uint16_t spouse_char_idx = kInvalidIndex16;
    float dist_sq = 0.0f;
};

bool seh_find_live_married_spouse(
    const ResolvedSpouseSymbols& syms,
    float max_dist_sq,
    LiveMarriedSpouseInfo& out) noexcept {
    out = LiveMarriedSpouseInfo{};
    __try {
        RawPlayerState ps{};
        if (!seh_read_player_state(syms, ps) || !ps.ready || ps.self_char_idx == kInvalidIndex16) {
            return false;
        }
        if (!syms.g_game_client) return false;
        const auto* gc = reinterpret_cast<const uint8_t*>(*syms.g_game_client);
        if (!gc) return false;

        const auto* prox_holder = *reinterpret_cast<const uint8_t* const*>(gc + 0xC8);
        if (!prox_holder) return false;
        const auto* prox_list = *reinterpret_cast<const uint8_t* const*>(prox_holder);
        if (!prox_list || prox_list[syms.prox_ready_off] == 0) return false;
        const auto* entries = *reinterpret_cast<const uint8_t* const*>(prox_list + syms.prox_entries_off);
        const uint32_t count = *reinterpret_cast<const uint32_t*>(prox_list + syms.prox_count_off);
        if (!entries || count == 0 || count > 16384u) return false;

        for (uint32_t i = 0; i < count; ++i) {
            const uint8_t* pe = entries + static_cast<size_t>(i) * 0x28u;
            const auto* actor = *reinterpret_cast<const uint8_t* const*>(pe + 0x08);
            const float dist_sq = *reinterpret_cast<const float*>(pe + 0x20);
            if (!(dist_sq >= 0.0f)) continue;
            if (dist_sq > max_dist_sq) continue;
            if (!actor || actor == ps.self_player) continue;

            const uint32_t akey = *reinterpret_cast<const uint32_t*>(actor + 0x60);
            if (akey == 0 || akey == ps.self_actor_key) continue;
            const auto* info = *reinterpret_cast<const uint8_t* const*>(actor + 0x88);
            const auto* comps = *reinterpret_cast<const uint8_t* const*>(actor + 0x68);
            if (!info || !comps) continue;
            const uint8_t atype = info[1];
            if (atype == kActorTypeGimmick || atype == 0 || atype == 1) continue;

            const auto* status_comp = *reinterpret_cast<const uint8_t* const*>(comps + 0x20);
            if (!status_comp || status_comp[0x293] != 0) continue; // Dead.
            const uint16_t cidx = *reinterpret_cast<const uint16_t*>(status_comp + 0x30);
            if (cidx == kInvalidIndex16) continue;
            // Verified in seh_probe_loaded_npc: npc_id lives at status_comp + 0x28 -> +0x28.
            const auto* status_sub = *reinterpret_cast<const uint8_t* const*>(status_comp + 0x28);
            if (!status_sub) continue;
            const uint32_t npc_id = *reinterpret_cast<const uint32_t*>(status_sub + 0x28);
            if (npc_id == 0) continue;

            bool found_lt = false;
            uint8_t marital_state = 0;
            if (!seh_query_marital_state(syms, ps.self_player, ps.self_comps, ps.self_char_idx, npc_id,
                    found_lt, marital_state)) {
                continue;
            }
            if (!found_lt || !is_marital_state_married(marital_state)) {
                continue;
            }

            out.self_player = ps.self_player;
            out.spouse_actor = actor;
            out.spouse_actor_key = akey;
            out.spouse_char_idx = cidx;
            out.dist_sq = dist_sq;
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_ai_dialog_type_count(const ResolvedSpouseSymbols& syms, uint32_t& out_count) noexcept {
    out_count = 0;
    __try {
        if (!syms.g_ai_dialog_type_mgr) return false;
        const auto* mgr = reinterpret_cast<const uint8_t*>(*syms.g_ai_dialog_type_mgr);
        if (!mgr) return false;
        const uint32_t cnt = *reinterpret_cast<const uint32_t*>(mgr + 0x20);
        if (cnt == 0 || cnt > 4096u) return false;
        out_count = cnt;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_ai_dialog_type_name(const ResolvedSpouseSymbols& syms, uint16_t type_idx, char* buf, size_t buf_cap, size_t& out_len) noexcept {
    out_len = 0;
    __try {
        if (!syms.g_ai_dialog_type_mgr || !buf || buf_cap < 2) return false;
        const auto* mgr = reinterpret_cast<const uint8_t*>(*syms.g_ai_dialog_type_mgr);
        if (!mgr) return false;
        const auto* arr = *reinterpret_cast<const uint8_t* const*>(mgr + 0x18);
        const uint32_t cnt = *reinterpret_cast<const uint32_t*>(mgr + 0x20);
        if (!arr || type_idx >= cnt) return false;
        // Verified at 0x8C8E8D..0x8C8EA7: slot = arr + idx * 0x30, slot + 0x08 holds pa::String pointer.
        const uint8_t* slot = arr + static_cast<size_t>(type_idx) * 0x30u;
        const auto* str_obj = *reinterpret_cast<const uint8_t* const*>(slot + 0x08);
        if (!str_obj) return false;
        return seh_read_pa_string(str_obj, buf, buf_cap, out_len);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_probe_ai_dialog_type_entries(
    const ResolvedSpouseSymbols& syms,
    const void* self_player,
    const void* spouse_actor,
    uint16_t type_idx,
    uint32_t& out_entry_count) noexcept {
    out_entry_count = 0;
    __try {
        if (!syms.can_play_native_voice_barks() || !self_player || !spouse_actor) return false;
        // Verified at 0x007B5B1A..0x007B5B24: g_world_mgr -> WorldManager* -> +0x08 -> +0x190 (AIDialogManager).
        const auto* const* wm_holder = reinterpret_cast<const uint8_t* const*>(*syms.g_world_mgr);
        if (!wm_holder || reinterpret_cast<uintptr_t>(wm_holder) < 0x10000u) return false;
        const auto* wm = *wm_holder;
        if (!wm || reinterpret_cast<uintptr_t>(wm) < 0x10000u) return false;
        const auto* world_inner = *reinterpret_cast<const uint8_t* const*>(wm + 0x08);
        if (!world_inner || reinterpret_cast<uintptr_t>(world_inner) < 0x10000u) return false;
        void* ai_dialog_mgr = *reinterpret_cast<void* const*>(world_inner + 0x190);
        if (!ai_dialog_mgr) return false;

        auto fn_find = reinterpret_cast<FnFindAiDialogEntries>(syms.fn_find_ai_dialog_entries);
        uint32_t group_id = 0xFFFFFFFFu;
        const AiDialogEntryVec* vec = fn_find(ai_dialog_mgr, self_player, spouse_actor, type_idx, &group_id);
        if (!vec || !vec->data || vec->count == 0 || vec->count > 1024u) {
            group_id = 0xFFFFFFFFu;
            vec = fn_find(ai_dialog_mgr, nullptr, spouse_actor, type_idx, &group_id);
        }
        if (!vec || !vec->data || vec->count == 0 || vec->count > 1024u) {
            return false;
        }
        out_entry_count = vec->count;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_play_native_ai_dialog(
    const ResolvedSpouseSymbols& syms,
    const void* self_player,
    const void* spouse_actor,
    uint32_t spouse_actor_key,
    uint16_t type_idx,
    uint32_t cursor) noexcept {
    __try {
        if (!syms.can_play_native_voice_barks() || !self_player || !spouse_actor || spouse_actor_key == 0) {
            return false;
        }
        const auto* const* wm_holder = reinterpret_cast<const uint8_t* const*>(*syms.g_world_mgr);
        if (!wm_holder || reinterpret_cast<uintptr_t>(wm_holder) < 0x10000u) return false;
        const auto* wm = *wm_holder;
        if (!wm || reinterpret_cast<uintptr_t>(wm) < 0x10000u) return false;
        const auto* world_inner = *reinterpret_cast<const uint8_t* const*>(wm + 0x08);
        if (!world_inner || reinterpret_cast<uintptr_t>(world_inner) < 0x10000u) return false;
        void* ai_dialog_mgr = *reinterpret_cast<void* const*>(world_inner + 0x190);
        if (!ai_dialog_mgr) return false;

        const auto* gc = reinterpret_cast<const uint8_t*>(*syms.g_game_client);
        if (!gc) return false;
        const auto* gc_sub = *reinterpret_cast<const uint8_t* const*>(gc + 0x20);
        if (!gc_sub) return false;
        void* ai_dialog_player = *reinterpret_cast<void* const*>(gc_sub + 0x1228);
        if (!ai_dialog_player) return false;

        auto fn_find = reinterpret_cast<FnFindAiDialogEntries>(syms.fn_find_ai_dialog_entries);
        uint32_t group_id = 0xFFFFFFFFu;
        const AiDialogEntryVec* vec = fn_find(ai_dialog_mgr, self_player, spouse_actor, type_idx, &group_id);
        if (!vec || !vec->data || vec->count == 0 || vec->count > 1024u) {
            group_id = 0xFFFFFFFFu;
            vec = fn_find(ai_dialog_mgr, nullptr, spouse_actor, type_idx, &group_id);
        }
        if (!vec || !vec->data || vec->count == 0 || vec->count > 1024u) {
            return false;
        }

        const uint32_t chosen = cursor % vec->count;
        AiDialogEntryVec single_view{};
        single_view.data = vec->data + static_cast<size_t>(chosen) * 64u;
        single_view.count = 1u;

        // Verified at 0x641820..0x641833 & 0x7B5BC5..0x7B5C13: arg5 points to outer->{inner, 0} where inner->{data, 0}.
        uint64_t dummy_speaker_buf[2] = {};
        AiDialogSpeakerInner inner{};
        inner.data = dummy_speaker_buf;
        inner.count = 0;
        AiDialogSpeakerOuter outer{};
        outer.first = &inner;
        outer.second = 0;

        uint32_t actor_key_copy = spouse_actor_key;
        auto fn_play = reinterpret_cast<FnPlayAiDialog>(syms.fn_play_ai_dialog);
        fn_play(ai_dialog_player, type_idx, group_id, &single_view, &outer, &actor_key_copy, 5u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool get_file_mtime_local(const std::wstring& path, FILETIME& out_ft) noexcept {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
        return false;
    }
    out_ft = fad.ftLastWriteTime;
    return true;
}

std::string format_speaker_display_name(const std::string& raw_char_name, bool is_witch_spouse) {
    if (raw_char_name.empty()) {
        return is_witch_spouse ? "Witch Spouse" : "Spouse";
    }
    if (is_witch_spouse) {
        const WitchSchool ws = classify_witch_school(raw_char_name, "");
        if (ws == WitchSchool::Power) return "Areciel";
        if (ws == WitchSchool::Wisdom) return "Elowen";
        if (ws == WitchSchool::Goodness) return "Bari";
        if (ws == WitchSchool::Modesty) return "Lyseleah";
    }
    // If the engine name is an internal identifier with underscores (e.g. Npc_Hernand_Witch_01),
    // show a clean readable speaker title instead of raw asset tokens.
    if (raw_char_name.find('_') != std::string::npos) {
        return is_witch_spouse ? "Wife (Witch)" : "Wife";
    }
    return raw_char_name;
}

} // namespace

void SpouseJobsBridge::init_banter(const std::wstring& banter_ini_path) {
    // Eagerly construct the voice player on the simulation thread before any IPoseModifier hooks attach.
    (void)spouse_voice_player();
    banter_ini_path_ = banter_ini_path;
    voices_dir_.clear();
    const size_t slash = banter_ini_path_.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        voices_dir_ = banter_ini_path_.substr(0, slash + 1) + L"NaxSpouseVoices";
    } else {
        voices_dir_ = L"NaxSpouseVoices";
    }
    BanterPack pack{};
    bool created = false;
    load_or_create_banter_pack(banter_ini_path_, pack, created);
    get_file_mtime_local(banter_ini_path_, banter_ini_mtime_);
    banter_scheduler_.set_pack(std::move(pack));
    banter_overlay_.start();
    nax::Logger::instance().info(
        "Banter engine ready (%s NaxSpouseBanter.ini, %zu sections, nativeVoiceBarks=%d, voicePacksDir=%ls).",
        created ? "created default" : "loaded",
        banter_scheduler_.pack().sections.size(),
        syms_.can_play_native_voice_barks() ? 1 : 0,
        voices_dir_.c_str());
}

void SpouseJobsBridge::reload_banter_if_changed(uint64_t now_ms) {
    if (banter_ini_path_.empty()) {
        return;
    }
    if (last_banter_reload_check_ms_ != 0 && now_ms >= last_banter_reload_check_ms_ &&
        (now_ms - last_banter_reload_check_ms_) < 1000u) {
        return;
    }
    last_banter_reload_check_ms_ = now_ms;

    FILETIME ft{};
    if (!get_file_mtime_local(banter_ini_path_, ft)) {
        return;
    }
    if (ft.dwLowDateTime == banter_ini_mtime_.dwLowDateTime &&
        ft.dwHighDateTime == banter_ini_mtime_.dwHighDateTime) {
        return;
    }
    BanterPack reloaded{};
    if (reload_banter_pack(banter_ini_path_, reloaded)) {
        banter_ini_mtime_ = ft;
        banter_scheduler_.set_pack(std::move(reloaded));
        nax::Logger::instance().info("Hot-reloaded NaxSpouseBanter.ini (%zu sections).",
            banter_scheduler_.pack().sections.size());
    }
}

void SpouseJobsBridge::clear_banter_overlay() noexcept {
    banter_overlay_.clear();
}

void SpouseJobsBridge::shutdown_banter_ui() noexcept {
    spouse_voice_player().stop();
    banter_overlay_.shutdown();
}

void SpouseJobsBridge::probe_spouse_native_dialog_types_once(
    const void* self_player,
    const void* spouse_actor,
    uint16_t spouse_char_idx) {
    if (!syms_.can_play_native_voice_barks() || spouse_char_idx == kInvalidIndex16) {
        return;
    }
    if (native_dialog_pool_.probed_char_idx == spouse_char_idx) {
        return;
    }
    native_dialog_pool_ = NativeDialogTypePool{};
    native_dialog_pool_.probed_char_idx = spouse_char_idx;

    uint32_t type_count = 0;
    if (!seh_read_ai_dialog_type_count(syms_, type_count)) {
        return;
    }

    for (uint32_t i = 0; i < type_count; ++i) {
        uint32_t entry_cnt = 0;
        if (!seh_probe_ai_dialog_type_entries(syms_, self_player, spouse_actor, static_cast<uint16_t>(i), entry_cnt)) {
            continue;
        }
        native_dialog_pool_.all_available.push_back(static_cast<uint16_t>(i));
        char name_buf[128] = {};
        size_t name_len = 0;
        std::string_view type_name;
        if (seh_read_ai_dialog_type_name(syms_, static_cast<uint16_t>(i), name_buf, sizeof(name_buf), name_len) && name_len > 0) {
            type_name = std::string_view(name_buf, name_len);
            const BanterEvent bucket = classify_native_dialog_type_name(type_name);
            if (bucket != BanterEvent::Count) {
                native_dialog_pool_.by_event[static_cast<size_t>(bucket)].push_back(static_cast<uint16_t>(i));
            }
        }
        if (native_dialog_pool_.all_available.size() <= 12u) {
            nax::Logger::instance().info(
                "Banter native voice probe: charIdx=%u AIDialogType[%u]='%.*s' (%u recorded lines).",
                static_cast<unsigned>(spouse_char_idx),
                i,
                static_cast<int>(type_name.size()),
                type_name.empty() ? "<unnamed>" : type_name.data(),
                entry_cnt);
        }
    }
    nax::Logger::instance().info(
        "Banter native voice probe complete for charIdx=%u: %zu AIDialogType buckets have recorded voice lines.",
        static_cast<unsigned>(spouse_char_idx),
        native_dialog_pool_.all_available.size());
}

bool SpouseJobsBridge::fire_spouse_banter(
    BanterEvent ev,
    const SpouseJobsConfig& cfg,
    uint64_t now_ms,
    bool force_ignore_cooldown) {
    if (!cfg.enabled || !cfg.enable_banter) {
        return false;
    }
    if (is_cutscene_or_dialogue_suppressed(now_ms, !force_ignore_cooldown)) {
        return false;
    }
    if (!cfg.enable_native_voice_barks && !cfg.enable_custom_banter) {
        return false;
    }
    if (!force_ignore_cooldown && !banter_scheduler_.can_trigger(ev, now_ms, cfg.banter_cooldown_seconds)) {
        return false;
    }

    // Require married spouse to be alive and nearby (22m proximity list, with direct actor_mgr fallback
    // matching update_wardrobe so freshly summoned or indoor spouses still respond to Speak Banter).
    LiveMarriedSpouseInfo spouse{};
    bool found_spouse = seh_find_live_married_spouse(syms_, 22.0f * 22.0f, spouse);
    if (!found_spouse) {
        RawPlayerState ps{};
        if (seh_read_player_state(syms_, ps) && ps.ready && ps.self_char_idx != kInvalidIndex16) {
            const auto* misc_comp = seh_read_misc_comp_ptr(ps.self_comps);
            bool married = false;
            uint32_t npc_id = 0;
            uint32_t sp_key = 0;
            if (misc_comp && seh_query_active_spouse_locked(syms_, reinterpret_cast<const uint8_t*>(ps.self_player),
                    misc_comp, ps.self_char_idx, married, npc_id, sp_key) && married && sp_key != 0) {
                uint8_t* const* actors = nullptr;
                uint32_t actor_cnt = 0;
                if (seh_get_actor_container(ps.actor_mgr, actors, actor_cnt)) {
                    const uint8_t* sp_actor = seh_find_client_actor_by_key(actors, actor_cnt, sp_key);
                    uint16_t sp_cidx = kInvalidIndex16;
                    if (sp_actor && seh_read_client_actor_char_idx(sp_actor, sp_cidx)) {
                        spouse.self_player = ps.self_player;
                        spouse.spouse_actor = sp_actor;
                        spouse.spouse_actor_key = sp_key;
                        spouse.spouse_char_idx = sp_cidx;
                        found_spouse = true;
                    }
                }
            }
        }
    }
    if (!found_spouse) {
        if (force_ignore_cooldown) {
            nax::Logger::instance().info(
                "SpouseBanter [%s]: no live married spouse found nearby or in actor_mgr.",
                banter_event_key(ev));
        }
        return false;
    }

    std::string raw_name;
    bool is_witch = false;
    const auto cit = catalog_by_char_idx_.find(spouse.spouse_char_idx);
    if (cit != catalog_by_char_idx_.end()) {
        raw_name = catalog_[cit->second].char_name;
        is_witch = catalog_[cit->second].is_witch_store;
    }

    const uint64_t seed = now_ms ^ (banter_rng_counter_++ * 0x9E3779B97F4A7C15ull);
    bool played_voice = false;
    bool played_custom_voice = false;
    bool showed_custom = false;
    uint32_t custom_wav_ms = 0;

    // 1. Optional custom voiced banter pack (.wav in NaxSpouseVoices\): takes priority over generic vanilla barks
    // whenever a matching .wav clip exists for this spouse/event, pairing spoken audio + subtitle + real-time lip-sync.
    BanterSelection pre_sel{};
    bool have_pre_sel = false;
    const SpouseEmotion live_emo = cfg.enable_companion_mind ? last_mind_emotion_ : SpouseEmotion::Calm;
    const bool use_mood_banter = cfg.enable_companion_mind;
    if (cfg.enable_custom_banter && cfg.enable_custom_voice_packs && cfg.custom_voice_volume_percent > 0u) {
        pre_sel = banter_scheduler_.pick_line(
            ev, spouse.spouse_char_idx, raw_name, is_witch, spouse_following_, seed, live_emo, use_mood_banter);
        have_pre_sel = pre_sel.valid;
        if (pre_sel.valid) {
            std::wstring wav_path = resolve_banter_voice_wav_path(
                voices_dir_,
                pre_sel.effective_event,
                pre_sel.line_index,
                pre_sel.text,
                spouse.spouse_char_idx,
                raw_name,
                is_witch,
                pre_sel.used_mood_variant,
                spouse_emotion_name(pre_sel.used_emotion));
            // If Companion Mind picked a text-only mood variant without a mood-specific WAV clip, check whether
            // the base banter pool has a voiced WAV clip so subtitle text and spoken audio stay 100% coherent.
            BanterSelection voiced_sel = pre_sel;
            if (wav_path.empty() && pre_sel.used_mood_variant) {
                const BanterSelection base_sel = banter_scheduler_.pick_line(
                    ev, spouse.spouse_char_idx, raw_name, is_witch, spouse_following_, seed, live_emo, false);
                if (base_sel.valid) {
                    const std::wstring base_wav = resolve_banter_voice_wav_path(
                        voices_dir_,
                        base_sel.effective_event,
                        base_sel.line_index,
                        base_sel.text,
                        spouse.spouse_char_idx,
                        raw_name,
                        is_witch,
                        false,
                        nullptr);
                    if (!base_wav.empty()) {
                        wav_path = base_wav;
                        voiced_sel = base_sel;
                    }
                }
            }
            if (!wav_path.empty() &&
                spouse_voice_player().play_wav_file(wav_path, cfg.custom_voice_volume_percent, now_ms, custom_wav_ms)) {
                played_custom_voice = true;
                const uint32_t reading_ms = BanterScheduler::compute_display_duration_ms(
                    voiced_sel.text, cfg.banter_subtitle_duration_seconds);
                const uint32_t dur_ms = std::clamp<uint32_t>(
                    std::max<uint32_t>(reading_ms, custom_wav_ms + 750u), 2500u, 20000u);
                const std::string speaker = format_speaker_display_name(raw_name, is_witch);
                banter_overlay_.show_line(
                    speaker,
                    voiced_sel.text,
                    dur_ms,
                    static_cast<uint8_t>(cfg.banter_subtitle_opacity),
                    cfg.banter_subtitle_bottom_offset_px);
                showed_custom = true;
            }
        }
    }

    // 2. Native vanilla voiced bark (real recorded voice lines via ClientAIDialogPlayer::play) when no custom voice clip played.
    // Never fire generic vanilla AIDialogType buckets on AffectionKiss: Crimson Desert has no romantic kiss voice bucket,
    // so generic Thank/CheerUp mentor lines ("There is still so much for you to learn") break immersion and fight kiss lips.
    if (!played_custom_voice && ev != BanterEvent::AffectionKiss &&
        cfg.enable_native_voice_barks && syms_.can_play_native_voice_barks()) {
        probe_spouse_native_dialog_types_once(spouse.self_player, spouse.spouse_actor, spouse.spouse_char_idx);
        const auto& preferred = native_dialog_pool_.by_event[static_cast<size_t>(ev)];
        const std::vector<uint16_t>& pool = !preferred.empty() ? preferred : native_dialog_pool_.all_available;
        if (!pool.empty()) {
            const uint16_t chosen_type = pool[static_cast<size_t>(seed % pool.size())];
            played_voice = seh_play_native_ai_dialog(
                syms_,
                spouse.self_player,
                spouse.spouse_actor,
                spouse.spouse_actor_key,
                chosen_type,
                native_dialog_pool_.last_entry_cursor++);
        }
    }

    // 3. Custom Panam-style situational banter line in click-through dark subtitle bar (text-only fallback).
    // Suppress custom text whenever a native voiced bark played so two different dialogues never appear at once.
    if (played_voice) {
        banter_overlay_.clear();
    } else if (!showed_custom && cfg.enable_custom_banter) {
        const BanterSelection sel = have_pre_sel
            ? pre_sel
            : banter_scheduler_.pick_line(
                ev, spouse.spouse_char_idx, raw_name, is_witch, spouse_following_, seed, live_emo, use_mood_banter);
        if (sel.valid) {
            const uint32_t dur_ms = BanterScheduler::compute_display_duration_ms(
                sel.text, cfg.banter_subtitle_duration_seconds);
            const std::string speaker = format_speaker_display_name(raw_name, is_witch);
            banter_overlay_.show_line(
                speaker,
                sel.text,
                dur_ms,
                static_cast<uint8_t>(cfg.banter_subtitle_opacity),
                cfg.banter_subtitle_bottom_offset_px);
            showed_custom = true;
        }
    }

    if (played_voice || played_custom_voice || showed_custom) {
        banter_scheduler_.mark_triggered(ev, now_ms);
        nax::Logger::instance().info(
            "SpouseBanter [%s]: charIdx=%u witch=%d voice=%d customVoice=%d custom=%d (wav=%ums).",
            banter_event_key(ev),
            static_cast<unsigned>(spouse.spouse_char_idx),
            is_witch ? 1 : 0,
            played_voice ? 1 : 0,
            played_custom_voice ? 1 : 0,
            showed_custom ? 1 : 0,
            static_cast<unsigned>(custom_wav_ms));
        return true;
    }
    return false;
}

void SpouseJobsBridge::update_banter(const SpouseJobsConfig& cfg, uint64_t now_ms) {
    if (!cfg.enabled || !cfg.enable_banter) {
        spouse_voice_player().stop();
        pending_summon_banter_ = false;
        pending_kiss_banter_ = false;
        banter_overlay_.clear();
        return;
    }
    if (cutscene_suppressed_) {
        banter_overlay_.clear();
        return;
    }
    if (is_cutscene_or_dialogue_suppressed(now_ms, true)) {
        return;
    }
    reload_banter_if_changed(now_ms);

    // 1. Fire deferred Summon banter once the summoned spouse actor finishes spawning into the world.
    if (pending_summon_banter_ && now_ms >= pending_summon_banter_after_ms_) {
        if (fire_spouse_banter(BanterEvent::Summon, cfg, now_ms, true)) {
            pending_summon_banter_ = false;
            return;
        }
        if (now_ms >= pending_summon_banter_after_ms_ + 4000u) {
            pending_summon_banter_ = false;
        }
    }

    // 1b. Fire deferred romantic post-kiss banter right as lips part, and keep ambient chatter quiet during an active kiss.
    if (pending_kiss_banter_ && now_ms >= pending_kiss_banter_after_ms_) {
        pending_kiss_banter_ = false;
        fire_spouse_banter(BanterEvent::AffectionKiss, cfg, now_ms, false);
        return;
    }
    if (is_lip_kiss_active()) {
        return;
    }

    // 2. Check proximity to married spouse for Greeting (approach) and ambient IdleFollow / IdleHome chatter.
    LiveMarriedSpouseInfo spouse{};
    if (!seh_find_live_married_spouse(syms_, 24.0f * 24.0f, spouse)) {
        spouse_was_near_for_greeting_ = false;
        return;
    }

    constexpr float kGreetEnterDistSq = 6.0f * 6.0f;    // 6.0 meters
    constexpr float kGreetResetDistSq = 18.0f * 18.0f;  // 18.0 meters
    constexpr float kIdleFollowDistSq = 14.0f * 14.0f;  // 14.0 meters
    constexpr float kIdleHomeDistSq = 8.0f * 8.0f;      // 8.0 meters

    if (spouse.dist_sq > kGreetResetDistSq) {
        spouse_was_near_for_greeting_ = false;
        return;
    }

    if (!spouse_was_near_for_greeting_ && spouse.dist_sq <= kGreetEnterDistSq) {
        spouse_was_near_for_greeting_ = true;
        if (fire_spouse_banter(BanterEvent::Greeting, cfg, now_ms)) {
            return;
        }
    }

    if (banter_scheduler_.is_idle_due(now_ms, cfg.idle_banter_interval_seconds)) {
        if (spouse_following_ && spouse.dist_sq <= kIdleFollowDistSq) {
            fire_spouse_banter(BanterEvent::IdleFollow, cfg, now_ms);
        } else if (!spouse_following_ && spouse.dist_sq <= kIdleHomeDistSq) {
            fire_spouse_banter(BanterEvent::IdleHome, cfg, now_ms);
        }
    }
}

bool SpouseJobsBridge::trigger_manual_banter(const SpouseJobsConfig& cfg, uint64_t now_ms) {
    return fire_spouse_banter(BanterEvent::ManualBanter, cfg, now_ms, true);
}

// ============================================================================
// v1.6.0 Native Spouse Wardrobe & Outfit Customization (zero code patches)
// ============================================================================
namespace {

bool seh_read_pa_payload_cstr(const uint8_t* payload, char* buf, size_t buf_cap, size_t& out_len) noexcept {
    out_len = 0;
    if (!payload || !buf || buf_cap < 2) {
        return false;
    }
    buf[0] = '\0';
    __try {
        if (reinterpret_cast<uintptr_t>(payload) < 0x10000u) {
            return false;
        }
        const char* p = *reinterpret_cast<const char* const*>(payload + 0x00);
        if (!p || reinterpret_cast<uintptr_t>(p) < 0x10000u) {
            return false;
        }
        const uint32_t raw_len = *reinterpret_cast<const uint32_t*>(payload + 0x08);
        size_t len = 0;
        if (raw_len == 0xFFFFFFFFu) {
            while (len + 1 < buf_cap && len < 256u && p[len] != '\0') {
                ++len;
            }
        } else {
            if (raw_len == 0 || raw_len > 512u) {
                return false;
            }
            len = (raw_len < buf_cap - 1) ? static_cast<size_t>(raw_len) : (buf_cap - 1);
        }
        if (len == 0) {
            return false;
        }
        std::memcpy(buf, p, len);
        buf[len] = '\0';
        out_len = len;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        buf[0] = '\0';
        out_len = 0;
        return false;
    }
}

bool seh_resolve_actor_part_mgr(const void* client_actor, void*& out_part_mgr) noexcept {
    out_part_mgr = nullptr;
    if (!client_actor) {
        return false;
    }
    __try {
        const auto* actor = reinterpret_cast<const uint8_t*>(client_actor);
        const auto* comps = *reinterpret_cast<const uint8_t* const*>(actor + 0x68);
        if (!comps || reinterpret_cast<uintptr_t>(comps) < 0x10000u) return false;
        const auto* scene_comp = *reinterpret_cast<const uint8_t* const*>(comps + 0x40);
        if (!scene_comp || reinterpret_cast<uintptr_t>(scene_comp) < 0x10000u) return false;
        const auto* scene_wrap = *reinterpret_cast<const uint8_t* const*>(scene_comp + 0x130);
        if (!scene_wrap || reinterpret_cast<uintptr_t>(scene_wrap) < 0x10000u) return false;
        const auto* scene_ptr = *reinterpret_cast<const uint8_t* const*>(scene_wrap);
        if (!scene_ptr || reinterpret_cast<uintptr_t>(scene_ptr) < 0x10000u) return false;
        const auto* scene_obj = *reinterpret_cast<const uint8_t* const*>(scene_ptr + 0x08);
        if (!scene_obj || reinterpret_cast<uintptr_t>(scene_obj) < 0x10000u) return false;
        void* part_mgr = *reinterpret_cast<void* const*>(scene_obj + 0xB0);
        if (!part_mgr || reinterpret_cast<uintptr_t>(part_mgr) < 0x10000u) return false;
        out_part_mgr = part_mgr;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_part_mgr = nullptr;
        return false;
    }
}

struct RawAttachedPart {
    void* pa_str = nullptr;
    uint32_t engine_slot_id = 0xFFFFFFFFu;
    char name[160] = {};
};

constexpr size_t kMaxAttachedPartsRead = 128u;

bool seh_read_attached_parts(const void* part_mgr, RawAttachedPart* out_arr, size_t max_arr, size_t& out_count) noexcept {
    out_count = 0;
    if (!part_mgr || !out_arr || max_arr == 0) {
        return false;
    }
    __try {
        const auto* pm = reinterpret_cast<const uint8_t*>(part_mgr);
        const auto* arr = *reinterpret_cast<const uint8_t* const*>(pm + 0x58);
        const uint32_t cnt = *reinterpret_cast<const uint32_t*>(pm + 0x60);
        if (!arr || cnt == 0 || cnt > 256u) {
            return (cnt == 0);
        }
        for (uint32_t i = 0; i < cnt && out_count < max_arr; ++i) {
            const uint8_t* slot = arr + static_cast<size_t>(i) * 0x10u;
            const uint32_t engine_slot_id = *reinterpret_cast<const uint32_t*>(slot + 0x00);
            const auto* attached = *reinterpret_cast<const uint8_t* const*>(slot + 0x08);
            if (!attached || reinterpret_cast<uintptr_t>(attached) < 0x10000u) continue;
            const auto* pa_str = *reinterpret_cast<const uint8_t* const*>(attached + 0x40);
            if (!pa_str || reinterpret_cast<uintptr_t>(pa_str) < 0x10000u) continue;
            size_t len = 0;
            RawAttachedPart item{};
            if (seh_read_pa_payload_cstr(pa_str, item.name, sizeof(item.name), len) && len > 0) {
                item.pa_str = const_cast<uint8_t*>(pa_str);
                item.engine_slot_id = engine_slot_id;
                out_arr[out_count++] = item;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_count = 0;
        return false;
    }
}

struct RawAppearanceMapHeader {
    uint32_t bucket_count = 0;
    uint32_t entry_count = 0;
    const uint8_t* buckets = nullptr;
    const uint8_t* const* entries = nullptr;
};

bool seh_read_appearance_part_map(const ResolvedSpouseSymbols& syms, RawAppearanceMapHeader& out) noexcept {
    out = RawAppearanceMapHeader{};
    if (!syms.g_appearance_mgr) {
        return false;
    }
    __try {
        // Verified at 0x30FEA98: mov rax,[g_appearance_mgr]; mov r8,[rax]; mov rdx,[r8+0x40068]; lea rcx,[rdx+0x50].
        const auto* mgr_holder = reinterpret_cast<const uint8_t* const*>(*syms.g_appearance_mgr);
        if (!mgr_holder || reinterpret_cast<uintptr_t>(mgr_holder) < 0x10000u) return false;
        const auto* app_inst = *mgr_holder;
        if (!app_inst || reinterpret_cast<uintptr_t>(app_inst) < 0x10000u) return false;
        const auto* loader = *reinterpret_cast<const uint8_t* const*>(app_inst + 0x40068);
        if (!loader || reinterpret_cast<uintptr_t>(loader) < 0x10000u) return false;
        const uint8_t* map = loader + 0x50;
        const uint32_t bcnt = *reinterpret_cast<const uint32_t*>(map + 0x00);
        const uint32_t ecnt = *reinterpret_cast<const uint32_t*>(map + 0x04);
        const auto* buckets = *reinterpret_cast<const uint8_t* const*>(map + 0x10);
        const auto* entries = *reinterpret_cast<const uint8_t* const* const*>(map + 0x18);
        if (bcnt == 0 || bcnt > 262144u || ecnt == 0 || ecnt > 131072u || !buckets || !entries) {
            return false;
        }
        out.bucket_count = bcnt;
        out.entry_count = ecnt;
        out.buckets = buckets;
        out.entries = entries;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = RawAppearanceMapHeader{};
        return false;
    }
}

bool seh_read_part_map_entry(
    const RawAppearanceMapHeader& map,
    uint32_t bucket_idx,
    uint32_t sub_idx,
    uint32_t& out_bucket_len,
    void*& out_pa_str,
    std::array<uint32_t, kMaxPartEngineSlots>& out_slot_ids,
    uint8_t& out_slot_id_cnt,
    char* out_name,
    size_t out_name_cap) noexcept {
    out_bucket_len = 0;
    out_pa_str = nullptr;
    out_slot_ids.fill(0xFFFFFFFFu);
    out_slot_id_cnt = 0;
    if (out_name && out_name_cap > 0) out_name[0] = '\0';
    __try {
        const uint8_t* bucket = map.buckets + static_cast<size_t>(bucket_idx) * 0x100u;
        const uint32_t len = *reinterpret_cast<const uint32_t*>(bucket + 0x00);
        if (len > 31u) return false;
        out_bucket_len = len;
        if (sub_idx >= len) return false;
        const uint32_t entry_idx = *reinterpret_cast<const uint32_t*>(bucket + 0x08 + static_cast<size_t>(sub_idx) * 8u + 0x04);
        if (entry_idx >= map.entry_count) return false;
        const uint8_t* node = map.entries[entry_idx];
        if (!node || reinterpret_cast<uintptr_t>(node) < 0x10000u) return false;
        const auto* pa_str = *reinterpret_cast<const uint8_t* const*>(node + 0x08);
        if (!pa_str || reinterpret_cast<uintptr_t>(pa_str) < 0x10000u) return false;
        size_t slen = 0;
        if (!seh_read_pa_payload_cstr(pa_str, out_name, out_name_cap, slen) || slen == 0) {
            return false;
        }
        // Verified at 0x03100778..0x031007D9: node+0x10 -> PartPrefabHolder{ uint8_t* sub_arr (+0x00), uint32_t sub_cnt (+0x08) },
        // where each 8-byte sub-entry holds uint32_t part_slot_id at +0x00 (dresses occupy 2+ slots).
        const auto* holder = *reinterpret_cast<const uint8_t* const*>(node + 0x10);
        if (holder && reinterpret_cast<uintptr_t>(holder) >= 0x10000u) {
            const auto* sub_arr = *reinterpret_cast<const uint8_t* const*>(holder + 0x00);
            const uint32_t sub_cnt = *reinterpret_cast<const uint32_t*>(holder + 0x08);
            if (sub_arr && reinterpret_cast<uintptr_t>(sub_arr) >= 0x10000u && sub_cnt > 0u && sub_cnt <= 64u) {
                const uint32_t take = std::min<uint32_t>(sub_cnt, static_cast<uint32_t>(kMaxPartEngineSlots));
                for (uint32_t k = 0; k < take; ++k) {
                    const uint32_t sid = *reinterpret_cast<const uint32_t*>(sub_arr + static_cast<size_t>(k) * 8u);
                    if (sid != 0xFFFFFFFFu) {
                        out_slot_ids[out_slot_id_cnt++] = sid;
                    }
                }
            }
        }
        out_pa_str = const_cast<uint8_t*>(pa_str);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_bucket_len = 0;
        out_pa_str = nullptr;
        out_slot_id_cnt = 0;
        if (out_name && out_name_cap > 0) out_name[0] = '\0';
        return false;
    }
}

static int seh_capture_exc_info(EXCEPTION_POINTERS* ep, uintptr_t mod_base, size_t img_size,
    uint32_t& out_code, uintptr_t& out_rva) noexcept {
    if (ep && ep->ExceptionRecord) {
        out_code = static_cast<uint32_t>(ep->ExceptionRecord->ExceptionCode);
        const uintptr_t addr = reinterpret_cast<uintptr_t>(ep->ExceptionRecord->ExceptionAddress);
        out_rva = (addr >= mod_base && addr < mod_base + img_size) ? (addr - mod_base) : addr;
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

bool seh_call_change_part_prefabs(
    const ResolvedSpouseSymbols& syms,
    void* part_mgr,
    const EngineRemovePartEntry* remove_arr,
    uint32_t remove_cnt,
    const EngineAddPartEntry* add_arr,
    uint32_t add_cnt,
    uint32_t& out_exc_code,
    uintptr_t& out_exc_rva,
    bool& out_tls_ok) noexcept {
    out_exc_code = 0;
    out_exc_rva = 0;
    out_tls_ok = has_valid_engine_tls();
    if (!part_mgr || syms.fn_change_part_prefabs == 0 || !out_tls_ok) {
        return false;
    }
    if (remove_cnt == 0 && add_cnt == 0) {
        return true;
    }
    __try {
        EnginePartSpan rem{};
        rem.data = (remove_cnt > 0) ? remove_arr : nullptr;
        rem.count = remove_cnt;
        EnginePartSpan add{};
        add.data = (add_cnt > 0) ? add_arr : nullptr;
        add.count = add_cnt;
        reinterpret_cast<FnChangePartPrefabs>(syms.fn_change_part_prefabs)(part_mgr, &rem, &add, 1u);
        return true;
    } __except (seh_capture_exc_info(GetExceptionInformation(), syms.module_base, syms.image_size, out_exc_code, out_exc_rva)) {
        return false;
    }
}

bool seh_read_char_gender_and_name(
    const ResolvedSpouseSymbols& syms,
    uint16_t char_idx,
    NpcGender& out_gender,
    char* out_name,
    size_t out_name_cap) noexcept {
    out_gender = NpcGender::Female;
    if (out_name && out_name_cap > 0) out_name[0] = '\0';
    if (char_idx == kInvalidIndex16 || !syms.g_char_info_mgr) {
        return false;
    }
    __try {
        InfoMgrView cview{};
        if (!seh_get_info_mgr_view(syms.g_char_info_mgr, cview) || char_idx >= cview.count) {
            return false;
        }
        uint32_t key = 0;
        const uint8_t* nm_obj = nullptr;
        uint8_t* ci = nullptr;
        if (!seh_read_info_entry(cview, char_idx, key, nm_obj, ci) || !ci) {
            return false;
        }
        const uint8_t g = ci[0x53];
        if (g == 1u) out_gender = NpcGender::Male;
        else if (g == 2u) out_gender = NpcGender::Female;
        else out_gender = NpcGender::Unknown;
        size_t len = 0;
        if (nm_obj && out_name && out_name_cap > 0) {
            seh_read_pa_string(nm_obj, out_name, out_name_cap, len);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool get_wardrobe_file_mtime(const std::wstring& path, FILETIME& out_ft) noexcept {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
        return false;
    }
    out_ft = fad.ftLastWriteTime;
    return true;
}

struct RawItemPartMeta {
    char display_name[128] = {};
    char icon_stem[128] = {};
    char part_names[32][128] = {};
    uint32_t part_count = 0;
};

using FnLocalStringGet = const char*(__fastcall*)(void* loc_str, int arg);

void extract_icon_stem_lower(const char* raw_path, char* out_buf, size_t out_cap) noexcept {
    if (!out_buf || out_cap == 0) return;
    out_buf[0] = '\0';
    if (!raw_path || raw_path[0] == '\0') return;
    const char* base = raw_path;
    for (const char* p = raw_path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    size_t len = 0;
    while (base[len] != '\0' && len + 1 < out_cap) {
        out_buf[len] = static_cast<char>(std::tolower(static_cast<unsigned char>(base[len])));
        ++len;
    }
    out_buf[len] = '\0';
    if (len >= 4 && std::memcmp(out_buf + len - 4, ".dds", 4) == 0) {
        out_buf[len - 4] = '\0';
    }
}

void copy_local_string_safe(const char* raw_ptr, char* out_buf, size_t out_cap) noexcept {
    if (!out_buf || out_cap < 2u) return;
    out_buf[0] = '\0';
    if (!raw_ptr || reinterpret_cast<uintptr_t>(raw_ptr) < 0x10000u) return;
    // Detect UTF-16LE fallback if byte 0 is printable ASCII and byte 1 is NUL while byte 2 is printable ASCII.
    const auto* u8 = reinterpret_cast<const uint8_t*>(raw_ptr);
    if (u8[0] >= 0x20u && u8[0] < 0x7Fu && u8[1] == 0u && u8[2] >= 0x20u && u8[2] < 0x7Fu) {
        const auto* w = reinterpret_cast<const wchar_t*>(raw_ptr);
        int wlen = 0;
        while (wlen < 120 && w[wlen] != L'\0') ++wlen;
        if (wlen > 0) {
            const int n = WideCharToMultiByte(CP_UTF8, 0, w, wlen, out_buf, static_cast<int>(out_cap - 1), nullptr, nullptr);
            if (n > 0) {
                out_buf[n] = '\0';
                return;
            }
        }
    }
    size_t len = 0;
    while (len + 1 < out_cap && raw_ptr[len] != '\0') {
        const unsigned char c = static_cast<unsigned char>(raw_ptr[len]);
        if (c < 0x20u && c != '\t') {
            out_buf[0] = '\0';
            return;
        }
        out_buf[len] = static_cast<char>(c);
        ++len;
    }
    out_buf[len] = '\0';
    while (len > 0 && (out_buf[len - 1] == ' ' || out_buf[len - 1] == '\t')) {
        out_buf[--len] = '\0';
    }
}

bool seh_read_item_info_part_meta(
    const ResolvedSpouseSymbols& syms,
    const InfoMgrView& item_view,
    const InfoMgrView& icon_view,
    const InfoMgrView& part_view,
    uint32_t item_idx,
    RawItemPartMeta& out) noexcept {
    out = RawItemPartMeta{};
    __try {
        uint32_t item_key = 0;
        const uint8_t* item_nm = nullptr;
        uint8_t* item_obj = nullptr;
        if (!seh_read_info_entry(item_view, item_idx, item_key, item_nm, item_obj) || !item_obj) {
            return false;
        }
        // ItemInfo + 0x108 -> vector*{ const uint32_t* ids (+0x00), uint32_t count (+0x08) } (verified at 0x02786303 & 0x0278A735).
        const auto* part_vec = *reinterpret_cast<const uint8_t* const*>(item_obj + 0x108);
        if (!part_vec || reinterpret_cast<uintptr_t>(part_vec) < 0x10000u) {
            return false;
        }
        const auto* ids = *reinterpret_cast<const uint32_t* const*>(part_vec + 0x00);
        const uint32_t id_cnt = *reinterpret_cast<const uint32_t*>(part_vec + 0x08);
        if (!ids || reinterpret_cast<uintptr_t>(ids) < 0x10000u || id_cnt == 0u || id_cnt > 128u) {
            return false;
        }

        auto append_part_name = [&](const char* candidate) {
            if (!candidate || candidate[0] == '\0' || out.part_count >= 32u) return;
            for (uint32_t k = 0; k < out.part_count; ++k) {
                if (std::strcmp(out.part_names[k], candidate) == 0) return;
            }
            std::snprintf(out.part_names[out.part_count], sizeof(out.part_names[0]), "%s", candidate);
            ++out.part_count;
        };

        char tmp_part[128] = {};
        for (uint32_t j = 0; j < id_cnt && out.part_count < 32u; ++j) {
            const uint32_t pidx = ids[j];
            if (pidx >= part_view.count) continue;
            uint32_t pkey = 0;
            const uint8_t* pnm = nullptr;
            uint8_t* pobj = nullptr;
            if (!seh_read_info_entry(part_view, pidx, pkey, pnm, pobj) || !pobj) continue;
            // Verified at 0x00743BC4 & 0x028D0B5C: pdata = *(pobj + 0x10), pdata[0x18] == 0x0F marks PartPrefab data.
            const auto* pdata = *reinterpret_cast<const uint8_t* const*>(pobj + 0x10);
            if (!pdata || reinterpret_cast<uintptr_t>(pdata) < 0x10000u || pdata[0x18] != 0x0Fu) continue;

            // [pdata + 0x30] -> PaString* -> PaStringNode* -> const char* (verified at 0x00743C17 & 0x028D0B8A).
            const auto* p30_holder = *reinterpret_cast<const uint8_t* const*>(pdata + 0x30);
            if (p30_holder && reinterpret_cast<uintptr_t>(p30_holder) >= 0x10000u) {
                const auto* pa_node = *reinterpret_cast<const uint8_t* const*>(p30_holder);
                size_t slen = 0;
                if (pa_node && reinterpret_cast<uintptr_t>(pa_node) >= 0x10000u &&
                    seh_read_pa_payload_cstr(pa_node, tmp_part, sizeof(tmp_part), slen) && slen >= 4u) {
                    append_part_name(tmp_part);
                }
            }
            // [pdata + 0x38] and [pdata + 0x40] are inline PaString (PaStringNode*) (verified at 0x00743C2B & 0x00743C39).
            for (const size_t off : {size_t{0x38}, size_t{0x40}}) {
                const auto* pa_node = *reinterpret_cast<const uint8_t* const*>(pdata + off);
                size_t slen = 0;
                if (pa_node && reinterpret_cast<uintptr_t>(pa_node) >= 0x10000u &&
                    seh_read_pa_payload_cstr(pa_node, tmp_part, sizeof(tmp_part), slen) && slen >= 4u) {
                    append_part_name(tmp_part);
                }
            }
        }
        if (out.part_count == 0u) {
            return false;
        }

        // ItemInfo + 0xF6 -> uint16_t icon_idx into g_icon_info_mgr (verified at 0x00EBBB73 & 0x00EC11D4).
        const uint16_t icon_idx = *reinterpret_cast<const uint16_t*>(item_obj + 0xF6);
        if (icon_idx != kInvalidIndex16 && icon_idx < icon_view.count) {
            uint32_t ikey = 0;
            const uint8_t* inm = nullptr;
            uint8_t* iobj = nullptr;
            if (seh_read_info_entry(icon_view, icon_idx, ikey, inm, iobj) && iobj) {
                const auto* icon_pa = *reinterpret_cast<const uint8_t* const*>(iobj + 0x10);
                char icon_path[256] = {};
                size_t ilen = 0;
                if (icon_pa && reinterpret_cast<uintptr_t>(icon_pa) >= 0x10000u &&
                    seh_read_pa_payload_cstr(icon_pa, icon_path, sizeof(icon_path), ilen) && ilen >= 4u) {
                    extract_icon_stem_lower(icon_path, out.icon_stem, sizeof(out.icon_stem));
                }
            }
        }

        // ItemInfo + 0x90 -> LocalString* with vt[1](loc, 0) returning localized name (verified at 0x00EBDC80 & 0x005E6777).
        void* loc = *reinterpret_cast<void* const*>(item_obj + 0x90);
        if (loc && reinterpret_cast<uintptr_t>(loc) >= 0x10000u) {
            const auto* vt = *reinterpret_cast<const uintptr_t* const*>(loc);
            if (vt && is_in_module(reinterpret_cast<uintptr_t>(vt), syms.module_base, syms.image_size)) {
                const uintptr_t fn_va = vt[1];
                if (is_in_range(fn_va, syms.code_base, syms.code_size)) {
                    const char* localized = reinterpret_cast<FnLocalStringGet>(fn_va)(loc, 0);
                    copy_local_string_safe(localized, out.display_name, sizeof(out.display_name));
                }
            }
        }
        return (out.display_name[0] != '\0' || out.icon_stem[0] != '\0');
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = RawItemPartMeta{};
        return false;
    }
}

std::string normalize_part_lookup_key(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (char c : raw) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    if (out.rfind("cd_", 0) == 0) {
        out.erase(0, 3);
    }
    return out;
}

std::string build_part_family_key(std::string_view raw_name, WardrobeSlot slot) {
    const std::string norm = normalize_part_lookup_key(raw_name);
    if (norm.empty()) return {};
    const size_t first_us = norm.find('_');
    if (first_us == std::string::npos || first_us == 0) return {};
    const std::string rig = norm.substr(0, first_us);

    // Find the primary style number token (skipping the rig version "00" and any "indexNN" dye variant).
    uint64_t style_num = 0;
    bool found_num = false;
    size_t pos = first_us + 1;
    while (pos < norm.size()) {
        size_t next_us = norm.find('_', pos);
        if (next_us == std::string::npos) next_us = norm.size();
        const std::string_view tok(norm.data() + pos, next_us - pos);
        if (!tok.empty() && tok.rfind("index", 0) != 0) {
            bool all_digits = true;
            for (char c : tok) {
                if (c < '0' || c > '9') { all_digits = false; break; }
            }
            if (all_digits && tok.size() >= 3u) {
                uint64_t val = 0;
                for (char c : tok) val = val * 10u + static_cast<uint64_t>(c - '0');
                if (val > 0u) {
                    style_num = val;
                    found_num = true;
                    break;
                }
            }
        }
        pos = (next_us < norm.size()) ? (next_us + 1) : norm.size();
    }
    if (!found_num) return {};
    return rig + "|" + std::to_string(static_cast<int>(slot)) + "|" + std::to_string(style_num);
}

std::string extract_label_variant_suffix(std::string_view synthesized_label) {
    const size_t lp = synthesized_label.rfind('(');
    const size_t rp = synthesized_label.rfind(')');
    if (lp != std::string_view::npos && rp != std::string_view::npos && rp > lp && rp + 1 == synthesized_label.size()) {
        return std::string(synthesized_label.substr(lp));
    }
    return {};
}

} // namespace

void SpouseJobsBridge::init_wardrobe(const std::wstring& outfits_ini_path) {
    wardrobe_ini_path_ = outfits_ini_path;
    wardrobe_ini_mtime_ = FILETIME{};
    if (!wardrobe_ini_path_.empty() && load_wardrobe_outfits_file(wardrobe_ini_path_, wardrobe_outfits_)) {
        get_wardrobe_file_mtime(wardrobe_ini_path_, wardrobe_ini_mtime_);
        nax::Logger::instance().info(
            "Wardrobe ready: loaded saved spouse outfits from NaxSpouseOutfits.ini (%zu spouse profile(s)).",
            wardrobe_outfits_.by_char_idx.size());
    } else {
        nax::Logger::instance().info("Wardrobe ready: no saved NaxSpouseOutfits.ini yet (will be created on first change).");
    }
    wardrobe_overlay_.start();
}

void SpouseJobsBridge::shutdown_wardrobe_ui() noexcept {
    wardrobe_overlay_.stop();
}

void SpouseJobsBridge::toggle_hub_overlay(const SpouseJobsConfig& cfg) {
    if (!wardrobe_catalog_built_ && cfg.enable_spouse_wardrobe) {
        build_wardrobe_catalog_once();
    }
    publish_wardrobe_snapshot(cfg, true);
    wardrobe_overlay_.toggle_visible();
}

void SpouseJobsBridge::toggle_wardrobe_overlay(const SpouseJobsConfig& cfg) {
    if (!wardrobe_catalog_built_ && cfg.enable_spouse_wardrobe) {
        build_wardrobe_catalog_once();
    }
    publish_wardrobe_snapshot(cfg, true);
    if (wardrobe_overlay_.is_visible()) {
        wardrobe_overlay_.set_visible(false);
    } else {
        wardrobe_overlay_.open_tab(HubTab::Wardrobe);
    }
}

void SpouseJobsBridge::push_hub_config_snapshot(const SpouseJobsConfig& cfg, bool world_ready) {
    publish_wardrobe_snapshot(cfg, world_ready);
}

void SpouseJobsBridge::hide_wardrobe_overlay() noexcept {
    wardrobe_overlay_.set_visible(false);
}

void SpouseJobsBridge::reload_wardrobe_outfits_if_changed(uint64_t now_ms) {
    if (wardrobe_ini_path_.empty()) {
        return;
    }
    if (now_ms >= last_wardrobe_reload_check_ms_ && (now_ms - last_wardrobe_reload_check_ms_) < 1500u) {
        return;
    }
    last_wardrobe_reload_check_ms_ = now_ms;
    FILETIME ft{};
    if (!get_wardrobe_file_mtime(wardrobe_ini_path_, ft)) {
        return;
    }
    if (ft.dwLowDateTime == wardrobe_ini_mtime_.dwLowDateTime &&
        ft.dwHighDateTime == wardrobe_ini_mtime_.dwHighDateTime) {
        return;
    }
    WardrobeOutfitStore reloaded{};
    if (load_wardrobe_outfits_file(wardrobe_ini_path_, reloaded)) {
        wardrobe_ini_mtime_ = ft;
        wardrobe_outfits_ = std::move(reloaded);
        wardrobe_auto_applied_actor_key_ = 0; // Reconcile all slots including reverts to vanilla.
        wardrobe_reconcile_all_slots_ = true;
        wardrobe_outfits_dirty_for_ui_ = true;
        nax::Logger::instance().info(
            "Hot-reloaded NaxSpouseOutfits.ini (%zu spouse profile(s)).",
            wardrobe_outfits_.by_char_idx.size());
    }
}

bool SpouseJobsBridge::build_wardrobe_catalog_once() {
    if (wardrobe_catalog_built_) {
        return true;
    }
    if (!syms_.can_customize_spouse_wardrobe()) {
        return false;
    }
    RawAppearanceMapHeader map{};
    if (!seh_read_appearance_part_map(syms_, map)) {
        return false;
    }

    wardrobe_catalog_.clear();
    wardrobe_by_name_.clear();
    all_catalog_parts_by_name_.clear();

    char name_buf[160] = {};
    std::unordered_set<std::string> seen;
    seen.reserve(4096);

    auto record_part = [&](void* pa_str, const std::array<uint32_t, kMaxPartEngineSlots>& slot_ids,
        uint8_t slot_id_cnt, const char* nm) {
        if (!pa_str || !nm || nm[0] == '\0') return;
        all_catalog_parts_by_name_.emplace(nm, RawCatalogPartRef{pa_str, slot_ids, slot_id_cnt});
        WardrobeSlot slot = WardrobeSlot::UpperBody;
        NpcGender gender = NpcGender::Unknown;
        if (classify_part_prefab_name(nm, slot, gender) && seen.insert(nm).second) {
            WardrobePartItem item{};
            item.name = nm;
            item.label = format_part_prefab_label(nm, slot);
            item.slot = slot;
            item.gender = gender;
            item.engine_pa_str = pa_str;
            item.engine_slot_ids = slot_ids;
            item.engine_slot_id_count = slot_id_cnt;
            wardrobe_catalog_.push_back(std::move(item));
        }
    };

    for (uint32_t b = 0; b < map.bucket_count; ++b) {
        uint32_t blen = 0;
        void* pa_str = nullptr;
        std::array<uint32_t, kMaxPartEngineSlots> slot_ids{};
        slot_ids.fill(0xFFFFFFFFu);
        uint8_t slot_id_cnt = 0;
        // Probe slot 0 first to get bucket length cheaply.
        if (!seh_read_part_map_entry(map, b, 0u, blen, pa_str, slot_ids, slot_id_cnt, name_buf, sizeof(name_buf))) {
            if (blen == 0) {
                continue;
            }
        } else {
            record_part(pa_str, slot_ids, slot_id_cnt, name_buf);
        }
        for (uint32_t s = 1u; s < blen; ++s) {
            uint32_t dummy_len = 0;
            pa_str = nullptr;
            slot_ids.fill(0xFFFFFFFFu);
            slot_id_cnt = 0;
            if (!seh_read_part_map_entry(map, b, s, dummy_len, pa_str, slot_ids, slot_id_cnt, name_buf, sizeof(name_buf))) {
                continue;
            }
            record_part(pa_str, slot_ids, slot_id_cnt, name_buf);
        }
    }

    if (wardrobe_catalog_.empty()) {
        return false;
    }

    // Enrich wearable PartPrefabs with real localized English item names & 2D DDS icon stems from ItemInfoManager.
    size_t item_enriched_direct = 0;
    size_t item_enriched_variant = 0;
    if (syms_.g_item_info_mgr && syms_.g_icon_info_mgr && syms_.g_item_part_mgr) {
        InfoMgrView item_view{};
        InfoMgrView icon_view{};
        InfoMgrView part_view{};
        if (seh_get_info_mgr_view(syms_.g_item_info_mgr, item_view) &&
            seh_get_info_mgr_view(syms_.g_icon_info_mgr, icon_view) &&
            seh_get_info_mgr_view(syms_.g_item_part_mgr, part_view)) {
            struct EnrichInfo {
                std::string label;
                std::string icon_key;
            };
            std::unordered_map<std::string, EnrichInfo> by_exact_part;
            std::unordered_map<std::string, EnrichInfo> by_family;
            by_exact_part.reserve(2048);
            by_family.reserve(1024);

            auto merge_enrich = [](std::unordered_map<std::string, EnrichInfo>& dst,
                                   const std::string& key,
                                   const std::string& label,
                                   const std::string& icon) {
                if (key.empty() || (label.empty() && icon.empty())) return;
                auto it = dst.find(key);
                if (it == dst.end()) {
                    dst.emplace(key, EnrichInfo{label, icon});
                    return;
                }
                if (it->second.icon_key.empty() && !icon.empty()) it->second.icon_key = icon;
                if (it->second.label.empty() && !label.empty()) it->second.label = label;
            };

            RawItemPartMeta meta{};
            for (uint32_t i = 0; i < item_view.count; ++i) {
                if (!seh_read_item_info_part_meta(syms_, item_view, icon_view, part_view, i, meta)) {
                    continue;
                }
                const std::string disp(meta.display_name);
                const std::string icon(meta.icon_stem);
                for (uint32_t p = 0; p < meta.part_count; ++p) {
                    const std::string norm = normalize_part_lookup_key(meta.part_names[p]);
                    merge_enrich(by_exact_part, norm, disp, icon);
                    WardrobeSlot pslot = WardrobeSlot::UpperBody;
                    NpcGender pgen = NpcGender::Unknown;
                    if (classify_part_prefab_name(meta.part_names[p], pslot, pgen)) {
                        merge_enrich(by_family, build_part_family_key(meta.part_names[p], pslot), disp, icon);
                    }
                }
            }

            for (auto& item : wardrobe_catalog_) {
                const std::string norm = normalize_part_lookup_key(item.name);
                const auto it_exact = by_exact_part.find(norm);
                if (it_exact != by_exact_part.end()) {
                    const std::string suffix = extract_label_variant_suffix(item.label);
                    if (!it_exact->second.label.empty()) {
                        item.label = (suffix.empty() || it_exact->second.label.back() == ')')
                            ? it_exact->second.label
                            : (it_exact->second.label + " " + suffix);
                    }
                    if (!it_exact->second.icon_key.empty()) {
                        item.icon_key = it_exact->second.icon_key;
                    }
                    ++item_enriched_direct;
                    continue;
                }
                const std::string fam = build_part_family_key(item.name, item.slot);
                const auto it_fam = fam.empty() ? by_family.end() : by_family.find(fam);
                if (it_fam != by_family.end()) {
                    const std::string suffix = extract_label_variant_suffix(item.label);
                    if (!it_fam->second.label.empty()) {
                        item.label = (suffix.empty() || it_fam->second.label.back() == ')')
                            ? it_fam->second.label
                            : (it_fam->second.label + " " + suffix);
                    }
                    if (!it_fam->second.icon_key.empty()) {
                        item.icon_key = it_fam->second.icon_key;
                    }
                    ++item_enriched_variant;
                }
            }
        }
    }

    std::sort(wardrobe_catalog_.begin(), wardrobe_catalog_.end(),
        [](const WardrobePartItem& a, const WardrobePartItem& b) {
            if (a.slot != b.slot) return a.slot < b.slot;
            if (a.gender != b.gender) return a.gender < b.gender;
            if (natural_less_part_label(a.label, b.label)) return true;
            if (natural_less_part_label(b.label, a.label)) return false;
            return a.name < b.name;
        });

    // Disambiguate any remaining identical labels within the same (slot, gender) bucket so no two rows look identical.
    for (size_t i = 0; i < wardrobe_catalog_.size(); ) {
        size_t j = i + 1;
        while (j < wardrobe_catalog_.size() &&
               wardrobe_catalog_[j].slot == wardrobe_catalog_[i].slot &&
               wardrobe_catalog_[j].gender == wardrobe_catalog_[i].gender &&
               wardrobe_catalog_[j].label == wardrobe_catalog_[i].label) {
            ++j;
        }
        if (j - i > 1u) {
            for (size_t k = i; k < j; ++k) {
                wardrobe_catalog_[k].label += " [" + std::to_string(k - i + 1u) + "]";
            }
        }
        i = j;
    }
    wardrobe_by_name_.reserve(wardrobe_catalog_.size());
    size_t female_cnt = 0;
    size_t male_cnt = 0;
    for (size_t i = 0; i < wardrobe_catalog_.size(); ++i) {
        wardrobe_by_name_[wardrobe_catalog_[i].name] = i;
        if (wardrobe_catalog_[i].gender == NpcGender::Female) ++female_cnt;
        else if (wardrobe_catalog_[i].gender == NpcGender::Male) ++male_cnt;
    }

    wardrobe_catalog_built_ = true;
    nax::Logger::instance().info(
        "Wardrobe catalog built from AppearanceTableLoader: %zu wearable PartPrefabs (%zu female, %zu male; map entries=%u; ItemInfo enriched=%zu direct + %zu variant).",
        wardrobe_catalog_.size(),
        female_cnt,
        male_cnt,
        map.entry_count,
        item_enriched_direct,
        item_enriched_variant);
    return true;
}

void SpouseJobsBridge::snapshot_spouse_vanilla_parts_once(void* part_mgr, uint16_t spouse_char_idx) {
    if (!part_mgr || spouse_char_idx == kInvalidIndex16) {
        return;
    }
    if (vanilla_parts_by_char_idx_.find(spouse_char_idx) != vanilla_parts_by_char_idx_.end()) {
        return;
    }
    RawAttachedPart attached[kMaxAttachedPartsRead]{};
    size_t attached_cnt = 0;
    if (!seh_read_attached_parts(part_mgr, attached, kMaxAttachedPartsRead, attached_cnt) || attached_cnt == 0) {
        return;
    }
    std::array<std::vector<std::string>, kWardrobeSlotCount> snap{};
    std::unordered_map<uint32_t, std::vector<std::string>> snap_by_slot_id;
    size_t tracked = 0;
    for (size_t i = 0; i < attached_cnt; ++i) {
        if (attached[i].engine_slot_id != 0xFFFFFFFFu && attached[i].name[0] != '\0') {
            snap_by_slot_id[attached[i].engine_slot_id].emplace_back(attached[i].name);
        }
        WardrobeSlot slot = WardrobeSlot::UpperBody;
        NpcGender gender = NpcGender::Unknown;
        if (classify_part_prefab_name(attached[i].name, slot, gender)) {
            snap[static_cast<size_t>(slot)].emplace_back(attached[i].name);
            ++tracked;
        }
    }
    std::string sample_parts;
    for (size_t i = 0; i < attached_cnt && i < 4u; ++i) {
        if (!sample_parts.empty()) sample_parts += ", ";
        sample_parts += attached[i].name;
        sample_parts += "[slot=" + std::to_string(attached[i].engine_slot_id) + "]";
    }
    vanilla_parts_by_char_idx_[spouse_char_idx] = std::move(snap);
    vanilla_parts_by_slot_id_[spouse_char_idx] = std::move(snap_by_slot_id);
    nax::Logger::instance().info(
        "Wardrobe: snapshotted %zu vanilla outfit part(s) across %zu attached mesh(es) for spouse charIdx=%u (sample: %s).",
        tracked,
        attached_cnt,
        static_cast<unsigned>(spouse_char_idx),
        sample_parts.c_str());
}

bool SpouseJobsBridge::apply_wardrobe_slot_to_part_mgr(
    void* part_mgr,
    uint16_t spouse_char_idx,
    WardrobeSlot slot,
    const WardrobeSlotChoice& choice) {
    if (!part_mgr || !syms_.can_customize_spouse_wardrobe()) {
        return false;
    }
    if (!wardrobe_catalog_built_ && !build_wardrobe_catalog_once()) {
        return false;
    }

    // 1. Determine all real engine part_slot_ids of the target Custom part (multi-slot PartPrefabHolder can
    // occupy 2+ slots), plus any previously overridden slot IDs for this UI slot, so we remove EVERY
    // colliding or async-queued mesh instead of letting outfits pile up on top of each other.
    std::unordered_set<uint32_t> target_engine_slot_ids;
    auto collect_part_slot_ids = [&](const std::string& pname) {
        const auto ait = all_catalog_parts_by_name_.find(pname);
        if (ait != all_catalog_parts_by_name_.end()) {
            for (uint8_t k = 0; k < ait->second.engine_slot_id_count && k < kMaxPartEngineSlots; ++k) {
                if (ait->second.engine_slot_ids[k] != 0xFFFFFFFFu) {
                    target_engine_slot_ids.insert(ait->second.engine_slot_ids[k]);
                }
            }
        }
    };
    if (choice.mode == WardrobeSlotMode::Custom) {
        collect_part_slot_ids(choice.part_name);
    }
    const auto oit_prev = overridden_slot_ids_by_char_idx_.find(spouse_char_idx);
    if (oit_prev != overridden_slot_ids_by_char_idx_.end()) {
        for (uint32_t sid : oit_prev->second[static_cast<size_t>(slot)]) {
            if (sid != 0xFFFFFFFFu) {
                target_engine_slot_ids.insert(sid);
            }
        }
    }
    void* prev_custom_pa_str = nullptr;
    if (const auto* preset = wardrobe_outfits_.find_for_spouse(spouse_char_idx)) {
        const auto& prev_choice = preset->slots[static_cast<size_t>(slot)];
        if (prev_choice.mode == WardrobeSlotMode::Custom &&
            (choice.mode != WardrobeSlotMode::Custom || prev_choice.part_name != choice.part_name)) {
            collect_part_slot_ids(prev_choice.part_name);
            const auto ait = all_catalog_parts_by_name_.find(prev_choice.part_name);
            if (ait != all_catalog_parts_by_name_.end()) {
                prev_custom_pa_str = ait->second.pa_str;
            }
        }
    }

    RawAttachedPart attached[kMaxAttachedPartsRead]{};
    size_t attached_cnt = 0;
    seh_read_attached_parts(part_mgr, attached, kMaxAttachedPartsRead, attached_cnt);

    std::vector<EngineRemovePartEntry> removes;
    std::vector<std::string> attached_slot_names;
    std::unordered_set<void*> removed_ptrs;
    std::unordered_set<uint32_t> removed_engine_slot_ids;
    for (size_t i = 0; i < attached_cnt; ++i) {
        if (!attached[i].pa_str) continue;
        WardrobeSlot pslot = WardrobeSlot::UpperBody;
        NpcGender pgender = NpcGender::Unknown;
        const bool matches_ui_slot = (classify_part_prefab_name(attached[i].name, pslot, pgender) && pslot == slot);
        const bool matches_engine_slot =
            (attached[i].engine_slot_id != 0xFFFFFFFFu && target_engine_slot_ids.count(attached[i].engine_slot_id) != 0);
        if ((matches_ui_slot || matches_engine_slot) && removed_ptrs.insert(attached[i].pa_str).second) {
            EngineRemovePartEntry re{};
            re.part_name_pa_str = attached[i].pa_str;
            removes.push_back(re);
            attached_slot_names.emplace_back(attached[i].name);
            if (attached[i].engine_slot_id != 0xFFFFFFFFu) {
                removed_engine_slot_ids.insert(attached[i].engine_slot_id);
            }
        }
    }
    if (prev_custom_pa_str != nullptr && removed_ptrs.insert(prev_custom_pa_str).second) {
        EngineRemovePartEntry re{};
        re.part_name_pa_str = prev_custom_pa_str;
        removes.push_back(re);
    }

    if (choice.mode == WardrobeSlotMode::Custom &&
        attached_slot_names.size() == 1u &&
        attached_slot_names[0] == choice.part_name) {
        return true;
    }
    if (choice.mode == WardrobeSlotMode::Hidden && removes.empty()) {
        return true;
    }

    // 2. Build the replacement AddPartEntry list (empty for Hide, snapshotted vanilla for Vanilla, selected item for Custom).
    std::vector<EngineAddPartEntry> adds;
    std::unordered_set<std::string> added_names;
    auto push_add_by_name = [&](const std::string& part_name) -> bool {
        if (!added_names.insert(part_name).second) {
            return true;
        }
        void* engine_pa_str = nullptr;
        const auto it = wardrobe_by_name_.find(part_name);
        if (it != wardrobe_by_name_.end()) {
            engine_pa_str = wardrobe_catalog_[it->second].engine_pa_str;
        } else {
            const auto ait = all_catalog_parts_by_name_.find(part_name);
            if (ait != all_catalog_parts_by_name_.end()) {
                engine_pa_str = ait->second.pa_str;
            }
        }
        if (!engine_pa_str) {
            return false;
        }
        EngineAddPartEntry ae{};
        ae.part_name_pa_str = engine_pa_str;
        ae.flag_08 = 0x00u;
        ae.flag_09 = 0xFFu;
        ae.flag_0a = 0x00u;
        ae.str_40 = reinterpret_cast<void*>(syms_.g_empty_pa_string_sentinel);
        ae.opt_vt_68 = reinterpret_cast<void*>(syms_.g_empty_part_opt_sentinel);
        ae.opt_id_70 = -1;
        adds.push_back(ae);
        return true;
    };

    if (choice.mode == WardrobeSlotMode::Custom) {
        if (!removed_engine_slot_ids.empty()) {
            auto& rec = overridden_slot_ids_by_char_idx_[spouse_char_idx][static_cast<size_t>(slot)];
            for (uint32_t sid : removed_engine_slot_ids) {
                if (std::find(rec.begin(), rec.end(), sid) == rec.end()) {
                    rec.push_back(sid);
                }
            }
        }
        if (!push_add_by_name(choice.part_name)) {
            nax::Logger::instance().warn(
                "Wardrobe: PartPrefab '%s' not found in live AppearanceTableLoader catalog.",
                choice.part_name.c_str());
            return false;
        }
    } else if (choice.mode == WardrobeSlotMode::Hidden) {
        if (!removed_engine_slot_ids.empty()) {
            auto& rec = overridden_slot_ids_by_char_idx_[spouse_char_idx][static_cast<size_t>(slot)];
            for (uint32_t sid : removed_engine_slot_ids) {
                if (std::find(rec.begin(), rec.end(), sid) == rec.end()) {
                    rec.push_back(sid);
                }
            }
        }
    } else if (choice.mode == WardrobeSlotMode::Vanilla) {
        const auto vit = vanilla_parts_by_char_idx_.find(spouse_char_idx);
        if (vit == vanilla_parts_by_char_idx_.end()) {
            // Never strip parts without a recorded vanilla snapshot for this spouse.
            return false;
        }
        std::vector<std::string> vanilla_list = vit->second[static_cast<size_t>(slot)];
        // Record any stripped engine_slot_ids for this UI slot so Reset Slot / Reset All restores them even after HideSlot.
        if (choice.mode != WardrobeSlotMode::Vanilla && !removed_engine_slot_ids.empty()) {
            auto& rec = overridden_slot_ids_by_char_idx_[spouse_char_idx][static_cast<size_t>(slot)];
            for (uint32_t sid : removed_engine_slot_ids) {
                if (std::find(rec.begin(), rec.end(), sid) == rec.end()) {
                    rec.push_back(sid);
                }
            }
        }
        // Also restore any unclassified unique NPC meshes that originally occupied either currently removed
        // engine_slot_ids or previously overridden engine_slot_ids for this UI slot.
        const auto sit = vanilla_parts_by_slot_id_.find(spouse_char_idx);
        if (sit != vanilla_parts_by_slot_id_.end()) {
            std::unordered_set<uint32_t> restore_sids = removed_engine_slot_ids;
            const auto oit = overridden_slot_ids_by_char_idx_.find(spouse_char_idx);
            if (oit != overridden_slot_ids_by_char_idx_.end()) {
                for (uint32_t sid : oit->second[static_cast<size_t>(slot)]) {
                    restore_sids.insert(sid);
                }
            }
            for (uint32_t sid : restore_sids) {
                const auto sv = sit->second.find(sid);
                if (sv != sit->second.end()) {
                    for (const auto& vn : sv->second) {
                        if (std::find(vanilla_list.begin(), vanilla_list.end(), vn) == vanilla_list.end()) {
                            vanilla_list.push_back(vn);
                        }
                    }
                }
            }
        }
        // Skip engine calls if the spouse already wears her exact snapshotted vanilla parts for this slot.
        if (attached_slot_names.size() == vanilla_list.size()) {
            auto cur_sorted = attached_slot_names;
            auto van_sorted = vanilla_list;
            std::sort(cur_sorted.begin(), cur_sorted.end());
            std::sort(van_sorted.begin(), van_sorted.end());
            if (cur_sorted == van_sorted) {
                return true;
            }
        }
        // Fail closed if any required vanilla PartPrefab is absent from the catalog, avoiding stripping her mesh.
        for (const auto& vname : vanilla_list) {
            if (!push_add_by_name(vname)) {
                nax::Logger::instance().warn(
                    "Wardrobe: cannot restore vanilla PartPrefab '%s' (missing from catalog); leaving slot unchanged.",
                    vname.c_str());
                return false;
            }
        }
    }

    if (removes.empty() && adds.empty()) {
        return true;
    }

    uint32_t exc_code = 0;
    uintptr_t exc_rva = 0;
    bool tls_ok = false;
    bool ok = true;
    // Perform a 2-step remove-then-add swap when both removes and adds are non-empty so changePartPrefabs
    // synchronously detaches old 3D meshes before attaching the async replacement PartPrefab.
    if (!removes.empty() && !adds.empty()) {
        ok = seh_call_change_part_prefabs(
            syms_, part_mgr, removes.data(), static_cast<uint32_t>(removes.size()),
            nullptr, 0u, exc_code, exc_rva, tls_ok);
        if (ok) {
            ok = seh_call_change_part_prefabs(
                syms_, part_mgr, nullptr, 0u, adds.data(), static_cast<uint32_t>(adds.size()),
                exc_code, exc_rva, tls_ok);
        }
    } else {
        ok = seh_call_change_part_prefabs(
            syms_,
            part_mgr,
            removes.empty() ? nullptr : removes.data(),
            static_cast<uint32_t>(removes.size()),
            adds.empty() ? nullptr : adds.data(),
            static_cast<uint32_t>(adds.size()),
            exc_code,
            exc_rva,
            tls_ok);
    }
    if (!ok) {
        const uint32_t first_target_sid = target_engine_slot_ids.empty()
            ? 0xFFFFFFFFu
            : *target_engine_slot_ids.begin();
        nax::Logger::instance().warn(
            "Wardrobe: changePartPrefabs failed (slot=%s rem=%zu add=%zu firstSlotId=%u tls=%d exc=0x%X rva=0x%llX).",
            wardrobe_slot_key(slot),
            removes.size(),
            adds.size(),
            first_target_sid,
            tls_ok ? 1 : 0,
            exc_code,
            static_cast<unsigned long long>(exc_rva));
    }
    return ok;
}

void SpouseJobsBridge::publish_wardrobe_snapshot(const SpouseJobsConfig& cfg, bool world_ready) {
    WardrobeUiSnapshot snap{};
    snap.world_ready = world_ready;
    snap.wardrobe_api_ready = syms_.can_customize_spouse_wardrobe();
    snap.has_live_spouse = (wardrobe_last_spouse_actor_key_ != 0 && wardrobe_last_spouse_char_idx_ != kInvalidIndex16);
    snap.spouse_following = spouse_following_;
    snap.spouse_has_shop = false;
    snap.spouse_is_witch = false;
    snap.kiss_active = is_lip_kiss_active();
    if (snap.has_live_spouse) {
        const auto cit = catalog_by_char_idx_.find(wardrobe_last_spouse_char_idx_);
        if (cit != catalog_by_char_idx_.end()) {
            snap.spouse_has_shop = (catalog_[cit->second].store_idx != kInvalidIndex16);
            snap.spouse_is_witch = catalog_[cit->second].is_witch_store;
        }
    }
    snap.spouse_char_idx = wardrobe_last_spouse_char_idx_;
    snap.spouse_actor_key = wardrobe_last_spouse_actor_key_;
    snap.spouse_gender = wardrobe_last_spouse_gender_;
    snap.spouse_name = wardrobe_last_spouse_name_;
    snap.total_catalog_parts = wardrobe_catalog_.size();
    snap.config = cfg;
    snap.live_attached_part = wardrobe_last_live_parts_;

    if (snap.has_live_spouse) {
        if (const auto* preset = wardrobe_outfits_.find_for_spouse(snap.spouse_char_idx)) {
            snap.active_preset = *preset;
        }
        if (cfg.enable_companion_mind) {
            std::lock_guard<std::mutex> lock(mind_mutex_);
            if (const auto* mst = mind_engine_.find(snap.spouse_char_idx)) {
                snap.mind_valid = true;
                snap.mind_emotion = classify_spouse_emotion(*mst);
                snap.mind_personality = mst->personality;
                snap.mind_warmth = mst->warmth;
                snap.mind_mood = mst->mood;
                snap.mind_tension = mst->tension;
                snap.mind_battles_together = mst->battles_fought_together;
                snap.mind_last_decision = last_mind_decision_reason_;
            }
        }
    }

    const NpcGender target_gender = (snap.spouse_gender == NpcGender::Male) ? NpcGender::Male : NpcGender::Female;
    for (const auto& item : wardrobe_catalog_) {
        if (item.gender != target_gender) {
            continue;
        }
        const size_t sidx = static_cast<size_t>(item.slot);
        if (sidx < kWardrobeSlotCount) {
            snap.items_by_slot[sidx].push_back(WardrobeUiItem{item.name, item.label, item.icon_key});
        }
    }

    wardrobe_overlay_.update_snapshot(snap);
}

void SpouseJobsBridge::update_wardrobe(
    SpouseJobsConfig& cfg,
    uint64_t now_ms,
    bool& out_config_changed,
    std::vector<HubActionId>& out_actions) {
    out_config_changed = false;
    out_actions.clear();

    // Always drain Hub config and action commands even when plugin or wardrobe is paused or no spouse is nearby.
    const auto all_cmds = wardrobe_overlay_.drain_commands();
    std::vector<WardrobeUiCommand> wardrobe_cmds;
    bool snapshot_needs_push = wardrobe_outfits_dirty_for_ui_;
    wardrobe_outfits_dirty_for_ui_ = false;

    for (const auto& cmd : all_cmds) {
        if (cmd.kind == WardrobeUiCommand::Kind::ToggleConfigField) {
            if (apply_hub_toggle_field(cfg, cmd.field_id)) {
                out_config_changed = true;
                snapshot_needs_push = true;
            }
        } else if (cmd.kind == WardrobeUiCommand::Kind::StepConfigField) {
            if (apply_hub_step_field(cfg, cmd.field_id, cmd.step_delta)) {
                out_config_changed = true;
                snapshot_needs_push = true;
            }
        } else if (cmd.kind == WardrobeUiCommand::Kind::ClearHotkeySlot) {
            if (assign_hub_hotkey_slot(cfg, cmd.field_id, 0u)) {
                out_config_changed = true;
                snapshot_needs_push = true;
            }
        } else if (cmd.kind == WardrobeUiCommand::Kind::TriggerAction) {
            out_actions.push_back(cmd.action);
            snapshot_needs_push = true;
        } else {
            wardrobe_cmds.push_back(cmd);
        }
    }

    if (!cfg.enabled || !cfg.enable_spouse_wardrobe || !syms_.can_customize_spouse_wardrobe()) {
        if (!wardrobe_cmds.empty()) {
            nax::Logger::instance().warn(
                "Wardrobe: dropped %zu UI command(s) because mod or Wardrobe is disabled (enabled=%d wardrobe=%d api=%d).",
                wardrobe_cmds.size(),
                cfg.enabled ? 1 : 0,
                cfg.enable_spouse_wardrobe ? 1 : 0,
                syms_.can_customize_spouse_wardrobe() ? 1 : 0);
            snapshot_needs_push = true;
        }
        if (snapshot_needs_push || (wardrobe_overlay_.is_visible() && (now_ms - last_wardrobe_snapshot_ms_) >= 1000u)) {
            last_wardrobe_snapshot_ms_ = now_ms;
            publish_wardrobe_snapshot(cfg, true);
        }
        return;
    }

    if (!wardrobe_catalog_built_) {
        build_wardrobe_catalog_once();
    }
    reload_wardrobe_outfits_if_changed(now_ms);
    if (wardrobe_outfits_dirty_for_ui_) {
        snapshot_needs_push = true;
        wardrobe_outfits_dirty_for_ui_ = false;
    }

    // 1. Locate nearby spawned married spouse (up to 60m via proximity list, with direct actor_mgr fallback
    // for freshly summoned spouses not yet sorted into ClientField's proximity list) and resolve CharacterPartManager.
    LiveMarriedSpouseInfo spouse{};
    void* part_mgr = nullptr;
    bool found_spouse = seh_find_live_married_spouse(syms_, 60.0f * 60.0f, spouse);
    if (!found_spouse) {
        RawPlayerState ps{};
        if (seh_read_player_state(syms_, ps) && ps.ready && ps.self_char_idx != kInvalidIndex16) {
            const auto* misc_comp = seh_read_misc_comp_ptr(ps.self_comps);
            bool married = false;
            uint32_t npc_id = 0;
            uint32_t sp_key = 0;
            if (misc_comp && seh_query_active_spouse_locked(syms_, reinterpret_cast<const uint8_t*>(ps.self_player),
                    misc_comp, ps.self_char_idx, married, npc_id, sp_key) && married && sp_key != 0) {
                uint8_t* const* actors = nullptr;
                uint32_t actor_cnt = 0;
                if (seh_get_actor_container(ps.actor_mgr, actors, actor_cnt)) {
                    const uint8_t* sp_actor = seh_find_client_actor_by_key(actors, actor_cnt, sp_key);
                    uint16_t sp_cidx = kInvalidIndex16;
                    if (sp_actor && seh_read_client_actor_char_idx(sp_actor, sp_cidx)) {
                        spouse.self_player = ps.self_player;
                        spouse.spouse_actor = sp_actor;
                        spouse.spouse_actor_key = sp_key;
                        spouse.spouse_char_idx = sp_cidx;
                        found_spouse = true;
                    }
                }
            }
        }
    }
    if (found_spouse) {
        found_spouse = seh_resolve_actor_part_mgr(spouse.spouse_actor, part_mgr);
    }

    if (!found_spouse) {
        if (wardrobe_last_spouse_actor_key_ != 0) {
            wardrobe_last_spouse_actor_key_ = 0;
            wardrobe_last_spouse_char_idx_ = kInvalidIndex16;
            wardrobe_last_spouse_name_.clear();
            for (auto& s : wardrobe_last_live_parts_) s.clear();
            snapshot_needs_push = true;
        }
        if (!wardrobe_cmds.empty()) {
            nax::Logger::instance().warn(
                "Wardrobe: dropped %zu UI command(s) because no live married spouse was found nearby.",
                wardrobe_cmds.size());
            snapshot_needs_push = true;
        }
        if (snapshot_needs_push || (wardrobe_overlay_.is_visible() && (now_ms - last_wardrobe_snapshot_ms_) >= 1000u)) {
            last_wardrobe_snapshot_ms_ = now_ms;
            publish_wardrobe_snapshot(cfg, true);
        }
        return;
    }

    // 2. Track active spouse metadata and snapshot her vanilla parts before any mutation.
    if (wardrobe_last_spouse_actor_key_ != spouse.spouse_actor_key ||
        wardrobe_last_spouse_char_idx_ != spouse.spouse_char_idx) {
        wardrobe_last_spouse_actor_key_ = spouse.spouse_actor_key;
        wardrobe_last_spouse_char_idx_ = spouse.spouse_char_idx;
        char cname[160] = {};
        NpcGender g = NpcGender::Female;
        seh_read_char_gender_and_name(syms_, spouse.spouse_char_idx, g, cname, sizeof(cname));
        wardrobe_last_spouse_gender_ = (g == NpcGender::Male) ? NpcGender::Male : NpcGender::Female;
        std::string pretty = (cname[0] != '\0') ? std::string(cname) : std::string("Married Spouse");
        const auto cit_w = catalog_by_char_idx_.find(spouse.spouse_char_idx);
        const std::string store_nm = (cit_w != catalog_by_char_idx_.end()) ? catalog_[cit_w->second].store_name : std::string();
        const WitchSchool ws = classify_witch_school(pretty, store_nm);
        if (ws == WitchSchool::Power) {
            pretty = "Areciel (Power Witch)";
        } else if (ws == WitchSchool::Wisdom) {
            pretty = "Elowen (Wisdom Witch)";
        } else if (ws == WitchSchool::Goodness) {
            pretty = "Bari (Goodness Witch)";
        } else if (ws == WitchSchool::Modesty) {
            pretty = "Lyseleah (Modesty Witch)";
        } else if (cname[0] != '\0') {
            for (const char* pfx : {"NHW_Unique_", "NHM_Unique_", "NHW_", "NHM_", "NPC_"}) {
                const size_t plen = std::strlen(pfx);
                if (pretty.size() > plen && pretty.compare(0, plen, pfx) == 0) {
                    pretty.erase(0, plen);
                    break;
                }
            }
            if (pretty.size() > 6 && pretty.compare(pretty.size() - 6, 6, "_Store") == 0) {
                pretty.erase(pretty.size() - 6);
            }
            for (char& ch : pretty) {
                if (ch == '_') ch = ' ';
            }
            if (pretty.empty()) pretty = "Married Spouse";
        }
        wardrobe_last_spouse_name_ = std::move(pretty);
        snapshot_needs_push = true;
    }

    snapshot_spouse_vanilla_parts_once(part_mgr, spouse.spouse_char_idx);
    const bool has_vanilla_snapshot =
        (vanilla_parts_by_char_idx_.find(spouse.spouse_char_idx) != vanilla_parts_by_char_idx_.end());

    // 3. Auto-apply saved outfit once per spouse spawn (or reconcile all slots after a hot-reload),
    // strictly after both the PartPrefab catalog and this spouse's vanilla snapshot are ready.
    if (wardrobe_catalog_built_ && has_vanilla_snapshot &&
        ((cfg.auto_apply_saved_outfit && wardrobe_auto_applied_actor_key_ != spouse.spouse_actor_key) ||
         wardrobe_reconcile_all_slots_)) {
        const bool reconcile_all = wardrobe_reconcile_all_slots_;
        wardrobe_auto_applied_actor_key_ = spouse.spouse_actor_key;
        wardrobe_reconcile_all_slots_ = false;
        const SpouseOutfitPreset empty_vanilla{};
        const SpouseOutfitPreset* preset = wardrobe_outfits_.find_for_spouse(spouse.spouse_char_idx);
        const SpouseOutfitPreset& effective = preset ? *preset : empty_vanilla;
        size_t applied = 0;
        for (size_t i = 0; i < kWardrobeSlotCount; ++i) {
            if (!reconcile_all && effective.slots[i].mode == WardrobeSlotMode::Vanilla) {
                continue;
            }
            if (apply_wardrobe_slot_to_part_mgr(part_mgr, spouse.spouse_char_idx,
                    static_cast<WardrobeSlot>(i), effective.slots[i])) {
                if (effective.slots[i].mode != WardrobeSlotMode::Vanilla) {
                    ++applied;
                }
            }
        }
        if (applied > 0 || reconcile_all) {
            nax::Logger::instance().info(
                "Wardrobe: %s %zu custom outfit slot(s) onto '%s' (charIdx=%u actorKey=0x%X).",
                reconcile_all ? "reconciled" : "auto-applied",
                applied,
                wardrobe_last_spouse_name_.c_str(),
                static_cast<unsigned>(spouse.spouse_char_idx),
                spouse.spouse_actor_key);
            snapshot_needs_push = true;
        }
    }

    // 4. Execute any interactive Wardrobe commands queued from the overlay on the simulation thread,
    // strictly after the catalog and vanilla snapshot are ready so vanilla parts can never be poisoned.
    bool outfits_modified = false;
    if (wardrobe_catalog_built_ && has_vanilla_snapshot) {
        for (const auto& cmd : wardrobe_cmds) {
            if (cmd.kind == WardrobeUiCommand::Kind::ResetAll) {
                WardrobeSlotChoice vanilla{};
                bool all_ok = true;
                for (size_t i = 0; i < kWardrobeSlotCount; ++i) {
                    if (!apply_wardrobe_slot_to_part_mgr(part_mgr, spouse.spouse_char_idx,
                            static_cast<WardrobeSlot>(i), vanilla)) {
                        all_ok = false;
                    }
                }
                if (all_ok) {
                    wardrobe_outfits_.reset_spouse(spouse.spouse_char_idx);
                    outfits_modified = true;
                    nax::Logger::instance().info(
                        "Wardrobe: reset all outfit slots to vanilla on '%s' (charIdx=%u).",
                        wardrobe_last_spouse_name_.c_str(),
                        static_cast<unsigned>(spouse.spouse_char_idx));
                } else {
                    nax::Logger::instance().warn(
                        "Wardrobe: one or more slots failed to restore vanilla on '%s' (charIdx=%u).",
                        wardrobe_last_spouse_name_.c_str(),
                        static_cast<unsigned>(spouse.spouse_char_idx));
                    snapshot_needs_push = true;
                }
            } else {
                WardrobeSlotChoice choice{};
                if (cmd.kind == WardrobeUiCommand::Kind::HideSlot) {
                    choice.mode = WardrobeSlotMode::Hidden;
                } else if (cmd.kind == WardrobeUiCommand::Kind::SelectPart) {
                    choice.mode = WardrobeSlotMode::Custom;
                    choice.part_name = cmd.part_name;
                } else {
                    choice.mode = WardrobeSlotMode::Vanilla;
                }
                if (apply_wardrobe_slot_to_part_mgr(part_mgr, spouse.spouse_char_idx, cmd.slot, choice)) {
                    wardrobe_outfits_.set_slot_choice(spouse.spouse_char_idx, cmd.slot, choice);
                    outfits_modified = true;
                    if (cfg.enable_companion_mind) {
                        const MindEvent w_ev = (choice.mode == WardrobeSlotMode::Hidden)
                            ? MindEvent::WardrobeHideSlot
                            : MindEvent::WardrobeChange;
                        const WitchSchool ws = lookup_witch_school(spouse.spouse_char_idx);
                        {
                            std::lock_guard<std::mutex> lock(mind_mutex_);
                            last_mind_emotion_ = mind_engine_.record_event(spouse.spouse_char_idx, ws, w_ev, now_ms);
                        }
                        last_mind_spouse_char_idx_ = spouse.spouse_char_idx;
                        if (cfg.enable_mind_reactions && choice.mode == WardrobeSlotMode::Custom) {
                            fire_spouse_banter(BanterEvent::WardrobeChange, cfg, now_ms);
                        }
                    }
                    nax::Logger::instance().info(
                        "Wardrobe: applied slot=%s mode=%s part='%s' onto '%s' (charIdx=%u).",
                        wardrobe_slot_key(cmd.slot),
                        choice.mode == WardrobeSlotMode::Custom ? "Custom" :
                            (choice.mode == WardrobeSlotMode::Hidden ? "Hidden" : "Vanilla"),
                        choice.part_name.c_str(),
                        wardrobe_last_spouse_name_.c_str(),
                        static_cast<unsigned>(spouse.spouse_char_idx));
                } else {
                    nax::Logger::instance().warn(
                        "Wardrobe: failed to apply slot=%s part='%s' onto '%s' (charIdx=%u).",
                        wardrobe_slot_key(cmd.slot),
                        choice.part_name.c_str(),
                        wardrobe_last_spouse_name_.c_str(),
                        static_cast<unsigned>(spouse.spouse_char_idx));
                    snapshot_needs_push = true;
                }
            }
        }
    } else if (!wardrobe_cmds.empty()) {
        snapshot_needs_push = true;
    }

    if (outfits_modified) {
        if (!wardrobe_ini_path_.empty() && save_wardrobe_outfits_file(wardrobe_ini_path_, wardrobe_outfits_)) {
            get_wardrobe_file_mtime(wardrobe_ini_path_, wardrobe_ini_mtime_);
        }
        snapshot_needs_push = true;
    }

    // 5. Refresh live attached parts snapshot when overlay is open or state changed.
    if (snapshot_needs_push || (wardrobe_overlay_.is_visible() && (now_ms - last_wardrobe_snapshot_ms_) >= 500u)) {
        for (auto& s : wardrobe_last_live_parts_) {
            s.clear();
        }
        RawAttachedPart attached[kMaxAttachedPartsRead]{};
        size_t attached_cnt = 0;
        if (seh_read_attached_parts(part_mgr, attached, kMaxAttachedPartsRead, attached_cnt)) {
            for (size_t i = 0; i < attached_cnt; ++i) {
                WardrobeSlot pslot = WardrobeSlot::UpperBody;
                NpcGender pgender = NpcGender::Unknown;
                if (classify_part_prefab_name(attached[i].name, pslot, pgender)) {
                    auto& dst = wardrobe_last_live_parts_[static_cast<size_t>(pslot)];
                    if (dst.empty()) {
                        dst = attached[i].name;
                    }
                }
            }
        }
        last_wardrobe_snapshot_ms_ = now_ms;
        publish_wardrobe_snapshot(cfg, true);
    }
}

namespace {

// ============================================================================
// v1.10.0 Real Lip-to-Lip Kiss: Zero-Code-Patch IPoseModifier Vtable Hooks
// ============================================================================
constexpr size_t kPoseModVtableSlots = 93;
constexpr size_t kPoseModSlotDtor = 0;
constexpr size_t kPoseModSlotPhase = 83; // vtable[+0x298] -> phase byte (1 = post-anim pose pass)
constexpr size_t kPoseModSlotEval = 90;  // vtable[+0x2D0] -> eval(this, dt, mgr, pose_ctx)
constexpr size_t kPoseModMgrMaxSlots = 45; // 0x2D verified at 0x3D46381
constexpr size_t kMaxPoseHooksPerActor = 4;
constexpr size_t kMaxTotalPoseHooks = 16; // Static pool; slots are only reused once unhooked or destroyed.

using FnPoseModDtor = void*(__fastcall*)(void* self, unsigned int flags);
using FnPoseModPhase = uint8_t(__fastcall*)(void* self);
using FnPoseModEval = uint8_t(__fastcall*)(void* self, float dt, void* mgr, void* pose_ctx);

using FnFindBoneByHash = int32_t(__fastcall*)(const void* skel_plus_0x20, uint32_t bone_hash);
using FnGetBonePtr = Mat4*(__fastcall*)(uint16_t bone_idx, void* local_mats_holder, int8_t lod_level, void* bone_pose_holder);
using FnGetBoneTransform = void(__fastcall*)(Mat4* out_model_mat, int32_t bone_idx, void* bone_pose_holder, void* local_mats_holder, int8_t lod_level);
using FnSetBoneTransform = void(__fastcall*)(uint16_t bone_idx, const Mat4* new_local_mat, void* local_mats_holder, int8_t lod_level, void* skel);

struct PoseModHookSlot {
    alignas(16) uintptr_t vtable_storage[kPoseModVtableSlots + 1] = {};
    // Once bound to a specific original vtable class, vtable_storage/orig_vtable/orig_dtor/orig_eval stay immutable forever.
    std::atomic<uintptr_t*> bound_orig_vtable{nullptr};
    std::atomic<uint32_t> in_flight{0};
    std::atomic<void*> mod_obj{nullptr};
    std::atomic<void*> expected_mgr{nullptr};
    std::atomic<uintptr_t*> orig_vtable{nullptr};
    std::atomic<FnPoseModDtor> orig_dtor{nullptr};
    std::atomic<FnPoseModEval> orig_eval{nullptr};
    std::atomic<uint8_t> is_player{0};
    std::atomic<uint8_t> is_primary_solver{0};
    std::atomic<uint8_t> suppress_during_kiss{0};
    std::atomic<uint8_t> mgr_slot_idx{0xFF};
};

struct PoseSlotInFlightGuard {
    std::atomic<uint32_t>& counter;
    explicit PoseSlotInFlightGuard(std::atomic<uint32_t>& c) noexcept : counter(c) {
        counter.fetch_add(1u, std::memory_order_acq_rel);
    }
    ~PoseSlotInFlightGuard() noexcept {
        counter.fetch_sub(1u, std::memory_order_acq_rel);
    }
};

PoseModHookSlot g_pose_hooks[kMaxTotalPoseHooks]{};

bool has_any_active_pose_hook() noexcept {
    for (size_t i = 0; i < kMaxTotalPoseHooks; ++i) {
        if (g_pose_hooks[i].mod_obj.load(std::memory_order_acquire) != nullptr) {
            return true;
        }
    }
    return false;
}

struct KissRuntimeStateSnapshot {
    KissSequenceMode mode = KissSequenceMode::None;
    uint32_t spouse_actor_key = 0;
    uint64_t start_ms = 0;
    uint64_t cancel_ms = 0;
    float duration_sec = 5.5f;
    float head_tilt_deg = 13.0f;
    Vec3 player_start_world{};
    bool has_player_start_world = false;
    KissAnchor locked_anchor{};
};

// Lock-free seqlock containers shared between simulation thread and animation evaluation thread(s).
// Zero heap allocations and zero mutex locks inside pose callbacks.
struct AtomicKissStateBox {
    std::atomic<uint32_t> seq{0};
    KissRuntimeStateSnapshot data{};
};

struct AtomicTelemetryBox {
    std::atomic<uint32_t> seq{0};
    KissActorTelemetry data{};
};

AtomicKissStateBox g_kiss_state_box{};
AtomicTelemetryBox g_kiss_telemetry_box[2]{};  // [0] = player pre-kiss, [1] = spouse pre-kiss
AtomicTelemetryBox g_kiss_post_pose_box[2]{};  // [0] = player post-glide/head, [1] = spouse post-glide/head
std::atomic<uint32_t> g_kiss_eval_frames[2]{};
std::atomic<uint32_t> g_kiss_applied_frames[2]{};

void write_kiss_state_snapshot(const KissRuntimeStateSnapshot& src) noexcept {
    const uint32_t s = g_kiss_state_box.seq.load(std::memory_order_relaxed);
    g_kiss_state_box.seq.store(s + 1u, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_acq_rel);
    g_kiss_state_box.data = src;
    std::atomic_thread_fence(std::memory_order_release);
    g_kiss_state_box.seq.store(s + 2u, std::memory_order_release);
}

bool read_kiss_state_snapshot(KissRuntimeStateSnapshot& out) noexcept {
    for (int attempt = 0; attempt < 64; ++attempt) {
        const uint32_t s1 = g_kiss_state_box.seq.load(std::memory_order_acquire);
        if ((s1 & 1u) != 0u) {
            YieldProcessor();
            continue;
        }
        const KissRuntimeStateSnapshot tmp = g_kiss_state_box.data;
        std::atomic_thread_fence(std::memory_order_acquire);
        const uint32_t s2 = g_kiss_state_box.seq.load(std::memory_order_acquire);
        if (s1 == s2) {
            out = tmp;
            return true;
        }
        YieldProcessor();
    }
    return false;
}

void write_telemetry_box(AtomicTelemetryBox& box, const KissActorTelemetry& src) noexcept {
    const uint32_t s = box.seq.load(std::memory_order_relaxed);
    box.seq.store(s + 1u, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_acq_rel);
    box.data = src;
    std::atomic_thread_fence(std::memory_order_release);
    box.seq.store(s + 2u, std::memory_order_release);
}

bool read_telemetry_box(const AtomicTelemetryBox& box, KissActorTelemetry& out) noexcept {
    for (int attempt = 0; attempt < 64; ++attempt) {
        const uint32_t s1 = box.seq.load(std::memory_order_acquire);
        if ((s1 & 1u) != 0u) {
            YieldProcessor();
            continue;
        }
        const KissActorTelemetry tmp = box.data;
        std::atomic_thread_fence(std::memory_order_acquire);
        const uint32_t s2 = box.seq.load(std::memory_order_acquire);
        if (s1 == s2) {
            out = tmp;
            return true;
        }
        YieldProcessor();
    }
    return false;
}

void write_actor_telemetry(int idx, const KissActorTelemetry& src) noexcept {
    write_telemetry_box(g_kiss_telemetry_box[idx & 1], src);
}

bool read_actor_telemetry(int idx, KissActorTelemetry& out) noexcept {
    return read_telemetry_box(g_kiss_telemetry_box[idx & 1], out);
}

struct MoodExpressionSnapshot {
    bool active = false;
    SpouseExpressionPose pose{};
};

struct AtomicExpressionBox {
    std::atomic<uint32_t> seq{0};
    MoodExpressionSnapshot data{};
};

AtomicExpressionBox g_mood_expression_box{};
std::atomic_flag g_mood_expression_writer_lock = ATOMIC_FLAG_INIT;

void write_expression_snapshot(const MoodExpressionSnapshot& src) noexcept {
    while (g_mood_expression_writer_lock.test_and_set(std::memory_order_acquire)) {
        YieldProcessor();
    }
    const uint32_t s = g_mood_expression_box.seq.load(std::memory_order_relaxed);
    g_mood_expression_box.seq.store(s + 1u, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_acq_rel);
    g_mood_expression_box.data = src;
    std::atomic_thread_fence(std::memory_order_release);
    g_mood_expression_box.seq.store(s + 2u, std::memory_order_release);
    g_mood_expression_writer_lock.clear(std::memory_order_release);
}

bool read_expression_snapshot(MoodExpressionSnapshot& out) noexcept {
    for (int attempt = 0; attempt < 32; ++attempt) {
        const uint32_t s1 = g_mood_expression_box.seq.load(std::memory_order_acquire);
        if ((s1 & 1u) != 0u) {
            YieldProcessor();
            continue;
        }
        const MoodExpressionSnapshot tmp = g_mood_expression_box.data;
        std::atomic_thread_fence(std::memory_order_acquire);
        const uint32_t s2 = g_mood_expression_box.seq.load(std::memory_order_acquire);
        if (s1 == s2) {
            out = tmp;
            return true;
        }
        YieldProcessor();
    }
    return false;
}

bool seh_find_self_client_player(const ResolvedSpouseSymbols& syms, const void*& out_self_player) noexcept {
    out_self_player = nullptr;
    if (!syms.g_game_client) {
        return false;
    }
    __try {
        const auto* gc = reinterpret_cast<const uint8_t*>(*syms.g_game_client);
        if (!gc) return false;
        const auto* actor_mgr = *reinterpret_cast<const uint8_t* const*>(gc + 0x30);
        if (!actor_mgr) return false;
        const auto* sp = *reinterpret_cast<const uint8_t* const*>(actor_mgr + 0x50);
        if (!sp || reinterpret_cast<uintptr_t>(sp) < 0x10000u) return false;
        out_self_player = sp;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_self_player = nullptr;
        return false;
    }
}

bool seh_resolve_actor_pose_mod_mgr(const ResolvedSpouseSymbols& syms, const void* client_actor, void*& out_pm_mgr) noexcept {
    out_pm_mgr = nullptr;
    if (!client_actor || syms.scene_pose_mod_mgr_offset < 0x100u || syms.scene_pose_mod_mgr_offset > 0x1000u) {
        return false;
    }
    __try {
        const auto* actor = reinterpret_cast<const uint8_t*>(client_actor);
        const auto* comps = *reinterpret_cast<const uint8_t* const*>(actor + 0x68);
        if (!comps || reinterpret_cast<uintptr_t>(comps) < 0x10000u) return false;
        const auto* scene_comp = *reinterpret_cast<const uint8_t* const*>(comps + 0x40);
        if (!scene_comp || reinterpret_cast<uintptr_t>(scene_comp) < 0x10000u) return false;
        const auto* scene_wrap = *reinterpret_cast<const uint8_t* const*>(scene_comp + 0x130);
        if (!scene_wrap || reinterpret_cast<uintptr_t>(scene_wrap) < 0x10000u) return false;
        const auto* scene_ptr = *reinterpret_cast<const uint8_t* const*>(scene_wrap);
        if (!scene_ptr || reinterpret_cast<uintptr_t>(scene_ptr) < 0x10000u) return false;
        const auto* scene_obj = *reinterpret_cast<const uint8_t* const*>(scene_ptr + 0x08);
        if (!scene_obj || reinterpret_cast<uintptr_t>(scene_obj) < 0x10000u) return false;
        // Verified at five engine call sites (0x31b136f, 0x31b3b4d, 0x6cf5b3, 0x7f7d27, 0x7f8afb):
        //   scene_obj (+0xB0 = CharacterPartManager*) holds the main body SceneObject smart pointer at +0x50:
        //   inner_scene_ptr = *(scene_obj + 0x50) -> inner_scene_obj = *(inner_scene_ptr + 0x08) ->
        //   check inner_scene_obj[0x15] == 0 -> CharacterScene* = inner_scene_obj - 0x28 ->
        //   PoseModifierManager* = *(CharacterScene + scene_pose_mod_mgr_offset [0x230]).
        const auto* inner_scene_ptr = *reinterpret_cast<const uint8_t* const*>(scene_obj + 0x50);
        if (!inner_scene_ptr || reinterpret_cast<uintptr_t>(inner_scene_ptr) < 0x10000u) return false;
        const auto* inner_scene_obj = *reinterpret_cast<const uint8_t* const*>(inner_scene_ptr + 0x08);
        if (!inner_scene_obj || reinterpret_cast<uintptr_t>(inner_scene_obj) < 0x10000u) return false;
        if (inner_scene_obj[0x15] != 0u) return false;
        const auto* char_scene = inner_scene_obj - 0x28u;
        const uintptr_t cs_vt = *reinterpret_cast<const uintptr_t*>(char_scene);
        if (!is_in_range(cs_vt, syms.module_base, syms.image_size)) return false;
        void* pm_mgr = *reinterpret_cast<void* const*>(char_scene + syms.scene_pose_mod_mgr_offset);
        if (!pm_mgr || reinterpret_cast<uintptr_t>(pm_mgr) < 0x10000u) return false;
        out_pm_mgr = pm_mgr;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_pm_mgr = nullptr;
        return false;
    }
}

struct LiveBoneCtx {
    Mat4 world_mat{};
    Mat4 inv_world_mat{};
    const ResolvedSpouseSymbols* syms = nullptr;
    void* bone_pose_holder = nullptr;
    void* skel = nullptr;
    void* local_mats_holder = nullptr;
    const uint8_t* bone_info_arr = nullptr;
    uint32_t bone_count = 0;
    int8_t lod_level = 0;

    int32_t find_bone(uint32_t hash) const noexcept {
        const int32_t idx = reinterpret_cast<FnFindBoneByHash>(syms->fn_find_bone_by_hash)(
            reinterpret_cast<const uint8_t*>(skel) + 0x20, hash);
        if (idx < 0 || static_cast<uint32_t>(idx) >= bone_count) {
            return -1;
        }
        return idx;
    }

    int32_t parent_of(int32_t bone_idx) const noexcept {
        if (bone_idx < 0 || static_cast<uint32_t>(bone_idx) >= bone_count || !bone_info_arr) {
            return -1;
        }
        const int32_t p = *reinterpret_cast<const int32_t*>(bone_info_arr + static_cast<size_t>(bone_idx) * 0xB0u + 0x84u);
        return (p >= 0 && static_cast<uint32_t>(p) < bone_count) ? p : -1;
    }

    bool read_local(int32_t bone_idx, Mat4& out) const noexcept {
        if (bone_idx < 0 || static_cast<uint32_t>(bone_idx) >= bone_count) return false;
        const Mat4* p = reinterpret_cast<FnGetBonePtr>(syms->fn_get_bone_ptr)(
            static_cast<uint16_t>(bone_idx), local_mats_holder, lod_level, bone_pose_holder);
        if (!p || reinterpret_cast<uintptr_t>(p) < 0x10000u) return false;
        out = *p;
        return is_finite_mat4(out);
    }

    bool read_world(int32_t bone_idx, Mat4& out) const noexcept {
        if (bone_idx < 0 || static_cast<uint32_t>(bone_idx) >= bone_count) return false;
        Mat4 model_m{};
        reinterpret_cast<FnGetBoneTransform>(syms->fn_get_bone_transform)(
            &model_m, bone_idx, bone_pose_holder, local_mats_holder, lod_level);
        if (!is_finite_mat4(model_m)) return false;
        out = mat4_mul(model_m, world_mat);
        return is_finite_mat4(out);
    }

    void write_local(int32_t bone_idx, const Mat4& m) const noexcept {
        if (bone_idx < 0 || static_cast<uint32_t>(bone_idx) >= bone_count || !is_finite_mat4(m)) return;
        reinterpret_cast<FnSetBoneTransform>(syms->fn_set_bone_transform)(
            static_cast<uint16_t>(bone_idx), &m, local_mats_holder, lod_level, skel);
    }
};

// Reads live face orientation & lip world position using facial landmarks when available (or calibrated Head fallback).
void sample_live_face_state(
    const LiveBoneCtx& bc,
    int32_t idx_head,
    int32_t idx_lip_l,
    int32_t idx_lip_r,
    int32_t idx_eye_l,
    int32_t idx_eye_r,
    Vec3& out_head_pos,
    Vec3& out_lip_pos,
    Vec3& out_face_fwd,
    Vec3& out_face_up,
    Vec3& out_face_left) noexcept {
    Mat4 head_w{};
    if (!bc.read_world(idx_head, head_w)) {
        out_head_pos = mat4_translation(bc.world_mat);
        out_lip_pos = out_head_pos;
        out_face_fwd = Vec3{0.0f, 0.0f, -1.0f};
        out_face_up = Vec3{0.0f, 1.0f, 0.0f};
        out_face_left = Vec3{1.0f, 0.0f, 0.0f};
        return;
    }
    out_head_pos = mat4_translation(head_w);

    // Verified from phm_01.pab / phw_01.pab bind pose: Head row0 = Up, row1 = Left, row2 = Face Forward.
    out_face_up = vec_normalize(Vec3{head_w.m[0][0], head_w.m[0][1], head_w.m[0][2]}, Vec3{0.0f, 1.0f, 0.0f});
    out_face_left = vec_normalize(Vec3{head_w.m[1][0], head_w.m[1][1], head_w.m[1][2]}, Vec3{1.0f, 0.0f, 0.0f});
    out_face_fwd = vec_normalize(Vec3{head_w.m[2][0], head_w.m[2][1], head_w.m[2][2]}, Vec3{0.0f, 0.0f, -1.0f});
    out_lip_pos = mat4_transform_point(Vec3{-0.008f, 0.0f, 0.105f}, head_w);

    Mat4 lip_l_w{}, lip_r_w{};
    if (bc.lod_level == 0 && idx_lip_l >= 0 && idx_lip_r >= 0 &&
        bc.read_world(idx_lip_l, lip_l_w) && bc.read_world(idx_lip_r, lip_r_w)) {
        out_lip_pos = vec_lerp(mat4_translation(lip_l_w), mat4_translation(lip_r_w), 0.5f);
    }
    (void)idx_eye_l;
    (void)idx_eye_r;
}

void seh_publish_and_apply_kiss_pose(
    bool is_player,
    void* pose_ctx,
    const KissRuntimeStateSnapshot& kiss_state,
    const KissPhaseWeights& w) noexcept {
    if (!pose_ctx || !g_server_syms_ready.load(std::memory_order_acquire)) {
        return;
    }
    const ResolvedSpouseSymbols& syms = g_server_syms;
    if (!syms.can_run_real_lip_kiss()) {
        return;
    }

    __try {
        const auto* pctx = reinterpret_cast<const uint8_t*>(pose_ctx);
        LiveBoneCtx bc{};
        bc.syms = &syms;
        bc.bone_pose_holder = *reinterpret_cast<void* const*>(pctx + 0x68);
        bc.skel = *reinterpret_cast<void* const*>(pctx + 0x70);
        if (!bc.skel && bc.bone_pose_holder) {
            bc.skel = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(bc.bone_pose_holder) + 0x68);
        }
        bc.local_mats_holder = *reinterpret_cast<void* const*>(pctx + 0x80);
        bc.lod_level = *reinterpret_cast<const int8_t*>(pctx + 0x1E5);
        if (!bc.bone_pose_holder || !bc.skel || !bc.local_mats_holder || bc.lod_level < 0 || bc.lod_level > 4) {
            return;
        }
        const auto* sk = reinterpret_cast<const uint8_t*>(bc.skel);
        if (sk[0x15] == 1u) {
            return; // Skeleton resource is unloading (matches PoseModifierEyeBlink::eval guard).
        }
        std::memcpy(&bc.world_mat, pctx + 0x128, sizeof(Mat4));
        if (!mat4_invert_affine(bc.world_mat, bc.inv_world_mat)) {
            return;
        }
        bc.bone_count = *reinterpret_cast<const uint32_t*>(sk + 0x50);
        bc.bone_info_arr = *reinterpret_cast<const uint8_t* const*>(sk + 0x58);
        if (bc.bone_count < 32u || bc.bone_count > 2048u || !bc.bone_info_arr) {
            return;
        }

        const int32_t idx_bip01 = bc.find_bone(bone_hash::kBip01);
        const int32_t idx_pelvis = bc.find_bone(bone_hash::kPelvis);
        const int32_t idx_spine = bc.find_bone(bone_hash::kSpine);
        const int32_t idx_spine1 = bc.find_bone(bone_hash::kSpine1);
        const int32_t idx_spine2 = bc.find_bone(bone_hash::kSpine2);
        const int32_t idx_neck = bc.find_bone(bone_hash::kNeck);
        const int32_t idx_head = bc.find_bone(bone_hash::kHead);
        const int32_t idx_lip_l = bc.find_bone(bone_hash::kLip00L);
        const int32_t idx_lip_r = bc.find_bone(bone_hash::kLip00R);
        const int32_t idx_eye_l = bc.find_bone(bone_hash::kEyeballL);
        const int32_t idx_eye_r = bc.find_bone(bone_hash::kEyeballR);
        if (idx_bip01 < 0 || idx_pelvis < 0 || idx_spine2 < 0 || idx_neck < 0 || idx_head < 0) {
            return;
        }

        Mat4 pelvis_w{}, chest_w{};
        if (!bc.read_world(idx_pelvis, pelvis_w) || !bc.read_world(idx_spine2, chest_w)) {
            return;
        }

        Vec3 head_pos{}, lip_pos{}, face_fwd{}, face_up{}, face_left{};
        sample_live_face_state(bc, idx_head, idx_lip_l, idx_lip_r, idx_eye_l, idx_eye_r,
            head_pos, lip_pos, face_fwd, face_up, face_left);

        // Always publish fresh pre-kiss vanilla world telemetry for this actor.
        KissActorTelemetry tel{};
        tel.world_pos = mat4_translation(bc.world_mat);
        tel.pelvis_world = mat4_translation(pelvis_w);
        tel.chest_world = mat4_translation(chest_w);
        tel.head_world = head_pos;
        tel.lip_world = lip_pos;
        tel.head_left_world = face_left;
        tel.head_fwd_world = face_fwd;
        tel.tick_ms = GetTickCount64();
        tel.valid = true;
        const int self_idx = is_player ? 0 : 1;
        write_actor_telemetry(self_idx, tel);
        g_kiss_eval_frames[self_idx].fetch_add(1u, std::memory_order_relaxed);

        // Real-time audio-driven lip-sync on the married spouse when speaking a custom voiced banter clip
        // (runs cleanly whenever not in active lip-to-lip contact, including right as lips part after a kiss).
        const bool kiss_inactive_or_releasing =
            (kiss_state.mode == KissSequenceMode::None || w.finished || w.kiss_w < 0.25f);
        bool speech_lip_sync_active = false;
        if (!is_player && bc.lod_level == 0 && kiss_inactive_or_releasing) {
            float mouth_open = 0.0f;
            float lip_round = 0.0f;
            if (spouse_voice_player().sample_lip_sync(GetTickCount64(), mouth_open, lip_round)) {
                speech_lip_sync_active = true;
                const float speech_w = (kiss_state.mode == KissSequenceMode::None || w.finished)
                    ? 1.0f
                    : std::clamp((0.25f - w.kiss_w) / 0.25f, 0.0f, 1.0f);
                const float mo = mouth_open * speech_w;
                const float lr = lip_round * speech_w;
                if (mo > 0.005f) {
                    for (uint32_t h : bone_hash::kUpperLipCenter) {
                        const int32_t b = bc.find_bone(h);
                        Mat4 m{};
                        if (b >= 0 && bc.read_local(b, m)) {
                            m.m[3][0] += 0.0020f * lr;
                            m.m[3][1] += 0.0026f * mo;
                            bc.write_local(b, m);
                        }
                    }
                    for (uint32_t h : bone_hash::kUpperInnerLip) {
                        const int32_t b = bc.find_bone(h);
                        Mat4 m{};
                        if (b >= 0 && bc.read_local(b, m)) {
                            m.m[3][0] += 0.0016f * lr;
                            m.m[3][1] += 0.0020f * mo;
                            bc.write_local(b, m);
                        }
                    }
                    for (uint32_t h : bone_hash::kLowerLipCenter) {
                        const int32_t b = bc.find_bone(h);
                        Mat4 m{};
                        if (b >= 0 && bc.read_local(b, m)) {
                            m.m[3][0] += 0.0018f * lr - 0.0012f * mo;
                            m.m[3][1] -= 0.0092f * mo;
                            bc.write_local(b, m);
                        }
                    }
                    for (uint32_t h : bone_hash::kLowerInnerLip) {
                        const int32_t b = bc.find_bone(h);
                        Mat4 m{};
                        if (b >= 0 && bc.read_local(b, m)) {
                            m.m[3][0] += 0.0014f * lr - 0.0010f * mo;
                            m.m[3][1] -= 0.0080f * mo;
                            bc.write_local(b, m);
                        }
                    }
                    for (uint32_t h : bone_hash::kLowerChinCenter) {
                        const int32_t b = bc.find_bone(h);
                        Mat4 m{};
                        if (b >= 0 && bc.read_local(b, m)) {
                            m.m[3][0] -= 0.0024f * mo;
                            m.m[3][1] -= 0.0115f * mo;
                            bc.write_local(b, m);
                        }
                    }
                    for (uint32_t h : bone_hash::kLipCornerL) {
                        const int32_t b = bc.find_bone(h);
                        Mat4 m{};
                        if (b >= 0 && bc.read_local(b, m)) {
                            m.m[3][1] += 0.0014f * speech_w;
                            m.m[3][2] += -0.0022f * lr + 0.0012f * mo;
                            bc.write_local(b, m);
                        }
                    }
                    for (uint32_t h : bone_hash::kLipCornerR) {
                        const int32_t b = bc.find_bone(h);
                        Mat4 m{};
                        if (b >= 0 && bc.read_local(b, m)) {
                            m.m[3][1] += 0.0014f * speech_w;
                            m.m[3][2] += 0.0022f * lr - 0.0012f * mo;
                            bc.write_local(b, m);
                        }
                    }
                }
            }
        }

        // Continuous procedural facial expressions from Companion Mind (zero heap allocations, strictly yields during kiss).
        if (!is_player && bc.lod_level == 0 && (kiss_state.mode == KissSequenceMode::None || w.finished)) {
            MoodExpressionSnapshot expr_snap{};
            if (read_expression_snapshot(expr_snap) && expr_snap.active) {
                const SpouseExpressionPose& ep = expr_snap.pose;

                // 1. Eyebrows (raise, furrow, or worried inner-lift/outer-drop).
                const float inner_brow_y = (ep.brow_raise * 0.0038f) + (ep.brow_worry * 0.0036f);
                const float inner_brow_in = (ep.brow_raise < 0.0f ? (-ep.brow_raise * 0.0022f) : 0.0f) + (ep.brow_worry * 0.0016f);
                const float mid_brow_y = (ep.brow_raise * 0.0040f) + (ep.brow_worry * 0.0008f);
                const float outer_brow_y = (ep.brow_raise * 0.0030f) - (ep.brow_worry * 0.0022f);
                if (std::fabs(inner_brow_y) > 1e-4f || std::fabs(inner_brow_in) > 1e-4f) {
                    const int32_t b_il = bc.find_bone(bone_hash::kBrowInner[0]);
                    const int32_t b_ir = bc.find_bone(bone_hash::kBrowInner[1]);
                    Mat4 m{};
                    if (b_il >= 0 && bc.read_local(b_il, m)) {
                        m.m[3][1] += inner_brow_y;
                        m.m[3][2] -= inner_brow_in;
                        bc.write_local(b_il, m);
                    }
                    if (b_ir >= 0 && bc.read_local(b_ir, m)) {
                        m.m[3][1] += inner_brow_y;
                        m.m[3][2] += inner_brow_in;
                        bc.write_local(b_ir, m);
                    }
                    const int32_t b_c = bc.find_bone(bone_hash::kBrowCenter);
                    if (b_c >= 0 && bc.read_local(b_c, m)) {
                        m.m[3][1] += ep.brow_raise * 0.0024f;
                        bc.write_local(b_c, m);
                    }
                }
                if (std::fabs(mid_brow_y) > 1e-4f) {
                    for (uint32_t h : bone_hash::kBrowMid) {
                        const int32_t b = bc.find_bone(h);
                        Mat4 m{};
                        if (b >= 0 && bc.read_local(b, m)) {
                            m.m[3][1] += mid_brow_y;
                            bc.write_local(b, m);
                        }
                    }
                }
                if (std::fabs(outer_brow_y) > 1e-4f) {
                    for (uint32_t h : bone_hash::kBrowOuter) {
                        const int32_t b = bc.find_bone(h);
                        Mat4 m{};
                        if (b >= 0 && bc.read_local(b, m)) {
                            m.m[3][1] += outer_brow_y;
                            bc.write_local(b, m);
                        }
                    }
                }

                // 2. Eyelids and upper cheeks (Duchenne smile lift, combat squint, or affectionate soft gaze).
                if (ep.eye_squint > 0.01f) {
                    for (uint32_t h : bone_hash::kLowerEyelid) {
                        const int32_t b = bc.find_bone(h);
                        Mat4 m{};
                        if (b >= 0 && bc.read_local(b, m)) {
                            m.m[3][1] += 0.0020f * ep.eye_squint;
                            bc.write_local(b, m);
                        }
                    }
                    for (uint32_t h : bone_hash::kUpperCheek) {
                        const int32_t b = bc.find_bone(h);
                        Mat4 m{};
                        if (b >= 0 && bc.read_local(b, m)) {
                            m.m[3][1] += 0.0026f * ep.eye_squint;
                            bc.write_local(b, m);
                        }
                    }
                }
                if (ep.eye_soft > 0.01f) {
                    for (uint32_t h : bone_hash::kUpperEyelidPrimary) {
                        const int32_t b = bc.find_bone(h);
                        Mat4 m{};
                        if (b >= 0 && bc.read_local(b, m)) {
                            m.m[3][1] -= 0.0016f * ep.eye_soft;
                            bc.write_local(b, m);
                        }
                    }
                }

                // 3. Lip corners (smile or subtle grumpy/worried drop; skip if audio lip-sync is currently speaking).
                if (!speech_lip_sync_active && std::fabs(ep.smile) > 0.01f) {
                    const float dy = (ep.smile > 0.0f) ? (0.0040f * ep.smile) : (0.0028f * ep.smile);
                    const float dz = (ep.smile > 0.0f) ? (0.0020f * ep.smile) : (0.0008f * ep.smile);
                    for (uint32_t h : bone_hash::kLipCornerL) {
                        const int32_t b = bc.find_bone(h);
                        Mat4 m{};
                        if (b >= 0 && bc.read_local(b, m)) {
                            m.m[3][1] += dy;
                            m.m[3][2] += dz;
                            bc.write_local(b, m);
                        }
                    }
                    for (uint32_t h : bone_hash::kLipCornerR) {
                        const int32_t b = bc.find_bone(h);
                        Mat4 m{};
                        if (b >= 0 && bc.read_local(b, m)) {
                            m.m[3][1] += dy;
                            m.m[3][2] -= dz;
                            bc.write_local(b, m);
                        }
                    }
                }

                // 4. Subtle head gaze toward Kliff (warm/close), ear-to-shoulder tilt, or grumpy aversion yaw.
                // Bip01 Head local axes (verified at sample_live_face_state): X=Up, Y=Left, Z=Face Forward.
                Mat4 head_local{};
                if (bc.read_local(idx_head, head_local)) {
                    bool head_modified = false;
                    if (ep.gaze_weight > 0.01f) {
                        KissActorTelemetry p_tel{};
                        const int32_t head_parent = bc.parent_of(idx_head);
                        Mat4 head_w{}, head_pw{};
                        if (head_parent >= 0 && read_actor_telemetry(0, p_tel) && p_tel.valid &&
                            bc.read_world(idx_head, head_w) && bc.read_world(head_parent, head_pw)) {
                            const Vec3 to_player = vec_sub(p_tel.head_world, head_pos);
                            const float d = vec_len(to_player);
                            if (d > 0.35f && d < 6.0f) {
                                const Vec3 target_fwd = vec_scale(to_player, 1.0f / d);
                                const Mat4 aimed = solve_local_aim_matrix(
                                    head_local, head_w, head_pw, face_fwd, face_up,
                                    target_fwd, Vec3{0.0f, 1.0f, 0.0f}, 0.22f, ep.gaze_weight * 0.55f);
                                if (is_finite_mat4(aimed)) {
                                    head_local = aimed;
                                    head_modified = true;
                                }
                            }
                        }
                    }
                    if (std::fabs(ep.head_tilt_rad) > 0.005f || std::fabs(ep.gaze_avert_rad) > 0.005f) {
                        Mat4 delta = mat4_identity();
                        if (std::fabs(ep.head_tilt_rad) > 0.005f) {
                            // Roll around Bip01 Head local +Z (Face Forward).
                            delta = mat4_mul(delta, mat4_axis_angle(Vec3{0.0f, 0.0f, 1.0f}, ep.head_tilt_rad));
                        }
                        if (std::fabs(ep.gaze_avert_rad) > 0.005f) {
                            // Yaw around Bip01 Head local +X (Up).
                            delta = mat4_mul(delta, mat4_axis_angle(Vec3{1.0f, 0.0f, 0.0f}, ep.gaze_avert_rad));
                        }
                        const Mat4 target = mat4_mul(delta, head_local);
                        const Mat4 blended = blend_local_bone_rotation(head_local, target, 0.85f);
                        if (is_finite_mat4(blended)) {
                            head_local = blended;
                            head_modified = true;
                        }
                    }
                    if (head_modified && is_finite_mat4(head_local)) {
                        bc.write_local(idx_head, head_local);
                    }
                }
            }
        }

        if (kiss_state.mode == KissSequenceMode::None || w.finished ||
            (w.body_w <= 1e-4f && w.kiss_w <= 1e-4f && w.eye_w <= 1e-4f)) {
            return;
        }
        g_kiss_applied_frames[self_idx].fetch_add(1u, std::memory_order_relaxed);

        // Resolve shared world-space lip contact anchor (locked once both actors report valid telemetry).
        KissAnchor anchor = kiss_state.locked_anchor;
        KissActorTelemetry partner_tel{};
        read_actor_telemetry(is_player ? 1 : 0, partner_tel);
        if (!anchor.valid && partner_tel.valid) {
            anchor = is_player
                ? compute_kiss_anchor(tel, partner_tel, kiss_state.head_tilt_deg)
                : compute_kiss_anchor(partner_tel, tel, kiss_state.head_tilt_deg);
        }
        if (!anchor.valid) {
            return;
        }

        const Vec3 world_up{0.0f, 1.0f, 0.0f};
        const Vec3 own_fwd = is_player ? anchor.axis_p2s : vec_scale(anchor.axis_p2s, -1.0f);
        // Shared world-space lateral axis (player's left) so both partners sway together as one living embrace.
        const Vec3 anchor_left = vec_normalize(vec_cross(anchor.axis_p2s, world_up), Vec3{1.0f, 0.0f, 0.0f});
        const Vec3 coupled_sway_xz = vec_scale(anchor_left, w.body_sway_m);

        // 1. Smooth horizontal embrace glide + dynamic intimacy pull + coupled body sway on Bip01 root bone.
        const float desired_pelvis_half_sep = std::clamp(0.232f + w.pelvis_pull_m, 0.195f, 0.255f);
        Mat4 bip01_local{};
        if (bc.read_local(idx_bip01, bip01_local) && w.body_w > 1e-4f) {
            const Vec3 swayed_mid_xz = vec_add(anchor.mid_xz, coupled_sway_xz);
            const Vec3 desired_pelvis_xz = is_player
                ? vec_sub(swayed_mid_xz, vec_scale(anchor.axis_p2s, desired_pelvis_half_sep))
                : vec_add(swayed_mid_xz, vec_scale(anchor.axis_p2s, desired_pelvis_half_sep));
            Vec3 dxz = vec_sub(desired_pelvis_xz, Vec3{tel.pelvis_world.x, 0.0f, tel.pelvis_world.z});
            dxz.y = 0.0f;
            dxz = vec_scale(vec_clamp_len(dxz, 0.55f), w.body_w);
            const Vec3 local_delta = mat4_transform_dir(dxz, bc.inv_world_mat);
            bip01_local.m[3][0] += local_delta.x;
            bip01_local.m[3][1] += local_delta.y;
            bip01_local.m[3][2] += local_delta.z;

            // Gently face Bip01 squarely toward partner using live shoulder-line chest forward.
            const int32_t idx_lua_pre = bc.find_bone(bone_hash::kLUpperArm);
            const int32_t idx_rua_pre = bc.find_bone(bone_hash::kRUpperArm);
            Mat4 lua_w{}, rua_w{}, bip01_w{};
            if (idx_lua_pre >= 0 && idx_rua_pre >= 0 &&
                bc.read_world(idx_lua_pre, lua_w) && bc.read_world(idx_rua_pre, rua_w) &&
                bc.read_world(idx_bip01, bip01_w)) {
                Vec3 sh_left = vec_sub(mat4_translation(lua_w), mat4_translation(rua_w));
                sh_left.y = 0.0f;
                const Vec3 cur_body_fwd = vec_normalize(vec_cross(world_up, vec_normalize(sh_left)), own_fwd);
                bip01_local = solve_local_aim_matrix(
                    bip01_local, bip01_w, bc.world_mat, cur_body_fwd, world_up, own_fwd, world_up,
                    1.05f, w.body_w * 0.65f);
            }
            bc.write_local(idx_bip01, bip01_local);
        }

        // 2. Straighten vanilla cheek-kiss hunch and drive living chest breathing, passionate lean-in, and coupled sway across Spine..Spine2.
        const int32_t spine_chain[3] = {idx_spine, idx_spine1, idx_spine2};
        const float spine_weights[3] = {0.42f, 0.58f, 0.74f};
        const float spine_max_ang[3] = {0.55f, 0.65f, 0.75f};
        const int32_t idx_lua = bc.find_bone(bone_hash::kLUpperArm);
        const int32_t idx_rua = bc.find_bone(bone_hash::kRUpperArm);
        if (idx_lua >= 0 && idx_rua >= 0 && w.body_w > 1e-4f) {
            const float dy_lean = anchor.lip_contact_world.y - tel.lip_world.y;
            const float lean_pitch = std::clamp(dy_lean * 0.25f + w.torso_lean_rad, -0.14f, 0.14f);
            const Vec3 spine_target_fwd = vec_normalize(
                vec_add(vec_scale(own_fwd, std::cos(lean_pitch)), vec_scale(world_up, std::sin(lean_pitch))),
                own_fwd);
            const Vec3 spine_target_left = vec_normalize(vec_cross(own_fwd, world_up), Vec3{1.0f, 0.0f, 0.0f});
            const Vec3 base_spine_up = vec_normalize(vec_cross(spine_target_left, spine_target_fwd), world_up);
            // Tilt both torsos in the SAME world-space sway direction (anchor_left) so they move warmly as a pair.
            const Vec3 spine_target_up = vec_normalize(
                vec_add(vec_scale(base_spine_up, std::cos(w.torso_sway_rad)), vec_scale(anchor_left, std::sin(w.torso_sway_rad))),
                base_spine_up);
            for (int si = 0; si < 3; ++si) {
                const int32_t bidx = spine_chain[si];
                if (bidx < 0) continue;
                const int32_t pidx = bc.parent_of(bidx);
                if (pidx < 0) continue;
                Mat4 loc_m{}, bone_w{}, parent_w{}, lua_w{}, rua_w{}, cur_pelvis_w{}, cur_neck_w{};
                if (!bc.read_local(bidx, loc_m) || !bc.read_world(bidx, bone_w) || !bc.read_world(pidx, parent_w) ||
                    !bc.read_world(idx_lua, lua_w) || !bc.read_world(idx_rua, rua_w) ||
                    !bc.read_world(idx_pelvis, cur_pelvis_w) || !bc.read_world(idx_neck, cur_neck_w)) {
                    continue;
                }
                // Measure the ACTUAL live torso up-vector (pelvis -> neck) so any vanilla cheek-kiss forward hunch
                // is genuinely straightened out instead of stacked on top of.
                const Vec3 cur_chest_up = vec_normalize(
                    vec_sub(mat4_translation(cur_neck_w), mat4_translation(cur_pelvis_w)), world_up);
                const Vec3 sh_left = vec_normalize(vec_sub(mat4_translation(lua_w), mat4_translation(rua_w)));
                const Vec3 cur_chest_fwd = vec_normalize(vec_cross(cur_chest_up, sh_left), own_fwd);
                const Mat4 new_loc = solve_local_aim_matrix(
                    loc_m, bone_w, parent_w, cur_chest_fwd, cur_chest_up, spine_target_fwd, spine_target_up,
                    spine_max_ang[si], w.body_w * spine_weights[si]);
                bc.write_local(bidx, new_loc);
            }
        }

        // 3. Exact World-Space Neck + Head Lip Aim with dynamic multi-beat complementary head tilt & kissing pitch interplay.
        if (w.kiss_w > 1e-4f) {
            Vec3 cur_head_pos{}, cur_lip_pos{}, cur_face_fwd{}, cur_face_up{}, cur_face_left{};
            sample_live_face_state(bc, idx_head, idx_lip_l, idx_lip_r, idx_eye_l, idx_eye_r,
                cur_head_pos, cur_lip_pos, cur_face_fwd, cur_face_up, cur_face_left);

            Vec3 target_fwd{}, target_up{};
            compute_kiss_face_basis(
                anchor, is_player, cur_head_pos, w.sway_rad, target_fwd, target_up,
                w.tilt_scale, w.head_nod_rad);

            // Neck takes 35% of the orientation delta first.
            const int32_t neck_parent = bc.parent_of(idx_neck);
            Mat4 neck_loc{}, neck_w{}, neck_pw{};
            if (neck_parent >= 0 && bc.read_local(idx_neck, neck_loc) &&
                bc.read_world(idx_neck, neck_w) && bc.read_world(neck_parent, neck_pw)) {
                const Mat4 new_neck = solve_local_aim_matrix(
                    neck_loc, neck_w, neck_pw, cur_face_fwd, cur_face_up, target_fwd, target_up,
                    0.65f, w.kiss_w * 0.35f);
                bc.write_local(idx_neck, new_neck);
            }

            // Re-sample Head after Neck update and lock Head directly onto the exact target lip orientation.
            sample_live_face_state(bc, idx_head, idx_lip_l, idx_lip_r, idx_eye_l, idx_eye_r,
                cur_head_pos, cur_lip_pos, cur_face_fwd, cur_face_up, cur_face_left);
            compute_kiss_face_basis(
                anchor, is_player, cur_head_pos, w.sway_rad, target_fwd, target_up,
                w.tilt_scale, w.head_nod_rad);

            const int32_t head_parent = bc.parent_of(idx_head);
            Mat4 head_loc{}, head_w{}, head_pw{};
            if (head_parent >= 0 && bc.read_local(idx_head, head_loc) &&
                bc.read_world(idx_head, head_w) && bc.read_world(head_parent, head_pw)) {
                const Mat4 new_head = solve_local_aim_matrix(
                    head_loc, head_w, head_pw, cur_face_fwd, cur_face_up, target_fwd, target_up,
                    1.15f, w.kiss_w);
                bc.write_local(idx_head, new_head);
            }

            // 4. Exact Millimeter Lip-to-Lip Contact Closure + dynamic kiss press / breath micro-part + coupled sway.
            sample_live_face_state(bc, idx_head, idx_lip_l, idx_lip_r, idx_eye_l, idx_eye_r,
                cur_head_pos, cur_lip_pos, cur_face_fwd, cur_face_up, cur_face_left);
            Vec3 target_lip = is_player ? anchor.player_target_lip : anchor.spouse_target_lip;
            target_lip = vec_add(target_lip, coupled_sway_xz);
            const float half_gap = 0.5f * w.lip_gap_m;
            target_lip = is_player
                ? vec_sub(target_lip, vec_scale(anchor.axis_p2s, half_gap))
                : vec_add(target_lip, vec_scale(anchor.axis_p2s, half_gap));
            target_lip.y += w.breath_m;
            Vec3 residual = vec_sub(target_lip, cur_lip_pos);
            Vec3 res_xz{residual.x, 0.0f, residual.z};
            res_xz = vec_clamp_len(res_xz, 0.38f);
            const float res_y = std::clamp(residual.y, -0.16f, 0.14f);
            const Vec3 clamped_res = vec_scale(Vec3{res_xz.x, res_y, res_xz.z}, w.kiss_w);

            if (bc.read_local(idx_bip01, bip01_local)) {
                const Vec3 loc_res = mat4_transform_dir(clamped_res, bc.inv_world_mat);
                bip01_local.m[3][0] += loc_res.x;
                bip01_local.m[3][1] += loc_res.y;
                bip01_local.m[3][2] += loc_res.z;
                if (is_finite_mat4(bip01_local)) {
                    bc.write_local(idx_bip01, bip01_local);
                }
            }
        }

        // Publish post-glide / post-head world telemetry so partner arm IK and live diagnostics see the solved pose.
        {
            Mat4 post_pelvis_w{}, post_chest_w{}, post_head_w{};
            if (bc.read_world(idx_pelvis, post_pelvis_w) &&
                bc.read_world(idx_spine2, post_chest_w) &&
                bc.read_world(idx_head, post_head_w)) {
                Vec3 post_head_p{}, post_lip_p{}, post_fwd{}, post_up{}, post_left{};
                sample_live_face_state(bc, idx_head, idx_lip_l, idx_lip_r, idx_eye_l, idx_eye_r,
                    post_head_p, post_lip_p, post_fwd, post_up, post_left);
                KissActorTelemetry post_tel = tel;
                post_tel.pelvis_world = mat4_translation(post_pelvis_w);
                post_tel.chest_world = mat4_translation(post_chest_w);
                post_tel.head_world = post_head_p;
                post_tel.lip_world = post_lip_p;
                post_tel.head_fwd_world = post_fwd;
                post_tel.head_left_world = post_left;
                post_tel.tick_ms = GetTickCount64();
                post_tel.valid = true;
                write_telemetry_box(g_kiss_post_pose_box[is_player ? 0 : 1], post_tel);
            }
        }

        // 5. Warm Living Embrace Arms + Naturally Curled Fingers (Kliff caresses neck/jaw & pulls waist; spouse embraces shoulders/collar).
        if (w.body_w > 1e-4f && partner_tel.valid) {
            KissActorTelemetry partner_for_ik = partner_tel;
            KissActorTelemetry post_partner{};
            const uint64_t now_ik_ms = GetTickCount64();
            if (read_telemetry_box(g_kiss_post_pose_box[is_player ? 1 : 0], post_partner) &&
                post_partner.valid && now_ik_ms >= post_partner.tick_ms && (now_ik_ms - post_partner.tick_ms) < 250u) {
                partner_for_ik = post_partner;
            } else {
                // Frame-0 fallback before partner posts post-glide pose: apply partner's expected glide delta toward anchor.
                const Vec3 p_desired_xz = is_player
                    ? vec_add(anchor.mid_xz, vec_scale(anchor.axis_p2s, desired_pelvis_half_sep))
                    : vec_sub(anchor.mid_xz, vec_scale(anchor.axis_p2s, desired_pelvis_half_sep));
                Vec3 p_dxz = vec_sub(p_desired_xz, Vec3{partner_tel.pelvis_world.x, 0.0f, partner_tel.pelvis_world.z});
                p_dxz.y = 0.0f;
                p_dxz = vec_scale(vec_clamp_len(p_dxz, 0.55f), w.body_w);
                partner_for_ik.pelvis_world = vec_add(partner_for_ik.pelvis_world, p_dxz);
                partner_for_ik.chest_world = vec_add(partner_for_ik.chest_world, p_dxz);
                partner_for_ik.head_world = vec_add(partner_for_ik.head_world, p_dxz);
            }
            Vec3 l_hand_tgt{}, r_hand_tgt{}, l_pole{}, r_pole{};
            compute_embrace_hand_targets(
                anchor, is_player, partner_for_ik, l_hand_tgt, r_hand_tgt, l_pole, r_pole,
                w.embrace_deepen, w.caress_phase);

            const int32_t idx_lfa = bc.find_bone(bone_hash::kLForearm);
            const int32_t idx_lhd = bc.find_bone(bone_hash::kLHand);
            const int32_t idx_rfa = bc.find_bone(bone_hash::kRForearm);
            const int32_t idx_rhd = bc.find_bone(bone_hash::kRHand);

            auto solve_arm = [&](int32_t i_up, int32_t i_lo, int32_t i_hd, const Vec3& tgt, const Vec3& pole) {
                if (i_up < 0 || i_lo < 0 || i_hd < 0) return;
                const int32_t i_up_p = bc.parent_of(i_up);
                if (i_up_p < 0) return;
                Mat4 up_l{}, lo_l{}, up_pw{}, up_w{}, lo_w{}, hd_w{};
                if (!bc.read_local(i_up, up_l) || !bc.read_local(i_lo, lo_l) ||
                    !bc.read_world(i_up_p, up_pw) || !bc.read_world(i_up, up_w) ||
                    !bc.read_world(i_lo, lo_w) || !bc.read_world(i_hd, hd_w)) {
                    return;
                }
                const TwoBoneIkSolution ik = solve_two_bone_arm_ik(
                    up_l, lo_l, up_pw, up_w, lo_w, mat4_translation(hd_w), tgt, pole, w.body_w * 0.92f);
                if (ik.valid) {
                    bc.write_local(i_up, ik.upper_local);
                    bc.write_local(i_lo, ik.lower_local);
                }
            };

            solve_arm(idx_lua, idx_lfa, idx_lhd, l_hand_tgt, l_pole);
            solve_arm(idx_rua, idx_rfa, idx_rhd, r_hand_tgt, r_pole);

            // 5b. Soft organic finger curling (local -Y rotates +r0 cleanly into palm +r2 on both L and R hands).
            if (w.finger_curl > 1e-4f) {
                const float curl_mod = w.finger_curl * (1.0f + 0.14f * w.caress_phase);
                const Mat4 rot_prox = mat4_axis_angle(Vec3{0.0f, 1.0f, 0.0f}, -0.34f * curl_mod);
                const Mat4 rot_mid = mat4_axis_angle(Vec3{0.0f, 1.0f, 0.0f}, -0.50f * curl_mod);
                const Mat4 rot_dist = mat4_axis_angle(Vec3{0.0f, 1.0f, 0.0f}, -0.40f * curl_mod);
                auto apply_finger_ring = [&](const std::array<uint32_t, 4>& hashes, const Mat4& r_curl) {
                    for (uint32_t h : hashes) {
                        const int32_t b = bc.find_bone(h);
                        Mat4 loc{};
                        if (b >= 0 && bc.read_local(b, loc)) {
                            const Mat4 curled = mat4_mul(r_curl, loc);
                            if (is_finite_mat4(curled)) {
                                bc.write_local(b, curled);
                            }
                        }
                    }
                };
                apply_finger_ring(bone_hash::kLFingerProximal, rot_prox);
                apply_finger_ring(bone_hash::kLFingerMiddle, rot_mid);
                apply_finger_ring(bone_hash::kLFingerDistal, rot_dist);
                apply_finger_ring(bone_hash::kRFingerProximal, rot_prox);
                apply_finger_ring(bone_hash::kRFingerMiddle, rot_mid);
                apply_finger_ring(bone_hash::kRFingerDistal, rot_dist);
            }
        }

        // 6. Peacefully Closed Eyes, Living Rhythmic Kissing Lips & Subtle Lower-Jaw Motion (B_face_com children, LOD0).
        if (bc.lod_level == 0) {
            if (w.eye_w > 1e-4f) {
                for (uint32_t h : bone_hash::kUpperEyelidPrimary) {
                    const int32_t b = bc.find_bone(h);
                    Mat4 m{};
                    if (b >= 0 && bc.read_local(b, m)) {
                        m.m[3][0] += 0.0012f * w.eye_w;
                        m.m[3][1] -= 0.0085f * w.eye_w;
                        bc.write_local(b, m);
                    }
                }
                for (uint32_t h : bone_hash::kUpperEyelidCrease) {
                    const int32_t b = bc.find_bone(h);
                    Mat4 m{};
                    if (b >= 0 && bc.read_local(b, m)) {
                        m.m[3][1] -= 0.0040f * w.eye_w;
                        bc.write_local(b, m);
                    }
                }
            }
            if (!speech_lip_sync_active && (w.lip_w > 1e-4f || w.jaw_open > 1e-4f || w.smile_w > 1e-4f)) {
                const float pucker_fwd = 0.0048f * w.lip_w + 0.0024f * w.lip_pulse;
                const float upper_dy = -0.0008f * w.lip_w + 0.0014f * w.jaw_open;
                const float lower_dy = 0.0012f * w.lip_w * (1.0f - w.jaw_open) - 0.0044f * w.jaw_open;

                for (uint32_t h : bone_hash::kUpperLipCenter) {
                    const int32_t b = bc.find_bone(h);
                    Mat4 m{};
                    if (b >= 0 && bc.read_local(b, m)) {
                        m.m[3][0] += pucker_fwd;
                        m.m[3][1] += upper_dy;
                        bc.write_local(b, m);
                    }
                }
                for (uint32_t h : bone_hash::kLowerLipCenter) {
                    const int32_t b = bc.find_bone(h);
                    Mat4 m{};
                    if (b >= 0 && bc.read_local(b, m)) {
                        m.m[3][0] += pucker_fwd;
                        m.m[3][1] += lower_dy;
                        bc.write_local(b, m);
                    }
                }
                for (uint32_t h : bone_hash::kUpperInnerLip) {
                    const int32_t b = bc.find_bone(h);
                    Mat4 m{};
                    if (b >= 0 && bc.read_local(b, m)) {
                        m.m[3][0] += 0.0036f * w.lip_w + 0.0018f * w.lip_pulse;
                        m.m[3][1] += 0.0010f * w.jaw_open;
                        bc.write_local(b, m);
                    }
                }
                for (uint32_t h : bone_hash::kLowerInnerLip) {
                    const int32_t b = bc.find_bone(h);
                    Mat4 m{};
                    if (b >= 0 && bc.read_local(b, m)) {
                        m.m[3][0] += 0.0036f * w.lip_w + 0.0018f * w.lip_pulse;
                        m.m[3][1] -= 0.0036f * w.jaw_open;
                        bc.write_local(b, m);
                    }
                }
                if (w.jaw_open > 1e-4f) {
                    for (uint32_t h : bone_hash::kLowerChinCenter) {
                        const int32_t b = bc.find_bone(h);
                        Mat4 m{};
                        if (b >= 0 && bc.read_local(b, m)) {
                            m.m[3][0] -= 0.0014f * w.jaw_open;
                            m.m[3][1] -= 0.0052f * w.jaw_open;
                            bc.write_local(b, m);
                        }
                    }
                }
                for (uint32_t h : bone_hash::kLipCornerL) {
                    const int32_t b = bc.find_bone(h);
                    Mat4 m{};
                    if (b >= 0 && bc.read_local(b, m)) {
                        m.m[3][0] += 0.0020f * w.lip_w + 0.0008f * w.lip_pulse;
                        m.m[3][1] += 0.0022f * w.smile_w;
                        m.m[3][2] += -0.0024f * w.lip_w + 0.0014f * w.smile_w;
                        bc.write_local(b, m);
                    }
                }
                for (uint32_t h : bone_hash::kLipCornerR) {
                    const int32_t b = bc.find_bone(h);
                    Mat4 m{};
                    if (b >= 0 && bc.read_local(b, m)) {
                        m.m[3][0] += 0.0020f * w.lip_w + 0.0008f * w.lip_pulse;
                        m.m[3][1] += 0.0022f * w.smile_w;
                        m.m[3][2] += 0.0024f * w.lip_w - 0.0014f * w.smile_w;
                        bc.write_local(b, m);
                    }
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

template <size_t SlotIdx>
void* __fastcall nax_pose_mod_dtor_thunk(void* mod_this, unsigned int flags) noexcept {
    auto& slot = g_pose_hooks[SlotIdx];
    PoseSlotInFlightGuard guard(slot.in_flight);
    auto* orig_vt = slot.orig_vtable.load(std::memory_order_acquire);
    auto orig_dtor = slot.orig_dtor.load(std::memory_order_acquire);
    void* expected_vt = slot.vtable_storage + 1;
    if (mod_this && orig_vt) {
        InterlockedCompareExchangePointer(reinterpret_cast<PVOID*>(mod_this), orig_vt, expected_vt);
    }
    if (slot.mod_obj.load(std::memory_order_acquire) == mod_this) {
        slot.is_primary_solver.store(0, std::memory_order_release);
        slot.suppress_during_kiss.store(0, std::memory_order_release);
        slot.expected_mgr.store(nullptr, std::memory_order_release);
        slot.mod_obj.store(nullptr, std::memory_order_release);
    }
    if (orig_dtor) {
        return orig_dtor(mod_this, flags);
    }
    if (mod_this) {
        auto* live_vt = *reinterpret_cast<uintptr_t* const*>(mod_this);
        if (live_vt && live_vt != expected_vt) {
            return reinterpret_cast<FnPoseModDtor>(live_vt[kPoseModSlotDtor])(mod_this, flags);
        }
    }
    return mod_this;
}

template <size_t SlotIdx>
uint8_t __fastcall nax_pose_mod_eval_thunk(void* mod_this, float dt, void* mgr, void* pose_ctx) noexcept {
    auto& slot = g_pose_hooks[SlotIdx];
    PoseSlotInFlightGuard guard(slot.in_flight);
    auto orig_eval = slot.orig_eval.load(std::memory_order_acquire);
    void* expected_vt = slot.vtable_storage + 1;

    auto call_safe_orig = [&]() noexcept -> uint8_t {
        if (mod_this) {
            auto* live_vt = *reinterpret_cast<uintptr_t* const*>(mod_this);
            if (live_vt && live_vt != expected_vt) {
                return reinterpret_cast<FnPoseModEval>(live_vt[kPoseModSlotEval])(mod_this, dt, mgr, pose_ctx);
            }
        }
        return orig_eval ? orig_eval(mod_this, dt, mgr, pose_ctx) : 0u;
    };

    if (g_server_shutdown.load(std::memory_order_acquire) ||
        slot.mod_obj.load(std::memory_order_acquire) != mod_this ||
        slot.expected_mgr.load(std::memory_order_acquire) != mgr) {
        return call_safe_orig();
    }

    thread_local KissRuntimeStateSnapshot t_cached_snap{};
    thread_local bool t_have_cached_snap = false;
    KissRuntimeStateSnapshot snap{};
    bool have_snap = read_kiss_state_snapshot(snap);
    if (have_snap) {
        t_cached_snap = snap;
        t_have_cached_snap = true;
    } else if (t_have_cached_snap) {
        snap = t_cached_snap;
        have_snap = true;
    }

    KissPhaseWeights w{};
    if (have_snap && snap.mode != KissSequenceMode::None) {
        const uint64_t now_ms = GetTickCount64();
        const float elapsed = (now_ms >= snap.start_ms)
            ? (static_cast<float>(now_ms - snap.start_ms) * 0.001f)
            : 0.0f;
        const float cancel_elapsed = (snap.cancel_ms != 0 && now_ms >= snap.cancel_ms)
            ? (static_cast<float>(now_ms - snap.cancel_ms) * 0.001f)
            : -1.0f;
        w = evaluate_kiss_phase(elapsed, snap.duration_sec, snap.mode, cancel_elapsed);
    } else {
        w.finished = true;
    }

    const bool suppress = (slot.suppress_during_kiss.load(std::memory_order_acquire) != 0) &&
                          !w.finished && (w.kiss_w >= 0.20f || w.eye_w >= 0.30f);
    uint8_t res = 0u;
    if (!suppress) {
        res = call_safe_orig();
    }

    if (slot.is_primary_solver.load(std::memory_order_acquire) != 0) {
        seh_publish_and_apply_kiss_pose(slot.is_player.load(std::memory_order_acquire) != 0, pose_ctx, snap, w);
    }
    return res;
}

FnPoseModDtor get_pose_dtor_thunk(size_t idx) noexcept {
    switch (idx) {
        case 0: return &nax_pose_mod_dtor_thunk<0>;
        case 1: return &nax_pose_mod_dtor_thunk<1>;
        case 2: return &nax_pose_mod_dtor_thunk<2>;
        case 3: return &nax_pose_mod_dtor_thunk<3>;
        case 4: return &nax_pose_mod_dtor_thunk<4>;
        case 5: return &nax_pose_mod_dtor_thunk<5>;
        case 6: return &nax_pose_mod_dtor_thunk<6>;
        case 7: return &nax_pose_mod_dtor_thunk<7>;
        case 8: return &nax_pose_mod_dtor_thunk<8>;
        case 9: return &nax_pose_mod_dtor_thunk<9>;
        case 10: return &nax_pose_mod_dtor_thunk<10>;
        case 11: return &nax_pose_mod_dtor_thunk<11>;
        case 12: return &nax_pose_mod_dtor_thunk<12>;
        case 13: return &nax_pose_mod_dtor_thunk<13>;
        case 14: return &nax_pose_mod_dtor_thunk<14>;
        case 15: return &nax_pose_mod_dtor_thunk<15>;
        default: return nullptr;
    }
}

FnPoseModEval get_pose_eval_thunk(size_t idx) noexcept {
    switch (idx) {
        case 0: return &nax_pose_mod_eval_thunk<0>;
        case 1: return &nax_pose_mod_eval_thunk<1>;
        case 2: return &nax_pose_mod_eval_thunk<2>;
        case 3: return &nax_pose_mod_eval_thunk<3>;
        case 4: return &nax_pose_mod_eval_thunk<4>;
        case 5: return &nax_pose_mod_eval_thunk<5>;
        case 6: return &nax_pose_mod_eval_thunk<6>;
        case 7: return &nax_pose_mod_eval_thunk<7>;
        case 8: return &nax_pose_mod_eval_thunk<8>;
        case 9: return &nax_pose_mod_eval_thunk<9>;
        case 10: return &nax_pose_mod_eval_thunk<10>;
        case 11: return &nax_pose_mod_eval_thunk<11>;
        case 12: return &nax_pose_mod_eval_thunk<12>;
        case 13: return &nax_pose_mod_eval_thunk<13>;
        case 14: return &nax_pose_mod_eval_thunk<14>;
        case 15: return &nax_pose_mod_eval_thunk<15>;
        default: return nullptr;
    }
}

void seh_unhook_actor_pose_slots(bool is_player, void* live_pm_mgr_if_known) noexcept {
    const uint8_t target_player_flag = is_player ? 1u : 0u;
    for (size_t i = 0; i < kMaxTotalPoseHooks; ++i) {
        auto& slot = g_pose_hooks[i];
        void* mod = slot.mod_obj.load(std::memory_order_acquire);
        if (!mod || slot.is_player.load(std::memory_order_acquire) != target_player_flag) {
            continue;
        }
        void* emgr = slot.expected_mgr.load(std::memory_order_acquire);
        auto* orig_vt = slot.orig_vtable.load(std::memory_order_acquire);
        const uint8_t sidx = slot.mgr_slot_idx.load(std::memory_order_acquire);

        // Always disarm pose intervention immediately so the slot becomes a pure passthrough.
        slot.is_primary_solver.store(0, std::memory_order_release);
        slot.suppress_during_kiss.store(0, std::memory_order_release);

        // Restore the original vtable BEFORE releasing the slot for reuse; if the manager is unavailable,
        // keep mod_obj/orig_vtable intact as a transparent passthrough until dtor or next live manager check.
        bool restored = false;
        if (orig_vt && live_pm_mgr_if_known && live_pm_mgr_if_known == emgr && sidx < kPoseModMgrMaxSlots) {
            __try {
                auto* const* slots = reinterpret_cast<void* const*>(live_pm_mgr_if_known);
                if (slots[sidx] == mod) {
                    void* custom_vt = slot.vtable_storage + 1;
                    InterlockedCompareExchangePointer(reinterpret_cast<PVOID*>(mod), orig_vt, custom_vt);
                    restored = true;
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                restored = false;
            }
        }
        if (restored) {
            slot.expected_mgr.store(nullptr, std::memory_order_release);
            slot.mod_obj.store(nullptr, std::memory_order_release);
        }
    }
}

struct PoseAttachDiag {
    bool pm_mgr_found = false;
    bool already_attached = false;
    uint32_t non_null_slots = 0;
    uint32_t active_slots = 0;
    uint32_t valid_vt_slots = 0;
    uint32_t picked_cnt = 0;
    uint32_t installed_cnt = 0;
    uint8_t primary_slot = 0xFF;
    uintptr_t primary_vt_rva = 0;
};

bool seh_attach_actor_pose_hooks(
    const ResolvedSpouseSymbols& syms,
    bool is_player,
    void* pm_mgr,
    PoseAttachDiag* out_diag = nullptr) noexcept {
    PoseAttachDiag diag{};
    diag.pm_mgr_found = (pm_mgr != nullptr);
    if (!pm_mgr || !syms.can_run_real_lip_kiss()) {
        if (out_diag) *out_diag = diag;
        return false;
    }
    const uint8_t target_player_flag = is_player ? 1u : 0u;

    // Fast path: if already attached to this exact pm_mgr and primary solver slot is still live, keep hooks intact.
    bool already_valid = false;
    __try {
        auto* const* mgr_slots = reinterpret_cast<void* const*>(pm_mgr);
        for (size_t i = 0; i < kMaxTotalPoseHooks; ++i) {
            const auto& slot = g_pose_hooks[i];
            void* m = slot.mod_obj.load(std::memory_order_acquire);
            const uint8_t sidx = slot.mgr_slot_idx.load(std::memory_order_acquire);
            if (m && slot.is_player.load(std::memory_order_acquire) == target_player_flag &&
                slot.expected_mgr.load(std::memory_order_acquire) == pm_mgr &&
                slot.is_primary_solver.load(std::memory_order_acquire) != 0 &&
                sidx < kPoseModMgrMaxSlots && mgr_slots[sidx] == m) {
                already_valid = true;
                diag.already_attached = true;
                diag.primary_slot = sidx;
                break;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        already_valid = false;
    }
    if (already_valid) {
        if (out_diag) *out_diag = diag;
        return true;
    }

    // Disarm / unhook any previous hooks for this actor before attaching to pm_mgr.
    seh_unhook_actor_pose_slots(is_player, pm_mgr);

    struct CandidateMod {
        void* mod = nullptr;
        uintptr_t* orig_vt = nullptr;
        uint8_t mgr_slot = 0xFF;
        bool suppress = false;
    };
    CandidateMod picked[kMaxPoseHooksPerActor]{};
    size_t picked_cnt = 0;
    CandidateMod highest_phase1{};
    CandidateMod highest_phase0{};

    __try {
        auto* const* mgr_slots = reinterpret_cast<void* const*>(pm_mgr);
        for (size_t s = 0; s < kPoseModMgrMaxSlots; ++s) {
            void* mod = mgr_slots[s];
            if (!mod || reinterpret_cast<uintptr_t>(mod) < 0x10000u) continue;
            ++diag.non_null_slots;
            const auto* bytes = reinterpret_cast<const uint8_t*>(mod);
            if (bytes[0x48] == 3u) continue; // disabled/finished modifier
            ++diag.active_slots;

            auto* vt = *reinterpret_cast<uintptr_t* const*>(mod);
            const uintptr_t vt_va = reinterpret_cast<uintptr_t>(vt);
            if (!vt || vt_va < 0x10000u) continue;

            // Skip any object already pointing at one of our own cloned vtables (re-arm via existing slot if needed).
            bool is_own_vt = false;
            for (size_t hi = 0; hi < kMaxTotalPoseHooks; ++hi) {
                if (vt == g_pose_hooks[hi].vtable_storage + 1) {
                    is_own_vt = true;
                    break;
                }
            }
            if (is_own_vt) {
                continue;
            }

            // Validate key vtable entries point inside primary code section.
            const uintptr_t fn_dtor = vt[kPoseModSlotDtor];
            const uintptr_t fn_phase = vt[kPoseModSlotPhase];
            const uintptr_t fn_eval = vt[kPoseModSlotEval];
            if (!is_in_range(fn_dtor, syms.code_base, syms.code_size) ||
                !is_in_range(fn_phase, syms.code_base, syms.code_size) ||
                !is_in_range(fn_eval, syms.code_base, syms.code_size)) {
                continue;
            }
            ++diag.valid_vt_slots;

            const bool is_lookat = (vt_va == syms.vt_pose_modifier_lookat);
            const bool is_eyeblink = (vt_va == syms.vt_pose_modifier_eyeblink);
            const uint8_t phase = reinterpret_cast<FnPoseModPhase>(fn_phase)(mod);
            CandidateMod cm{mod, vt, static_cast<uint8_t>(s), (is_lookat || is_eyeblink)};
            if (is_lookat || is_eyeblink) {
                if (picked_cnt + 1u < kMaxPoseHooksPerActor) {
                    picked[picked_cnt++] = cm;
                }
                highest_phase1 = cm;
            } else if (phase == 1u) {
                highest_phase1 = cm;
            } else if (phase == 0u) {
                highest_phase0 = cm;
            }
        }

        // Ensure the highest-slot active phase-1 modifier (or phase-0 fallback if no phase-1 modifier is active)
        // is in picked[] so our lip-kiss solver always runs LAST.
        const CandidateMod chosen_primary = (highest_phase1.mod != nullptr) ? highest_phase1 : highest_phase0;
        if (chosen_primary.mod != nullptr) {
            bool already_in = false;
            for (size_t i = 0; i < picked_cnt; ++i) {
                if (picked[i].mod == chosen_primary.mod) {
                    already_in = true;
                    break;
                }
            }
            if (!already_in && picked_cnt < kMaxPoseHooksPerActor) {
                picked[picked_cnt++] = chosen_primary;
            }
        }
        diag.picked_cnt = static_cast<uint32_t>(picked_cnt);
        if (picked_cnt == 0) {
            if (out_diag) *out_diag = diag;
            return false;
        }

        // Identify the highest mgr_slot among picked[] to act as primary solver.
        size_t primary_i = 0;
        for (size_t i = 1; i < picked_cnt; ++i) {
            if (picked[i].mgr_slot > picked[primary_i].mgr_slot) {
                primary_i = i;
            }
        }
        diag.primary_slot = picked[primary_i].mgr_slot;
        const uintptr_t pvt = reinterpret_cast<uintptr_t>(picked[primary_i].orig_vt);
        diag.primary_vt_rva = (pvt >= syms.module_base) ? (pvt - syms.module_base) : pvt;

        size_t installed = 0;
        for (size_t i = 0; i < picked_cnt; ++i) {
            const auto& cm = picked[i];
            // Prefer an idle slot already permanently bound to cm.orig_vt (zero vtable mutation),
            // else claim a never-used slot (bound_orig_vtable == nullptr). Never overwrite a slot bound to another class.
            size_t free_idx = kMaxTotalPoseHooks;
            for (size_t si = 0; si < kMaxTotalPoseHooks; ++si) {
                if (g_pose_hooks[si].mod_obj.load(std::memory_order_acquire) == nullptr &&
                    g_pose_hooks[si].in_flight.load(std::memory_order_acquire) == 0u &&
                    g_pose_hooks[si].bound_orig_vtable.load(std::memory_order_acquire) == cm.orig_vt) {
                    free_idx = si;
                    break;
                }
            }
            if (free_idx >= kMaxTotalPoseHooks) {
                for (size_t si = 0; si < kMaxTotalPoseHooks; ++si) {
                    if (g_pose_hooks[si].mod_obj.load(std::memory_order_acquire) == nullptr &&
                        g_pose_hooks[si].in_flight.load(std::memory_order_acquire) == 0u &&
                        g_pose_hooks[si].bound_orig_vtable.load(std::memory_order_acquire) == nullptr) {
                        free_idx = si;
                        break;
                    }
                }
            }
            if (free_idx >= kMaxTotalPoseHooks) {
                break;
            }
            auto& slot = g_pose_hooks[free_idx];
            if (slot.bound_orig_vtable.load(std::memory_order_acquire) == nullptr) {
                slot.vtable_storage[0] = cm.orig_vt[-1]; // preserve MSVC RTTI CompleteObjectLocator
                std::memcpy(slot.vtable_storage + 1, cm.orig_vt, kPoseModVtableSlots * sizeof(uintptr_t));
                slot.vtable_storage[1 + kPoseModSlotDtor] = reinterpret_cast<uintptr_t>(get_pose_dtor_thunk(free_idx));
                slot.vtable_storage[1 + kPoseModSlotEval] = reinterpret_cast<uintptr_t>(get_pose_eval_thunk(free_idx));

                slot.orig_vtable.store(cm.orig_vt, std::memory_order_release);
                slot.orig_dtor.store(reinterpret_cast<FnPoseModDtor>(cm.orig_vt[kPoseModSlotDtor]), std::memory_order_release);
                slot.orig_eval.store(reinterpret_cast<FnPoseModEval>(cm.orig_vt[kPoseModSlotEval]), std::memory_order_release);
                slot.bound_orig_vtable.store(cm.orig_vt, std::memory_order_release);
            }
            slot.is_player.store(target_player_flag, std::memory_order_release);
            slot.is_primary_solver.store((i == primary_i) ? 1u : 0u, std::memory_order_release);
            slot.suppress_during_kiss.store(cm.suppress ? 1u : 0u, std::memory_order_release);
            slot.mgr_slot_idx.store(cm.mgr_slot, std::memory_order_release);
            slot.expected_mgr.store(pm_mgr, std::memory_order_release);
            slot.mod_obj.store(cm.mod, std::memory_order_release);

            void* custom_vt = slot.vtable_storage + 1;
            if (InterlockedCompareExchangePointer(reinterpret_cast<PVOID*>(cm.mod), custom_vt, cm.orig_vt) == cm.orig_vt) {
                ++installed;
            } else {
                slot.is_primary_solver.store(0, std::memory_order_release);
                slot.suppress_during_kiss.store(0, std::memory_order_release);
                slot.expected_mgr.store(nullptr, std::memory_order_release);
                slot.mod_obj.store(nullptr, std::memory_order_release);
            }
        }
        diag.installed_cnt = static_cast<uint32_t>(installed);
        if (out_diag) *out_diag = diag;
        return installed > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        seh_unhook_actor_pose_slots(is_player, pm_mgr);
        if (out_diag) *out_diag = diag;
        return false;
    }
}

} // namespace

bool SpouseJobsBridge::is_lip_kiss_active() const noexcept {
    KissRuntimeStateSnapshot snap{};
    if (!read_kiss_state_snapshot(snap) || snap.mode == KissSequenceMode::None) {
        return false;
    }
    const uint64_t now_ms = GetTickCount64();
    const float elapsed = (now_ms >= snap.start_ms) ? (static_cast<float>(now_ms - snap.start_ms) * 0.001f) : 0.0f;
    const float cancel_elapsed = (snap.cancel_ms != 0 && now_ms >= snap.cancel_ms)
        ? (static_cast<float>(now_ms - snap.cancel_ms) * 0.001f)
        : -1.0f;
    return !evaluate_kiss_phase(elapsed, snap.duration_sec, snap.mode, cancel_elapsed).finished;
}

void SpouseJobsBridge::start_lip_kiss_sequence(
    KissSequenceMode mode,
    uint32_t spouse_actor_key,
    float duration_sec,
    float head_tilt_deg,
    uint64_t now_ms) noexcept {
    // Eagerly attach PoseModifier hooks on both player and spouse if not yet attached (e.g. radial CheekKiss trigger).
    LiveMarriedSpouseInfo live{};
    if (seh_find_live_married_spouse(syms_, 12.0f * 12.0f, live) && live.self_player && live.spouse_actor) {
        void* player_pm = nullptr;
        void* spouse_pm = nullptr;
        PoseAttachDiag diag_p{}, diag_s{};
        const bool ok_p = seh_resolve_actor_pose_mod_mgr(syms_, live.self_player, player_pm) &&
                          seh_attach_actor_pose_hooks(syms_, true, player_pm, &diag_p);
        const bool ok_s = seh_resolve_actor_pose_mod_mgr(syms_, live.spouse_actor, spouse_pm) &&
                          seh_attach_actor_pose_hooks(syms_, false, spouse_pm, &diag_s);
        if (!ok_p || !ok_s) {
            nax::Logger::instance().warn(
                "RealLipKiss: start_lip_kiss_sequence pose hook check (player=%d[pm=%p] spouse=%d[pm=%p]).",
                ok_p ? 1 : 0, player_pm, ok_s ? 1 : 0, spouse_pm);
        }
    }

    KissRuntimeStateSnapshot snap{};
    snap.mode = mode;
    snap.spouse_actor_key = spouse_actor_key;
    snap.start_ms = now_ms;
    snap.cancel_ms = 0;
    snap.duration_sec = std::clamp(duration_sec, 3.0f, 10.0f);
    snap.head_tilt_deg = std::clamp(head_tilt_deg, 0.0f, 25.0f);

    KissActorTelemetry pt{}, st{};
    if (read_actor_telemetry(0, pt) && pt.valid) {
        snap.player_start_world = pt.world_pos;
        snap.has_player_start_world = true;
    }
    if (mode != KissSequenceMode::CheekKissOverride &&
        pt.valid && read_actor_telemetry(1, st) && st.valid &&
        (now_ms >= pt.tick_ms && (now_ms - pt.tick_ms) < 500u) &&
        (now_ms >= st.tick_ms && (now_ms - st.tick_ms) < 500u)) {
        snap.locked_anchor = compute_kiss_anchor(pt, st, snap.head_tilt_deg);
    }
    g_kiss_applied_frames[0].store(0u, std::memory_order_relaxed);
    g_kiss_applied_frames[1].store(0u, std::memory_order_relaxed);
    logged_radial_kiss_eval_ = false;
    write_kiss_state_snapshot(snap);
}

void SpouseJobsBridge::stop_lip_kiss_and_restore_hooks() noexcept {
    write_kiss_state_snapshot(KissRuntimeStateSnapshot{});
    write_expression_snapshot(MoodExpressionSnapshot{});
    void* player_pm = nullptr;
    void* spouse_pm = nullptr;
    const void* self_player = nullptr;
    if (seh_find_self_client_player(syms_, self_player) && self_player) {
        seh_resolve_actor_pose_mod_mgr(syms_, self_player, player_pm);
    }
    LiveMarriedSpouseInfo live{};
    if (seh_find_live_married_spouse(syms_, 250.0f * 250.0f, live)) {
        if (!player_pm && live.self_player) seh_resolve_actor_pose_mod_mgr(syms_, live.self_player, player_pm);
        if (live.spouse_actor) seh_resolve_actor_pose_mod_mgr(syms_, live.spouse_actor, spouse_pm);
    }
    seh_unhook_actor_pose_slots(true, player_pm);
    seh_unhook_actor_pose_slots(false, spouse_pm);
    kiss_ui_was_active_ = false;
    pending_kiss_banter_ = false;
    pending_kiss_banter_after_ms_ = 0;
}

bool SpouseJobsBridge::request_kiss_spouse(const SpouseJobsConfig& cfg, uint64_t now_ms) {
    if (!cfg.enabled || !cfg.enable_real_lip_kiss || !syms_.can_run_real_lip_kiss()) {
        return false;
    }
    if (last_kiss_request_ms_ != 0 && now_ms >= last_kiss_request_ms_ && (now_ms - last_kiss_request_ms_) < 1200u) {
        return false;
    }

    LiveMarriedSpouseInfo spouse{};
    if (!seh_find_live_married_spouse(syms_, 8.0f * 8.0f, spouse) || !spouse.self_player || !spouse.spouse_actor) {
        nax::Logger::instance().info("KissSpouse: no spawned married spouse within 8.0m (summon her first).");
        return false;
    }

    void* player_pm = nullptr;
    void* spouse_pm = nullptr;
    PoseAttachDiag diag_p{}, diag_s{};
    const bool ok_p = seh_resolve_actor_pose_mod_mgr(syms_, spouse.self_player, player_pm) &&
                      seh_attach_actor_pose_hooks(syms_, true, player_pm, &diag_p);
    const bool ok_s = seh_resolve_actor_pose_mod_mgr(syms_, spouse.spouse_actor, spouse_pm) &&
                      seh_attach_actor_pose_hooks(syms_, false, spouse_pm, &diag_s);
    if (!ok_p || !ok_s) {
        nax::Logger::instance().warn(
            "KissSpouse: PoseModifier hooks unavailable (player=%d[pm=%p nn=%u act=%u vt=%u pick=%u inst=%u] spouse=%d[pm=%p nn=%u act=%u vt=%u pick=%u inst=%u]).",
            ok_p ? 1 : 0, player_pm, diag_p.non_null_slots, diag_p.active_slots, diag_p.valid_vt_slots, diag_p.picked_cnt, diag_p.installed_cnt,
            ok_s ? 1 : 0, spouse_pm, diag_s.non_null_slots, diag_s.active_slots, diag_s.valid_vt_slots, diag_s.picked_cnt, diag_s.installed_cnt);
        return false;
    }

    // Align spouse cleanly in front of player (0.48m) if further than 0.65m or facing away, and apply Affection Buff.
    bool need_tp = (spouse.dist_sq > (0.65f * 0.65f));
    RawPlayerState ps{};
    if (seh_read_player_state(syms_, ps) && ps.ready && syms_.can_summon_spouse() && init_server_handler_once()) {
        KissActorTelemetry pt{}, st{};
        read_actor_telemetry(0, pt);
        read_actor_telemetry(1, st);
        Vec3 fwd{0.0f, 0.0f, -1.0f};
        if (pt.valid) {
            fwd = vec_normalize(Vec3{pt.head_fwd_world.x, 0.0f, pt.head_fwd_world.z}, fwd);
        }
        if (!need_tp && pt.valid && st.valid) {
            const Vec3 p2s = vec_normalize(Vec3{st.pelvis_world.x - pt.pelvis_world.x, 0.0f, st.pelvis_world.z - pt.pelvis_world.z}, fwd);
            if (vec_dot(fwd, p2s) < 0.45f) {
                need_tp = true;
            }
        }
        const float off_x = fwd.x * 0.48f;
        const float off_z = fwd.z * 0.48f;
        const float spouse_yaw = std::atan2(-fwd.x, -fwd.z);

        const uint32_t seq = g_server_cmd_seq.fetch_add(1u, std::memory_order_relaxed);
        auto& slot = g_server_cmd_slots[seq & (kServerCmdSlotCount - 1u)];
        const uint64_t prev_ms = slot.dispatched_ms.load(std::memory_order_relaxed);
        if (slot.ready_seq.load(std::memory_order_acquire) == 0u ||
            (prev_ms != 0 && now_ms >= prev_ms && (now_ms - prev_ms) >= 5000u)) {
            NaxServerSpouseCmd cmd{};
            cmd.seq = seq;
            cmd.cmd_kind = static_cast<uint8_t>(ServerCmdKind::AlignSpouseForKiss);
            cmd.self_char_idx = ps.self_char_idx;
            cmd.target_actor_key = spouse.spouse_actor_key;
            cmd.kiss_offset_x = off_x;
            cmd.kiss_offset_z = off_z;
            cmd.kiss_spouse_yaw = spouse_yaw;
            cmd.kiss_teleport_needed = need_tp ? 1u : 0u;
            cmd.kiss_apply_buff = (cfg.enable_affection_buff && affection_buff_skill_idx_ != kInvalidIndex16) ? 1u : 0u;
            cmd.kiss_buff_skill_idx = affection_buff_skill_idx_;
            slot.data = cmd;
            slot.dispatched_ms.store(now_ms, std::memory_order_relaxed);
            slot.ready_seq.store(seq, std::memory_order_release);

            NaxServerSpouseWireToken tok{};
            tok.seq = seq;
            if (!seh_post_server_token(syms_, ps.self_actor_key, ps.self_session_id, tok)) {
                slot.dispatched_ms.store(0, std::memory_order_relaxed);
                slot.ready_seq.store(0, std::memory_order_release);
            }
        }
    }

    last_kiss_request_ms_ = now_ms;
    // Hide Hub overlay so the player has an unobstructed full-screen view of the lip-to-lip kiss.
    if (wardrobe_overlay_.is_visible()) {
        wardrobe_overlay_.set_visible(false);
    }

    // Start DirectEmbrace kiss; if spouse was just repositioned (distance or facing), leave locked_anchor invalid
    // for the first ~220ms so update_lip_kiss locks the anchor cleanly AFTER she arrives face-to-face!
    start_lip_kiss_sequence(
        KissSequenceMode::DirectEmbrace,
        spouse.spouse_actor_key,
        static_cast<float>(cfg.kiss_duration_seconds),
        static_cast<float>(cfg.kiss_head_tilt_degrees),
        now_ms);
    if (need_tp) {
        KissRuntimeStateSnapshot snap{};
        if (read_kiss_state_snapshot(snap)) {
            snap.locked_anchor = KissAnchor{};
            write_kiss_state_snapshot(snap);
        }
    }
    spouse_voice_player().stop();
    banter_overlay_.clear();
    pending_kiss_banter_ = true;
    const uint32_t dur_ms_clamped = std::clamp(cfg.kiss_duration_seconds, 3u, 10u) * 1000u;
    pending_kiss_banter_after_ms_ = now_ms + static_cast<uint64_t>(dur_ms_clamped > 550u ? (dur_ms_clamped - 550u) : 2200u);
    if (cfg.enable_companion_mind && spouse.spouse_char_idx != kInvalidIndex16) {
        const WitchSchool ws = lookup_witch_school(spouse.spouse_char_idx);
        {
            std::lock_guard<std::mutex> lock(mind_mutex_);
            last_mind_emotion_ = mind_engine_.record_event(spouse.spouse_char_idx, ws, MindEvent::Kiss, now_ms);
        }
        last_mind_spouse_char_idx_ = spouse.spouse_char_idx;
    }
    nax::Logger::instance().info(
        "KissSpouse: started real lip-to-lip embrace with spouse actor=0x%X (duration=%us tilt=%u deg).",
        spouse.spouse_actor_key, cfg.kiss_duration_seconds, cfg.kiss_head_tilt_degrees);
    return true;
}

void SpouseJobsBridge::update_lip_kiss(const SpouseJobsConfig& cfg, uint64_t now_ms) noexcept {
    const bool need_voice_lip_sync = cfg.enable_banter && cfg.enable_custom_banter &&
        cfg.enable_custom_voice_packs && cfg.custom_voice_volume_percent > 0u;
    const bool need_pose_hooks = cfg.enabled && !cutscene_suppressed_ &&
        (cfg.enable_real_lip_kiss || (cfg.enable_companion_mind && cfg.enable_mind_expressions) || need_voice_lip_sync) &&
        syms_.can_run_real_lip_kiss();
    if (!need_pose_hooks) {
        if (kiss_ui_was_active_ || is_lip_kiss_active() || has_any_active_pose_hook()) {
            stop_lip_kiss_and_restore_hooks();
        }
        return;
    }

    // Periodically attach/verify PoseModifier hooks whenever a married spouse is spawned nearby (<= 12m),
    // so both radial CheekKiss and direct KissSpouse have instant live telemetry and zero-latency activation.
    if (last_kiss_hook_sync_ms_ == 0 || (now_ms >= last_kiss_hook_sync_ms_ && (now_ms - last_kiss_hook_sync_ms_) >= 400u)) {
        last_kiss_hook_sync_ms_ = now_ms;
        LiveMarriedSpouseInfo live{};
        if (seh_find_live_married_spouse(syms_, 12.0f * 12.0f, live) && live.self_player && live.spouse_actor) {
            void* player_pm = nullptr;
            void* spouse_pm = nullptr;
            PoseAttachDiag diag_p{}, diag_s{};
            if (seh_resolve_actor_pose_mod_mgr(syms_, live.self_player, player_pm)) {
                if (seh_attach_actor_pose_hooks(syms_, true, player_pm, &diag_p) && !diag_p.already_attached) {
                    nax::Logger::instance().info(
                        "RealLipKiss: attached player PoseModifier hooks (pm=%p installed=%u primarySlot=%u vt=0x%llX).",
                        player_pm, diag_p.installed_cnt, static_cast<unsigned>(diag_p.primary_slot),
                        static_cast<unsigned long long>(diag_p.primary_vt_rva));
                }
            }
            if (seh_resolve_actor_pose_mod_mgr(syms_, live.spouse_actor, spouse_pm)) {
                if (seh_attach_actor_pose_hooks(syms_, false, spouse_pm, &diag_s) && !diag_s.already_attached) {
                    nax::Logger::instance().info(
                        "RealLipKiss: attached spouse PoseModifier hooks (pm=%p installed=%u primarySlot=%u vt=0x%llX).",
                        spouse_pm, diag_s.installed_cnt, static_cast<unsigned>(diag_s.primary_slot),
                        static_cast<unsigned long long>(diag_s.primary_vt_rva));
                }
            }
        }
    }

    if (!cfg.enable_real_lip_kiss) {
        if (is_lip_kiss_active() || kiss_ui_was_active_ || pending_kiss_banter_) {
            write_kiss_state_snapshot(KissRuntimeStateSnapshot{});
            pending_kiss_banter_ = false;
            pending_kiss_banter_after_ms_ = 0;
            kiss_ui_was_active_ = false;
            publish_wardrobe_snapshot(cfg, true);
        }
        return;
    }

    KissRuntimeStateSnapshot snap{};
    if (!read_kiss_state_snapshot(snap) || snap.mode == KissSequenceMode::None) {
        if (kiss_ui_was_active_) {
            kiss_ui_was_active_ = false;
            publish_wardrobe_snapshot(cfg, true);
        }
        return;
    }

    const float elapsed = (now_ms >= snap.start_ms) ? (static_cast<float>(now_ms - snap.start_ms) * 0.001f) : 0.0f;
    const float cancel_elapsed = (snap.cancel_ms != 0 && now_ms >= snap.cancel_ms)
        ? (static_cast<float>(now_ms - snap.cancel_ms) * 0.001f)
        : -1.0f;
    const KissPhaseWeights w = evaluate_kiss_phase(elapsed, snap.duration_sec, snap.mode, cancel_elapsed);

    if (w.finished) {
        write_kiss_state_snapshot(KissRuntimeStateSnapshot{});
        kiss_ui_was_active_ = false;
        publish_wardrobe_snapshot(cfg, true);
        return;
    }

    if (!logged_radial_kiss_eval_ && elapsed >= 1.50f) {
        logged_radial_kiss_eval_ = true;
        KissActorTelemetry pt{}, st{};
        read_telemetry_box(g_kiss_post_pose_box[0], pt);
        read_telemetry_box(g_kiss_post_pose_box[1], st);
        const float lip_cm = (pt.valid && st.valid) ? (vec_len(vec_sub(pt.lip_world, st.lip_world)) * 100.0f) : -1.0f;
        nax::Logger::instance().info(
            "RealLipKiss active diag (t=%.2fs): evalFrames(P=%u S=%u) appliedFrames(P=%u S=%u) postLipDist=%.1fcm anchorValid=%d",
            elapsed,
            g_kiss_eval_frames[0].load(std::memory_order_relaxed),
            g_kiss_eval_frames[1].load(std::memory_order_relaxed),
            g_kiss_applied_frames[0].load(std::memory_order_relaxed),
            g_kiss_applied_frames[1].load(std::memory_order_relaxed),
            lip_cm,
            snap.locked_anchor.valid ? 1 : 0);
    }

    if (!kiss_ui_was_active_) {
        kiss_ui_was_active_ = true;
        publish_wardrobe_snapshot(cfg, true);
    }

    // Lock the shared world-space lip anchor once both actors have settled face-to-face.
    // For radial CheekKissOverride, let the engine's initial approach step bring Kliff close (<= 0.90m or >= 0.70s) before locking.
    KissActorTelemetry pt{}, st{};
    const bool got_p = read_actor_telemetry(0, pt) && pt.valid;
    const bool got_s = read_actor_telemetry(1, st) && st.valid;

    if (!snap.locked_anchor.valid && got_p && got_s) {
        const Vec3 dp = vec_sub(st.pelvis_world, pt.pelvis_world);
        const float horiz_sep = std::sqrt(dp.x * dp.x + dp.z * dp.z);
        const bool ready_to_lock = (snap.mode == KissSequenceMode::CheekKissOverride)
            ? (elapsed >= 1.00f || (elapsed >= 0.25f && horiz_sep <= 0.85f))
            : (elapsed >= 0.22f);
        if (ready_to_lock) {
            const KissAnchor anc = compute_kiss_anchor(pt, st, snap.head_tilt_deg);
            if (anc.valid) {
                snap.locked_anchor = anc;
                if (!snap.has_player_start_world) {
                    snap.player_start_world = pt.world_pos;
                    snap.has_player_start_world = true;
                }
                write_kiss_state_snapshot(snap);
            }
        }
    }

    // Smoothly cancel DirectEmbrace if the player walks away (WASD / displacement > 0.40m).
    if (snap.mode == KissSequenceMode::DirectEmbrace && snap.cancel_ms == 0 && got_p && snap.has_player_start_world && elapsed >= 0.35f) {
        const Vec3 d = vec_sub(pt.world_pos, snap.player_start_world);
        const float horiz_dist = std::sqrt(d.x * d.x + d.z * d.z);
        if (horiz_dist > 0.40f) {
            snap.cancel_ms = now_ms;
            pending_kiss_banter_ = false;
            pending_kiss_banter_after_ms_ = 0;
            write_kiss_state_snapshot(snap);
            nax::Logger::instance().info("KissSpouse: player moved (%.2fm); easing out of embrace smoothly.", horiz_dist);
        }
    }
}

// ============================================================================
// v1.13.0 Companion Mind (Read-Only Sensors, Persistent Mood, Utility AI)
// ============================================================================
namespace {

bool seh_read_actor_hp_ratio(const ResolvedSpouseSymbols& syms, const void* actor_ptr, float& out_ratio) noexcept {
    out_ratio = -1.0f;
    if (!actor_ptr || !syms.can_read_actor_hp()) {
        return false;
    }
    void* lock_holder = nullptr;
    bool ok = false;
    __try {
        const auto* actor = reinterpret_cast<const uint8_t*>(actor_ptr);
        const auto* comps = *reinterpret_cast<const uint8_t* const*>(actor + 0x68);
        if (!comps || reinterpret_cast<uintptr_t>(comps) < 0x10000u) return false;
        const auto* status_comp = *reinterpret_cast<const uint8_t* const*>(comps + 0x20);
        if (!status_comp || reinterpret_cast<uintptr_t>(status_comp) < 0x10000u) return false;
        const auto* stat_mgr = *reinterpret_cast<const uint8_t* const*>(status_comp + 0x18);
        if (!stat_mgr || reinterpret_cast<uintptr_t>(stat_mgr) < 0x10000u) return false;

        // Resolve HP stat key: *(*(*g_stat_config + 8) + 0x10) -> uint16_t[+0x80].
        const auto* cfg_ptr = reinterpret_cast<const uint8_t*>(*syms.g_stat_config);
        if (!cfg_ptr || reinterpret_cast<uintptr_t>(cfg_ptr) < 0x10000u) return false;
        const auto* cfg_obj = *reinterpret_cast<const uint8_t* const*>(cfg_ptr);
        if (!cfg_obj || reinterpret_cast<uintptr_t>(cfg_obj) < 0x10000u) return false;
        const auto* cfg_sub = *reinterpret_cast<const uint8_t* const*>(cfg_obj + 0x08);
        if (!cfg_sub || reinterpret_cast<uintptr_t>(cfg_sub) < 0x10000u) return false;
        const auto* cfg_tbl = *reinterpret_cast<const uint8_t* const*>(cfg_sub + 0x10);
        if (!cfg_tbl || reinterpret_cast<uintptr_t>(cfg_tbl) < 0x10000u) return false;
        const uint16_t hp_stat_key = *reinterpret_cast<const uint16_t*>(cfg_tbl + 0x80);

        const uint64_t time_offset = *reinterpret_cast<const uint64_t*>(syms.g_time_offset);
        using FnGetTickTime = uint64_t(__fastcall*)();
        const uint64_t now_tick = time_offset + reinterpret_cast<FnGetTickTime>(syms.fn_get_tick_time)();

        // Resolve actor read lock object from stat_mgr->[0]->[+0x08]->[+0x08] and validate its vtable.
        const auto* sm_owner = *reinterpret_cast<const uint8_t* const*>(stat_mgr);
        if (!sm_owner || reinterpret_cast<uintptr_t>(sm_owner) < 0x10000u) return false;
        const auto* lock_parent = *reinterpret_cast<const uint8_t* const*>(sm_owner + 0x08);
        if (!lock_parent || reinterpret_cast<uintptr_t>(lock_parent) < 0x10000u) return false;
        void* lock_obj = *reinterpret_cast<void* const*>(lock_parent + 0x08);
        if (!lock_obj || reinterpret_cast<uintptr_t>(lock_obj) < 0x10000u) return false;
        const auto* lock_vt = *reinterpret_cast<const uintptr_t* const*>(lock_obj);
        if (!lock_vt ||
            !is_in_range(lock_vt[3], syms.code_base, syms.code_size) ||
            !is_in_range(lock_vt[4], syms.code_base, syms.code_size)) {
            return false;
        }

        using FnAcquireReadLock = void(__fastcall*)(void**, void*);
        using FnGetCurrentStat = void(__fastcall*)(const void*, int64_t*, uint16_t, uint64_t);
        using FnGetMaxStat = void(__fastcall*)(const void*, int64_t*, uint16_t);

        int64_t cur_hp = 0;
        int64_t max_hp = 0;

        reinterpret_cast<FnAcquireReadLock>(syms.fn_actor_read_lock)(&lock_holder, lock_obj);
        if (!lock_holder) {
            return false;
        }
        reinterpret_cast<FnGetCurrentStat>(syms.fn_get_current_stat)(stat_mgr, &cur_hp, hp_stat_key, now_tick);
        {
            void* to_release = lock_holder;
            lock_holder = nullptr;
            seh_release_actor_read_lock(to_release);
        }

        reinterpret_cast<FnAcquireReadLock>(syms.fn_actor_read_lock)(&lock_holder, lock_obj);
        if (!lock_holder) {
            return false;
        }
        reinterpret_cast<FnGetMaxStat>(syms.fn_get_max_stat)(stat_mgr, &max_hp, hp_stat_key);
        {
            void* to_release = lock_holder;
            lock_holder = nullptr;
            seh_release_actor_read_lock(to_release);
        }

        if (max_hp > 0) {
            const double ratio = static_cast<double>(cur_hp) / static_cast<double>(max_hp);
            if (std::isfinite(ratio)) {
                out_ratio = static_cast<float>(std::clamp(ratio, 0.0, 1.0));
                ok = true;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (lock_holder) {
            void* to_release = lock_holder;
            lock_holder = nullptr;
            seh_release_actor_read_lock(to_release);
        }
        out_ratio = -1.0f;
        ok = false;
    }
    return ok;
}

bool seh_read_actor_weather(const ResolvedSpouseSymbols& syms, const void* actor_ptr, uint32_t& out_mask) noexcept {
    out_mask = 0;
    if (!actor_ptr || !syms.can_read_actor_weather()) {
        return false;
    }
    __try {
        uint32_t mask = 0;
        alignas(16) uint8_t extra_buf[32] = {};
        using FnGetActorWeather = void(__fastcall*)(const void*, uint32_t*, void*);
        reinterpret_cast<FnGetActorWeather>(syms.fn_get_actor_weather)(actor_ptr, &mask, extra_buf);
        out_mask = mask;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_mask = 0;
        return false;
    }
}

bool seh_read_ingame_hour(const ResolvedSpouseSymbols& syms, int& out_hour) noexcept {
    out_hour = -1;
    if (!syms.can_read_ingame_time()) {
        return false;
    }
    __try {
        const auto* gc = reinterpret_cast<const uint8_t*>(*syms.g_client_time_holder);
        if (!gc || reinterpret_cast<uintptr_t>(gc) < 0x10000u) return false;
        const auto* slot = *reinterpret_cast<const uint8_t* const*>(gc + 0xC8);
        if (!slot || reinterpret_cast<uintptr_t>(slot) < 0x10000u) return false;
        const auto* time_obj = *reinterpret_cast<const uint8_t* const*>(slot);
        if (!time_obj || reinterpret_cast<uintptr_t>(time_obj) < 0x10000u) return false;
        // fn_get_ingame_time writes 32 bytes via vmovups ymm0; out[0]=day, out[1]=hour, out[2]=min, out[3]=sec.
        alignas(32) uint32_t time_buf[8] = {};
        using FnGetInGameTime = void*(__fastcall*)(const void*, void*);
        reinterpret_cast<FnGetInGameTime>(syms.fn_get_ingame_time)(time_obj, time_buf);
        if (time_buf[1] < 24u) {
            out_hour = static_cast<int>(time_buf[1]);
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_hour = -1;
        return false;
    }
}

struct CutsceneQueryResult {
    bool suppressed = false;
    uint8_t ui_mode = 0xFFu;
    bool ui_mode_cutscene_flag = false;
    bool cutscene_mgr_playing = false;
    uint32_t cutscene_id = 0;
    bool quest_dialog_active = false;
    uint16_t quest_dialog_idx = kInvalidIndex16;
    const char* reason = "none";
};

constexpr uint64_t kPostCutsceneGraceMs = 2500u;

CutsceneQueryResult seh_query_cutscene_or_dialogue_state(
    const ResolvedSpouseSymbols& syms,
    const void* /*self_player*/) noexcept {
    CutsceneQueryResult out{};
    if (!syms.can_detect_cutscene()) {
        return out;
    }

    // Lock-free GameState read (mode_mgr + 0x30: 0=loading, 1=title, 2=charselect, 3=dataloading, 4=ingame-global, 5=logout).
    if (syms.g_ui_mode_holder && syms.ui_mode_layout_verified) {
        __try {
            const auto* holder = reinterpret_cast<const uint8_t*>(*syms.g_ui_mode_holder);
            if (holder && reinterpret_cast<uintptr_t>(holder) >= 0x10000u) {
                const auto* mode_mgr = *reinterpret_cast<const uint8_t* const*>(holder + 0x20);
                if (mode_mgr && reinterpret_cast<uintptr_t>(mode_mgr) >= 0x10000u) {
                    out.ui_mode = mode_mgr[syms.ui_mode_current_offset];
                    if (is_cutscene_suppressing_ui_mode(out.ui_mode)) {
                        out.suppressed = true;
                        out.reason = "GameState.LoadingOrMenu";
                    }
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            out.ui_mode = 0xFFu;
        }
    }

    return out;
}

BanterEvent map_mind_reaction_to_banter(MindEvent ev) noexcept {
    switch (ev) {
        case MindEvent::CombatStart:
        case MindEvent::CombatOutnumbered:
            return BanterEvent::CombatStart;
        case MindEvent::CombatVictory:
            return BanterEvent::CombatVictory;
        case MindEvent::PlayerLowHp:
        case MindEvent::SpouseLowHp:
            return BanterEvent::PlayerLowHp;
        case MindEvent::WardrobeChange:
        case MindEvent::WardrobeHideSlot:
            return BanterEvent::WardrobeChange;
        case MindEvent::RideStart:
            return BanterEvent::RideStart;
        case MindEvent::WeatherHarsh:
            return BanterEvent::WeatherHarsh;
        case MindEvent::Nightfall:
            return BanterEvent::Nightfall;
        case MindEvent::ShopVisit:
            return BanterEvent::ShopTease;
        case MindEvent::ReunionLong:
            return BanterEvent::Greeting;
        default:
            return BanterEvent::AutonomousAction;
    }
}

} // namespace

WitchSchool SpouseJobsBridge::lookup_witch_school(uint16_t char_idx) const noexcept {
    if (char_idx == kInvalidIndex16) {
        return WitchSchool::None;
    }
    const auto it = catalog_by_char_idx_.find(char_idx);
    if (it == catalog_by_char_idx_.end()) {
        return WitchSchool::None;
    }
    const auto& rec = catalog_[it->second];
    return classify_witch_school(rec.char_name, rec.store_name);
}

void SpouseJobsBridge::record_mind_event_for_active_spouse(MindEvent ev, uint64_t now_ms) noexcept {
    uint16_t cidx = last_mind_spouse_char_idx_;
    if (cidx == kInvalidIndex16) {
        cidx = wardrobe_last_spouse_char_idx_;
    }
    if (cidx == kInvalidIndex16) {
        LiveMarriedSpouseInfo live{};
        if (seh_find_live_married_spouse(syms_, 30.0f * 30.0f, live)) {
            cidx = live.spouse_char_idx;
        }
    }
    if (cidx == kInvalidIndex16) {
        return;
    }
    last_mind_spouse_char_idx_ = cidx;
    std::lock_guard<std::mutex> lock(mind_mutex_);
    last_mind_emotion_ = mind_engine_.record_event(cidx, lookup_witch_school(cidx), ev, now_ms);
}

void SpouseJobsBridge::init_mind(const std::wstring& mind_ini_path) {
    bool loaded = false;
    size_t tracked = 0;
    {
        std::lock_guard<std::mutex> lock(mind_mutex_);
        mind_ini_path_ = mind_ini_path;
        loaded = mind_engine_.load_file(mind_ini_path_);
        tracked = mind_engine_.tracked_spouse_count();
    }
    nax::Logger::instance().info(
        "CompanionMind initialized: loaded=%d trackedSpouses=%zu.",
        loaded ? 1 : 0,
        tracked);
}

void SpouseJobsBridge::flush_mind_state(uint64_t now_ms, bool force) {
    std::lock_guard<std::mutex> lock(mind_mutex_);
    mind_engine_.save_file_if_dirty(mind_ini_path_, now_ms, force);
}

bool SpouseJobsBridge::is_cutscene_or_dialogue_suppressed(uint64_t now_ms, bool include_post_grace) const noexcept {
    return is_cutscene_suppressed_window(
        cutscene_suppressed_,
        now_ms,
        cutscene_ended_ms_,
        include_post_grace ? kPostCutsceneGraceMs : 0u);
}

void SpouseJobsBridge::update_cutscene_suppression(uint64_t now_ms) noexcept {
    if (!syms_.can_detect_cutscene()) {
        return;
    }
    RawPlayerState ps{};
    const void* self_player = nullptr;
    if (seh_read_player_state(syms_, ps) && ps.ready) {
        self_player = ps.self_player;
    }
    const CutsceneQueryResult q = seh_query_cutscene_or_dialogue_state(syms_, self_player);
    last_ui_mode_ = q.ui_mode;
    last_cutscene_id_ = q.cutscene_id;
    last_quest_dialog_idx_ = q.quest_dialog_idx;

    if (q.suppressed && !cutscene_suppressed_) {
        cutscene_suppressed_ = true;
        banter_overlay_.clear();
        spouse_voice_player().stop();
        pending_summon_banter_ = false;
        pending_kiss_banter_ = false;
        write_expression_snapshot(MoodExpressionSnapshot{});
        if (is_lip_kiss_active() || has_any_active_pose_hook()) {
            stop_lip_kiss_and_restore_hooks();
        }
        nax::Logger::instance().info(
            "Cutscene/dialogue started (%s, uiMode=%u csFlag=%d csMgr=%d csId=%u qDlg=%d idx=%u): suppressing spouse banter, voice, and expressions.",
            q.reason,
            static_cast<unsigned>(q.ui_mode),
            q.ui_mode_cutscene_flag ? 1 : 0,
            q.cutscene_mgr_playing ? 1 : 0,
            q.cutscene_id,
            q.quest_dialog_active ? 1 : 0,
            static_cast<unsigned>(q.quest_dialog_idx));
    } else if (!q.suppressed && cutscene_suppressed_) {
        cutscene_suppressed_ = false;
        cutscene_ended_ms_ = now_ms;
        nax::Logger::instance().info(
            "Cutscene/dialogue ended (uiMode=%u): resuming spouse banter and Companion Mind after settle grace.",
            static_cast<unsigned>(q.ui_mode));
    }
}

void SpouseJobsBridge::log_companion_mind_diagnostics(const SpouseJobsConfig& cfg) noexcept {
    const uint16_t cidx = (last_mind_spouse_char_idx_ != kInvalidIndex16)
        ? last_mind_spouse_char_idx_
        : wardrobe_last_spouse_char_idx_;
    float player_hp = -1.0f;
    float spouse_hp = -1.0f;
    uint32_t weather_mask = 0;
    bool weather_ok = false;
    int ingame_hour = -1;
    LiveMarriedSpouseInfo spouse{};
    if (seh_find_live_married_spouse(syms_, 30.0f * 30.0f, spouse)) {
        if (spouse.self_player) {
            seh_read_actor_hp_ratio(syms_, spouse.self_player, player_hp);
            weather_ok = seh_read_actor_weather(syms_, spouse.self_player, weather_mask);
        }
        if (spouse.spouse_actor) {
            seh_read_actor_hp_ratio(syms_, spouse.spouse_actor, spouse_hp);
        }
    }
    seh_read_ingame_hour(syms_, ingame_hour);
    const uint32_t enemies = g_observed_enemy_count.load(std::memory_order_relaxed);

    SpouseMindState snap{};
    bool has_state = false;
    {
        std::lock_guard<std::mutex> lock(mind_mutex_);
        if (cidx != kInvalidIndex16) {
            if (const auto* st = mind_engine_.find(cidx)) {
                snap = *st;
                has_state = true;
            }
        }
    }
    nax::Logger::instance().info(
        "CompanionMind status: enabled=%d charIdx=%u hasState=%d emotion=%s personality=%s warmth=%.2f mood=%.2f tension=%.2f socialNeed=%.2f | sensors: pHP=%.0f%% sHP=%.0f%% weather=0x%X(ok=%d) hour=%d enemies=%u | cutscene: suppressed=%d uiMode=%u csId=%u qDlgIdx=%u | lastDecision='%s'",
        cfg.enable_companion_mind ? 1 : 0,
        static_cast<unsigned>(cidx),
        has_state ? 1 : 0,
        has_state ? spouse_emotion_name(classify_spouse_emotion(snap)) : "none",
        has_state ? spouse_personality_name(snap.personality) : "none",
        snap.warmth,
        snap.mood,
        snap.tension,
        snap.social_need,
        player_hp >= 0.0f ? (player_hp * 100.0f) : -1.0f,
        spouse_hp >= 0.0f ? (spouse_hp * 100.0f) : -1.0f,
        weather_mask,
        weather_ok ? 1 : 0,
        ingame_hour,
        enemies,
        cutscene_suppressed_ ? 1 : 0,
        static_cast<unsigned>(last_ui_mode_),
        last_cutscene_id_,
        static_cast<unsigned>(last_quest_dialog_idx_),
        last_mind_decision_reason_.c_str());
}

void SpouseJobsBridge::update_mind(const SpouseJobsConfig& cfg, uint64_t now_ms) {
    if (!cfg.enabled || !cfg.enable_companion_mind) {
        write_expression_snapshot(MoodExpressionSnapshot{});
        return;
    }
    if (cutscene_suppressed_) {
        write_expression_snapshot(MoodExpressionSnapshot{});
        return;
    }

    LiveMarriedSpouseInfo spouse{};
    const bool found_near = seh_find_live_married_spouse(syms_, 30.0f * 30.0f, spouse);
    uint16_t active_char_idx = found_near ? spouse.spouse_char_idx : last_mind_spouse_char_idx_;
    if (active_char_idx == kInvalidIndex16) {
        active_char_idx = wardrobe_last_spouse_char_idx_;
    }
    if (active_char_idx == kInvalidIndex16) {
        write_expression_snapshot(MoodExpressionSnapshot{});
        return;
    }
    last_mind_spouse_char_idx_ = active_char_idx;

    if (!has_seen_combat_mode_) {
        has_seen_combat_mode_ = true;
        last_seen_combat_mode_ = cfg.spouse_combat_mode;
    } else if (last_seen_combat_mode_ != cfg.spouse_combat_mode) {
        last_seen_combat_mode_ = cfg.spouse_combat_mode;
        std::lock_guard<std::mutex> lock(mind_mutex_);
        mind_engine_.record_event(
            active_char_idx,
            lookup_witch_school(active_char_idx),
            cfg.spouse_combat_mode == SpouseCombatMode::Passive ? MindEvent::CombatModePassive : MindEvent::CombatModeFight,
            now_ms);
    }

    // Whenever periodic SyncSpouseCombat is not actively polling the server shard (combat control off,
    // Fight mode with aggro mirroring off, non-following spouse, or tactical pullback window), dispatch a
    // read-only aggro probe (combat_passive=2) throttled to >= 2000ms so Companion Mind sees live enemy counts.
    const bool hold_back_active = (mind_hold_back_until_ms_ != 0 && now_ms < mind_hold_back_until_ms_);
    const bool periodic_sync_active = cfg.enable_spouse_combat &&
        (cfg.spouse_combat_mode == SpouseCombatMode::Passive ||
         (spouse_following_ && cfg.sync_player_aggro_in_fight_mode && !hold_back_active));
    if (found_near && !periodic_sync_active && syms_.can_control_spouse_combat()) {
        const bool probe_cd_ok = (last_mind_aggro_probe_ms_ == 0 ||
            (now_ms >= last_mind_aggro_probe_ms_ && (now_ms - last_mind_aggro_probe_ms_) >= 2000u));
        if (probe_cd_ok) {
            RawPlayerState ps{};
            if (seh_read_player_state(syms_, ps) && ps.ready && ps.self_char_idx != kInvalidIndex16 && init_server_handler_once()) {
                const uint32_t seq = g_server_cmd_seq.fetch_add(1u, std::memory_order_relaxed);
                const uint16_t slot_idx = static_cast<uint16_t>(seq & (kServerCmdSlotCount - 1u));
                auto& slot = g_server_cmd_slots[slot_idx];
                if (slot.ready_seq.load(std::memory_order_acquire) == 0u) {
                    NaxServerSpouseCmd cmd{};
                    cmd.seq = seq;
                    cmd.cmd_kind = static_cast<uint8_t>(ServerCmdKind::SyncSpouseCombat);
                    cmd.self_char_idx = ps.self_char_idx;
                    cmd.combat_passive = 2u; // Read-only aggro probe
                    slot.data = cmd;
                    slot.dispatched_ms.store(now_ms, std::memory_order_relaxed);
                    slot.ready_seq.store(seq, std::memory_order_release);
                    NaxServerSpouseWireToken tok{};
                    tok.seq = seq;
                    tok.slot_idx = slot_idx;
                    last_mind_aggro_probe_ms_ = now_ms;
                    if (!seh_post_server_token(syms_, ps.self_actor_key, ps.self_session_id, tok)) {
                        slot.dispatched_ms.store(0, std::memory_order_relaxed);
                        slot.ready_seq.store(0, std::memory_order_release);
                    }
                }
            }
        }
    }

    const uint64_t obs_ms = g_observed_enemy_count_ms.load(std::memory_order_relaxed);
    const bool enemy_fresh = (obs_ms != 0 && now_ms >= obs_ms && (now_ms - obs_ms) <= 6000u);
    const uint32_t live_enemies = enemy_fresh ? g_observed_enemy_count.load(std::memory_order_relaxed) : 0u;

    float player_hp = -1.0f;
    float spouse_hp = -1.0f;
    uint32_t weather_mask = 0;
    bool weather_ok = false;
    int ingame_hour = -1;

    if (found_near && spouse.self_player) {
        seh_read_actor_hp_ratio(syms_, spouse.self_player, player_hp);
        if (spouse.spouse_actor) {
            seh_read_actor_hp_ratio(syms_, spouse.spouse_actor, spouse_hp);
        }
        weather_ok = seh_read_actor_weather(syms_, spouse.self_player, weather_mask);
    }
    seh_read_ingame_hour(syms_, ingame_hour);

    const WitchSchool school = lookup_witch_school(active_char_idx);
    const uint16_t desired_weapon_idx = (cfg.spouse_weapon_item_key != 0)
        ? resolve_item_idx_by_key(cfg.spouse_weapon_item_key)
        : kInvalidIndex16;

    MindSensorInput in{};
    in.now_ms = now_ms;
    in.spouse_char_idx = active_char_idx;
    in.witch_school = school;
    in.spouse_present = found_near;
    in.is_following = spouse_following_;
    in.combat_passive = (cfg.spouse_combat_mode == SpouseCombatMode::Passive);
    in.is_mounted = (spouse_mounted_vehicle_key_ != 0);
    in.kiss_active = is_lip_kiss_active();
    in.shop_open = spouse_shop_session_active_;
    in.dist_to_player_m = found_near ? std::sqrt(std::max(0.0f, spouse.dist_sq)) : 999.0f;
    in.enemy_count = live_enemies;
    in.player_hp_ratio = player_hp;
    in.spouse_hp_ratio = spouse_hp;
    in.weather_mask = weather_mask;
    in.weather_valid = weather_ok;
    in.ingame_hour = ingame_hour;
    in.enable_mind = cfg.enable_companion_mind;
    in.enable_autonomy = cfg.enable_mind_autonomy;
    in.allow_autonomous_combat = cfg.mind_allow_autonomous_combat;
    in.allow_autonomous_affection = cfg.mind_allow_autonomous_affection && cfg.enable_real_lip_kiss && syms_.can_run_real_lip_kiss();
    in.has_configured_weapon = (desired_weapon_idx != kInvalidIndex16);
    in.weapon_already_equipped = (found_near && last_equipped_actor_key_ == spouse.spouse_actor_key && last_equipped_item_idx_ == desired_weapon_idx);
    in.autonomy_cooldown_sec = cfg.mind_autonomy_cooldown_seconds;

    MindTickResult res{};
    MoodExpressionSnapshot expr_snap{};
    {
        std::lock_guard<std::mutex> lock(mind_mutex_);
        res = mind_engine_.tick(in);
        if (res.state_valid && found_near && cfg.enable_mind_expressions && cfg.mind_expression_intensity_percent > 0u) {
            const float scale = static_cast<float>(cfg.mind_expression_intensity_percent) * 0.01f;
            if (const auto* st = mind_engine_.find(active_char_idx)) {
                const float elapsed_sec = static_cast<float>(now_ms % 3600000ull) * 0.001f;
                expr_snap.pose = compute_expression_pose(*st, elapsed_sec, in.dist_to_player_m, live_enemies > 0, scale);
                expr_snap.active = true;
            }
        }
    }
    if (!res.state_valid) {
        write_expression_snapshot(MoodExpressionSnapshot{});
        return;
    }

    const SpouseEmotion prev_emo = last_mind_emotion_;
    last_mind_emotion_ = res.emotion;

    if (found_near && !logged_mind_sensors_once_) {
        logged_mind_sensors_once_ = true;
        SpouseMindState snap{};
        {
            std::lock_guard<std::mutex> lock(mind_mutex_);
            if (const auto* st = mind_engine_.find(active_char_idx)) {
                snap = *st;
            }
        }
        nax::Logger::instance().info(
            "CompanionMind live sensors: charIdx=%u emotion=%s personality=%s warmth=%.2f mood=%.2f pHP=%.0f%% sHP=%.0f%% weather=0x%X(ok=%d) hour=%d enemies=%u uiMode=%u csSuppressed=%d.",
            static_cast<unsigned>(active_char_idx),
            spouse_emotion_name(res.emotion),
            spouse_personality_name(snap.personality),
            snap.warmth,
            snap.mood,
            player_hp >= 0.0f ? (player_hp * 100.0f) : -1.0f,
            spouse_hp >= 0.0f ? (spouse_hp * 100.0f) : -1.0f,
            weather_mask,
            weather_ok ? 1 : 0,
            ingame_hour,
            live_enemies,
            static_cast<unsigned>(last_ui_mode_),
            cutscene_suppressed_ ? 1 : 0);
    }

    // 1. Publish continuous facial expression snapshot to lock-free PoseModifier box.
    write_expression_snapshot(expr_snap);

    const bool cutscene_window = is_cutscene_or_dialogue_suppressed(now_ms, true);

    // 2. Fire context-aware reaction banter on mood/combat/HP/weather/night/reunion transitions.
    bool spoke_this_tick = false;
    if (!cutscene_window && cfg.enable_mind_reactions && res.reaction.triggered) {
        const BanterEvent bev = map_mind_reaction_to_banter(res.reaction.event);
        spoke_this_tick = fire_spouse_banter(bev, cfg, now_ms, res.reaction.high_priority);
    }

    // 3. Execute autonomous Utility AI decision when triggered, committing cooldowns ONLY if acted == true.
    if (!cutscene_window && cfg.enable_mind_autonomy && res.decision.kind != AutonomousDecisionKind::None) {
        bool acted = false;
        switch (res.decision.kind) {
            case AutonomousDecisionKind::CastProtectiveBlessing:
                if (school != WitchSchool::None && syms_.fn_apply_self_skill) {
                    acted = request_cast_witch_magic(cfg, school, now_ms);
                }
                break;
            case AutonomousDecisionKind::EquipCombatWeapon:
                acted = request_equip_spouse_weapon(cfg, now_ms, false);
                break;
            case AutonomousDecisionKind::HoldBackCombat: {
                SpouseJobsConfig passive_tmp = cfg;
                passive_tmp.spouse_combat_mode = SpouseCombatMode::Passive;
                acted = request_sync_spouse_combat(passive_tmp, now_ms);
                if (acted) {
                    mind_hold_back_until_ms_ = now_ms + 12000u;
                }
                break;
            }
            case AutonomousDecisionKind::PressCombatAggro: {
                if (cfg.enable_spouse_combat && cfg.sync_player_aggro_in_fight_mode) {
                    SpouseJobsConfig fight_tmp = cfg;
                    fight_tmp.spouse_combat_mode = SpouseCombatMode::Fight;
                    acted = request_sync_spouse_combat(fight_tmp, now_ms);
                    if (acted) {
                        mind_hold_back_until_ms_ = 0;
                    }
                }
                break;
            }
            case AutonomousDecisionKind::InitiateAffection:
                acted = request_kiss_spouse(cfg, now_ms);
                break;
            case AutonomousDecisionKind::None:
            default:
                break;
        }
        if (acted) {
            {
                std::lock_guard<std::mutex> lock(mind_mutex_);
                mind_engine_.commit_decision(active_char_idx, res.decision.kind, now_ms);
            }
            last_mind_decision_reason_ = res.decision.reason ? res.decision.reason : "";
            nax::Logger::instance().info(
                "CompanionMind decision: kind=%u emotion=%s score=%.2f reason='%s' (enemies=%u pHP=%.0f%% sHP=%.0f%% hr=%d w=0x%X).",
                static_cast<unsigned>(res.decision.kind),
                spouse_emotion_name(res.emotion),
                res.decision.score,
                last_mind_decision_reason_.c_str(),
                live_enemies,
                player_hp >= 0.0f ? (player_hp * 100.0f) : -1.0f,
                spouse_hp >= 0.0f ? (spouse_hp * 100.0f) : -1.0f,
                ingame_hour,
                weather_mask);
            if (!spoke_this_tick && cfg.enable_mind_reactions &&
                res.decision.kind != AutonomousDecisionKind::InitiateAffection) {
                fire_spouse_banter(BanterEvent::AutonomousAction, cfg, now_ms, false);
            }
        }
    }

    // 4. Refresh Hub UI live mood readout if Hub is visible and mood changed or 2s elapsed.
    if (wardrobe_overlay_.is_visible() &&
        (prev_emo != res.emotion || last_mind_hud_push_ms_ == 0 ||
         (now_ms >= last_mind_hud_push_ms_ && (now_ms - last_mind_hud_push_ms_) >= 2000u))) {
        last_mind_hud_push_ms_ = now_ms;
        publish_wardrobe_snapshot(cfg, true);
    }

    // 5. Periodically persist NaxSpouseMind.ini atomically when dirty.
    flush_mind_state(now_ms, false);
}

} // namespace nax::sj
