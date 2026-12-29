#pragma once

#include "sj_config.h"
#include "sj_icon_loader.h"
#include "sj_lang.h"
#include "sj_loadout.h"
#include "sj_mind.h"
#include "sj_wardrobe.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace nax::sj {

enum class HubTab : uint8_t {
    Wardrobe = 0,
    Companion = 1,
    Hotkeys = 2,
    Settings = 3,
    Gear = 4,
    Aura = 5,
};

enum class GearCategory : uint8_t {
    Weapon = 0,
    Offhand = 1,
    Armor = 2,
    Accessory = 3,
};
constexpr size_t kGearCategoryCount = 4;

struct GearUiItem {
    uint32_t item_key = 0;
    uint16_t item_idx = kInvalidIndex16;
    uint16_t icon_idx = kInvalidIndex16;
    std::string label;
    std::string subtitle;
    std::string internal_name;
    std::string icon_key;
};

enum class HubActionId : uint8_t {
    SummonSpouse = 0,
    ToggleFollow = 1,
    ToggleCombatMode = 2,
    ToggleRide = 3,
    TriggerBanter = 4,
    EquipWeapon = 5,
    DumpStatus = 6,
    OpenSpouseShop = 7,
    OpenSpouseSellShop = 8,
    OpenWitchSocketAdd = 9,
    OpenWitchSocketEquip = 10,
    OpenWitchSocketUnequip = 11,
    KissSpouse = 12,
};

struct WardrobeUiItem {
    std::string name;
    std::string label;
    std::string icon_key;
};

struct WardrobeUiSnapshot {
    bool world_ready = false;
    bool wardrobe_api_ready = false;
    bool has_live_spouse = false;
    bool spouse_following = false;
    bool spouse_has_shop = false;
    bool spouse_is_witch = false;
    bool kiss_active = false;
    bool mind_valid = false;
    SpouseEmotion mind_emotion = SpouseEmotion::Calm;
    SpousePersonality mind_personality = SpousePersonality::Balanced;
    float mind_warmth = 0.58f;
    float mind_mood = 0.62f;
    float mind_tension = 0.0f;
    uint32_t mind_battles_together = 0;
    std::string mind_last_decision;
    uint16_t spouse_char_idx = kInvalidIndex16;
    uint32_t spouse_actor_key = 0;
    NpcGender spouse_gender = NpcGender::Female;
    std::string spouse_name;
    size_t total_catalog_parts = 0;
    SpouseJobsConfig config{};
    std::array<std::vector<WardrobeUiItem>, kWardrobeSlotCount> items_by_slot{};
    std::array<std::vector<GearUiItem>, kGearCategoryCount> gear_by_cat{};
    WitchSchool spouse_native_school = WitchSchool::None;
    CompanionLoadoutStats loadout_stats{};
    bool equip_gear_api_ready = false;
    bool aura_vfx_api_ready = false;
    bool aura_tuner_preview_active = false;
    std::array<uint32_t, kAuraLayerCount> aura_live_keys{};
    std::vector<uint32_t> valid_effect_keys{};
    SpouseOutfitPreset active_preset{};
    std::array<std::string, kWardrobeSlotCount> live_attached_part{};
};

struct WardrobeUiCommand {
    enum class Kind : uint8_t {
        SelectPart = 0,
        HideSlot = 1,
        ResetSlot = 2,
        ResetAll = 3,
        TriggerAction = 4,
        ToggleConfigField = 5,
        StepConfigField = 6,
        ClearHotkeySlot = 7,
        EquipGearItem = 8,
        ClearGearSlot = 9,
        AuraUpdateLayer = 10,
        AuraSetPreview = 11,
        AuraDetachAll = 12,
        AuraBlacklistKey = 13,
        AuraSaveToIni = 14,
        AuraResetLayer = 15,
        AuraResetSchool = 16,
        SetLanguageCode = 17,
    };
    Kind kind = Kind::SelectPart;
    WardrobeSlot slot = WardrobeSlot::UpperBody;
    HubActionId action = HubActionId::SummonSpouse;
    int field_id = 0;
    int step_delta = 0;
    uint8_t gear_cat = 0;
    uint16_t gear_item_idx = kInvalidIndex16;
    uint32_t gear_item_key = 0;
    uint8_t aura_school_idx = 0;
    uint8_t aura_layer_idx = 0;
    bool aura_preview_on = false;
    bool aura_save_ini = false;
    AuraLayerConfig aura_layer_cfg{};
    std::string part_name;
};

