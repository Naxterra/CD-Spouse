#pragma once

#include "sj_wardrobe.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace nax::sj {

struct WardrobeUiItem {
    std::string name;
    std::string label;
};

struct WardrobeUiSnapshot {
    bool world_ready = false;
    bool wardrobe_api_ready = false;
    bool has_live_spouse = false;
    uint16_t spouse_char_idx = kInvalidIndex16;
    uint32_t spouse_actor_key = 0;
    NpcGender spouse_gender = NpcGender::Female;
    std::string spouse_name;
    size_t total_catalog_parts = 0;
    uint32_t toggle_hotkey = 0;
    std::array<std::vector<WardrobeUiItem>, kWardrobeSlotCount> items_by_slot{};
    SpouseOutfitPreset active_preset{};
    std::array<std::string, kWardrobeSlotCount> live_attached_part{};
};

struct WardrobeUiCommand {
    enum class Kind : uint8_t {
        SelectPart = 0,
        HideSlot = 1,
        ResetSlot = 2,
        ResetAll = 3,
    };
    Kind kind = Kind::SelectPart;
    WardrobeSlot slot = WardrobeSlot::UpperBody;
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
    void set_visible(bool visible);
    bool is_visible() const noexcept { return visible_.load(std::memory_order_acquire); }

    void update_snapshot(const WardrobeUiSnapshot& snap);
    std::vector<WardrobeUiCommand> drain_commands();
    void on_wm_paint();

private:
    static unsigned long __stdcall thread_entry(void* param);
    void run_ui_loop();
    void handle_paint();
    void handle_lbutton_down(int x, int y);
    void handle_mouse_wheel(int delta);
    void handle_key_down(uint32_t vk);
    void position_window();
    void push_command(WardrobeUiCommand cmd);
    void step_slot_item(int delta);
    void pick_random_slot_item();

    struct HitRect {
        enum class Kind : uint8_t {
            CloseBtn,
            SlotTab,
            PartRow,
            BtnPrev,
            BtnNext,
            BtnRandom,
            BtnHide,
            BtnResetSlot,
            BtnResetAll,
            ScrollUp,
            ScrollDown,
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
    void* font_title_ = nullptr;
    void* font_bold_ = nullptr;
    void* font_norm_ = nullptr;
    void* font_small_ = nullptr;

    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> visible_{false};
    std::atomic<bool> snapshot_dirty_{false};

    std::mutex mutex_;
    WardrobeUiSnapshot snap_{};
    std::vector<WardrobeUiCommand> pending_cmds_;

    WardrobeSlot selected_slot_ = WardrobeSlot::UpperBody;
    int scroll_offset_ = 0;
    uint32_t rng_state_ = 0x5A17C3E1u;
    std::vector<HitRect> hit_rects_;
};

} // namespace nax::sj
