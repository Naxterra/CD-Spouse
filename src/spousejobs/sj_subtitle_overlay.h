#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

namespace nax::sj {

class BanterSubtitleOverlay {
public:
    BanterSubtitleOverlay() = default;
    ~BanterSubtitleOverlay();

    BanterSubtitleOverlay(const BanterSubtitleOverlay&) = delete;
    BanterSubtitleOverlay& operator=(const BanterSubtitleOverlay&) = delete;

    void start();
    void request_stop_async() noexcept;
    void shutdown();

    // Non-blocking call from simulation thread to show a subtitle line.
    void show_line(
        const std::string& speaker_utf8,
        const std::string& text_utf8,
        uint32_t duration_ms,
        uint8_t opacity,
        uint32_t bottom_offset_px,
        uint32_t ui_scale_percent = 0u) noexcept;

    // Non-blocking call from simulation thread to immediately hide the subtitle bar.
    void clear() noexcept;

private:
    static DWORD WINAPI ui_thread_proc(LPVOID param);
    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    void run_ui_loop();
    void render_layered(HWND hwnd);
    HWND find_game_window() const noexcept;

    HANDLE thread_handle_ = nullptr;
    std::atomic<HWND> hwnd_{nullptr};
    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> active_hint_{false};

    mutable std::mutex mutex_;
    std::wstring speaker_w_;
    std::wstring text_w_;
    uint64_t show_start_ms_ = 0;
    uint64_t show_end_ms_ = 0;
    uint8_t target_opacity_ = 225;
    uint32_t bottom_offset_px_ = 110;
    uint32_t ui_scale_percent_ = 0u;
    bool active_ = false;
    bool dirty_ = false;

    HFONT font_speaker_ = nullptr;
    HFONT font_body_ = nullptr;
    int cached_dpi_ = 96;
    HBITMAP cached_bmp_ = nullptr;
    int cached_win_w_ = 0;
    int cached_win_h_ = 0;
    int cached_game_w_ = 0;
    std::wstring cached_speaker_;
    std::wstring cached_text_;
    HWND cached_game_hwnd_ = nullptr;
    uint64_t cached_game_hwnd_ms_ = 0;
    BYTE last_applied_alpha_ = 0;
    int last_pos_x_ = 0;
    int last_pos_y_ = 0;
    bool has_presented_ = false;
};

} // namespace nax::sj