class SpouseWardrobeOverlay {
public:
    SpouseWardrobeOverlay() = default;
    ~SpouseWardrobeOverlay();

    SpouseWardrobeOverlay(const SpouseWardrobeOverlay&) = delete;
    SpouseWardrobeOverlay& operator=(const SpouseWardrobeOverlay&) = delete;

    void start();
    void stop() noexcept;
    void request_stop_async() noexcept;

    void toggle_visible();
    void open_tab(HubTab tab);
    void set_visible(bool visible);
    bool is_visible() const noexcept { return visible_.load(std::memory_order_acquire); }
    bool is_search_focused() const noexcept { return search_focused_atomic_.load(std::memory_order_acquire); }

    int capture_hotkey_slot() const noexcept { return capture_hotkey_slot_.load(std::memory_order_acquire); }
    void finish_hotkey_capture() noexcept;
    void set_live_capture_mods(uint32_t mods) noexcept;

    void set_lang_dir(const std::wstring& lang_dir);
    void update_snapshot(const WardrobeUiSnapshot& snap);
    std::vector<WardrobeUiCommand> drain_commands();
    void on_wm_paint();
    bool is_stop_requested() const noexcept { return stop_requested_.load(std::memory_order_acquire); }

private:
    static unsigned long __stdcall thread_entry(void* param);
    void run_ui_loop();
    void handle_paint();
    void paint_wardrobe_tab(void* rt_ptr, const WardrobeUiSnapshot& snap, float body_top, float body_bot);
    void paint_gear_tab(void* rt_ptr, const WardrobeUiSnapshot& snap, float body_top, float body_bot);
    void paint_companion_tab(void* rt_ptr, const WardrobeUiSnapshot& snap, float body_top, float body_bot);
    void paint_aura_tab(void* rt_ptr, const WardrobeUiSnapshot& snap, float body_top, float body_bot);
    void paint_settings_tab(void* rt_ptr, const WardrobeUiSnapshot& snap, float body_top, float body_bot);
    void paint_hotkeys_tab(void* rt_ptr, const WardrobeUiSnapshot& snap, float body_top, float body_bot);
    bool ensure_d2d_resources(void* hwnd_ptr);
    void recreate_text_formats(const std::string& lang_code) noexcept;
    void sync_language_and_fonts(const std::string& lang_code);
    void reload_lang_if_changed(uint64_t now_ms, bool force);
    std::wstring current_language_display_label(const std::string& lang_code) const;
    const wchar_t* tr(const char* key, const wchar_t* fallback) const noexcept;
    const wchar_t* translated_slot_label(WardrobeSlot s) const noexcept;
    float resolve_ui_scale(uint32_t ui_scale_percent) const noexcept;
    void sync_window_scale(uint32_t ui_scale_percent);
    void release_d2d_target_resources() noexcept;
    void release_d2d_all_resources() noexcept;
    void* get_or_load_d2d_icon(const std::string& icon_key, int size);
    void handle_lbutton_down(int x, int y);
    void handle_mouse_move(int x, int y);
    void handle_mouse_leave();
    void handle_lbutton_up();
    void show_toast(const std::wstring& msg, bool warn = false) noexcept;
    void handle_mouse_wheel(int delta);
    void handle_char(wchar_t ch);
    void handle_keydown(unsigned int vk);
    void set_search_focused(bool focused) noexcept;
    bool resolve_item_icon(const WardrobeUiItem& item, WardrobeSlot slot, std::string& out_key, bool& out_exact) const;
    bool resolve_gear_icon(const GearUiItem& item, std::string& out_key) const;
    std::vector<int> build_filtered_indices(const std::vector<WardrobeUiItem>& items) const;
    void position_window();
    void step_slot_item(int delta);
    void pick_random_slot_item();
    void apply_toggle_chip(int toggle_id);
    void apply_stepper(int stepper_id, int delta);
    void emit_aura_layer_update(bool save_ini);
    void schedule_aura_debounce() noexcept;
    void flush_aura_debounce_if_due(uint64_t now_ms, bool force = false);
    void sync_aura_key_input_from_snap();
    void apply_aura_slider_at_x(int slider_idx, int x);
    void clear_icon_cache() noexcept;

    struct HitRect {
        enum class Kind : uint8_t {
            CloseBtn,
            NavTab,
            SlotTab,
            PartRow,
            BtnPrev,
            BtnNext,
            BtnRandom,
            BtnHide,
            BtnResetSlot,
            BtnResetAll,
            BtnPreviewsOnly,
            ScrollUp,
            ScrollDown,
            ScrollTrack,
            ScrollThumb,
            SearchBox,
            SearchClear,
            ActionBtn,
            ToggleChip,
            StepperMinus,
            StepperPlus,
            HotkeyRow,
            HotkeyClear,
            TitleBar,
            GearCatTab,
            GearRow,
            BtnClearGearSlot,
            AuraSchoolTab,
            AuraLayerTab,
            AuraCandPrev,
            AuraCandNext,
            AuraValidPrev,
            AuraValidNext,
            AuraKeyBox,
            AuraKeyApply,
            AuraTestToggle,
            AuraDetachAll,
            AuraBlacklist,
            AuraAnchorPrev,
            AuraAnchorNext,
            AuraTintPrev,
            AuraTintNext,
            AuraSliderBar,
            AuraSliderMinus,
            AuraSliderPlus,
            AuraSaveIni,
            AuraResetLayer,
            AuraResetSchool,
        };
        int left = 0;
        int top = 0;
        int right = 0;
        int bottom = 0;
        Kind kind = Kind::CloseBtn;
        int index = 0;
    };

    void* thread_handle_ = nullptr;
    std::atomic<void*> hwnd_{nullptr};
    void* return_hwnd_ = nullptr;
    void* d2d_factory_ = nullptr;
    void* d2d_rt_ = nullptr;
    void* dwrite_factory_ = nullptr;
    void* tf_serif_title_ = nullptr;
    void* tf_serif_sub_ = nullptr;
    void* tf_bold_ = nullptr;
    void* tf_norm_ = nullptr;
    void* tf_small_ = nullptr;
    void* tf_tiny_ = nullptr;

    WardrobeIconArchive icon_archive_{};
    std::unordered_map<std::string, void*> icon_bmp_cache_;

    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> visible_{false};
    std::atomic<bool> search_focused_atomic_{false};
    std::atomic<bool> aura_edit_in_progress_{false};
    std::atomic<bool> snapshot_dirty_{false};
    std::atomic<int> active_tab_{static_cast<int>(HubTab::Companion)};
    std::atomic<int> capture_hotkey_slot_{-1};
    std::atomic<uint32_t> live_capture_mods_{0};

    std::mutex mutex_;
    WardrobeUiSnapshot snap_{};
    std::vector<WardrobeUiCommand> pending_cmds_;

    WardrobeSlot selected_slot_ = WardrobeSlot::UpperBody;
    GearCategory selected_gear_cat_ = GearCategory::Weapon;
    int scroll_offset_ = 0;
    int gear_scroll_offset_ = 0;
    int settings_scroll_ = 0;
    int aura_school_idx_ = 0;
    int aura_layer_idx_ = 0;
    bool aura_preview_on_ = false;
    bool aura_key_focused_ = false;
    std::string aura_key_input_;
    int dragging_aura_slider_ = -1; // 0=X, 1=Y, 2=Z, 3=Scale
    int aura_slider_left_[4] = {};
    int aura_slider_right_[4] = {};
    bool aura_debounce_pending_ = false;
    uint64_t aura_debounce_due_ms_ = 0u;
    std::string search_query_;
    std::string gear_search_query_;
    bool search_focused_ = false;
    bool previews_only_ = true;
    bool dragging_scroll_ = false;
    int scroll_track_top_ = 0;
    int scroll_track_bot_ = 0;
    int scroll_thumb_h_ = 24;
    int scroll_drag_offset_ = 0;
    int last_filtered_count_ = 0;
    float ui_scale_ = 1.0f;
    int phys_win_w_ = 560;
    int phys_win_h_ = 660;
    HubLangTable lang_{};
    std::vector<HubLanguageChoice> lang_choices_;
    std::string applied_lang_code_ = "en";
    std::wstring active_lang_file_path_;
    bool lang_initialized_ = false;
    std::wstring lang_dir_;
    uint64_t lang_mtime_raw_ = 0u;
    uint64_t last_lang_check_ms_ = 0u;
    int hover_hit_idx_ = -1;
    bool mouse_tracking_ = false;
    bool dragging_window_ = false;
    bool user_positioned_ = false;
    int drag_start_screen_x_ = 0;
    int drag_start_screen_y_ = 0;
    int drag_win_x_ = 0;
    int drag_win_y_ = 0;
    std::wstring toast_text_;
    uint64_t toast_until_ms_ = 0;
    bool toast_is_warn_ = false;
    uint32_t rng_state_ = 0x5A17C3E1u;
    std::vector<HitRect> hit_rects_;
};

} // namespace nax::sj
