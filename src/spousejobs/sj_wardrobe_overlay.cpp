#include "sj_wardrobe_overlay.h"

#include "../common/hotkey_chord.h"
#include "../common/ui_sound.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>

namespace nax::sj {

namespace {

constexpr wchar_t kWardrobeWndClass[] = L"NaxSpouseJobsHubOverlayWnd";
constexpr int kWinW = 780;
constexpr int kWinH = 600;
constexpr int kHeaderH = 46;
constexpr int kTabBarH = 36;
constexpr int kPad = 12;
constexpr int kSidebarW = 196;
constexpr int kVisibleRows = 9;
constexpr int kRowH = 35;

constexpr UINT kMsgSetVisible = WM_APP + 0x51;
constexpr UINT kMsgRepaint = WM_APP + 0x52;
constexpr UINT_PTR kTimerGuardId = 91;

// Dark-mode palette consistent with Nax-AutoLoot, Nax-QuestHelper, and Nax-HDRFix.
constexpr COLORREF kColBg = RGB(18, 20, 26);
constexpr COLORREF kColPanel = RGB(24, 27, 35);
constexpr COLORREF kColCard = RGB(31, 35, 45);
constexpr COLORREF kColRowActive = RGB(58, 32, 36);
constexpr COLORREF kColToggleOn = RGB(28, 52, 42);
constexpr COLORREF kColCapture = RGB(62, 38, 34);
constexpr COLORREF kColBorder = RGB(52, 58, 74);
constexpr COLORREF kColAccent = RGB(204, 58, 58);
constexpr COLORREF kColGold = RGB(230, 184, 92);
constexpr COLORREF kColGreen = RGB(84, 198, 128);
constexpr COLORREF kColText = RGB(235, 238, 245);
constexpr COLORREF kColMuted = RGB(152, 160, 178);
constexpr COLORREF kColBtn = RGB(42, 47, 60);
constexpr COLORREF kColBtnAccent = RGB(154, 44, 44);

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

void fill_rect_solid(HDC hdc, const RECT& rc, COLORREF col) {
    HBRUSH br = CreateSolidBrush(col);
    FillRect(hdc, &rc, br);
    DeleteObject(br);
}

void draw_round_box(HDC hdc, const RECT& rc, COLORREF fill, COLORREF border, int radius = 6) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ old_br = SelectObject(hdc, br);
    HGDIOBJ old_pen = SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br);
    DeleteObject(pen);
}

void draw_text_line(HDC hdc, HFONT font, const RECT& rc, const std::wstring& text, COLORREF color, UINT align = DT_LEFT) {
    HGDIOBJ old_font = SelectObject(hdc, font);
    SetTextColor(hdc, color);
    SetBkMode(hdc, TRANSPARENT);
    RECT copy = rc;
    DrawTextW(hdc, text.c_str(), static_cast<int>(text.size()), &copy,
        align | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(hdc, old_font);
}

HWND find_game_window() {
    struct Finder {
        DWORD pid;
        HWND best;
        int best_area;
    } f{GetCurrentProcessId(), nullptr, 0};

    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto* st = reinterpret_cast<Finder*>(lp);
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != st->pid || !IsWindowVisible(hwnd)) return TRUE;
        const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if ((ex & WS_EX_TOOLWINDOW) != 0) return TRUE;
        RECT rc{};
        if (!GetWindowRect(hwnd, &rc)) return TRUE;
        const int w = rc.right - rc.left;
        const int h = rc.bottom - rc.top;
        if (w < 320 || h < 200) return TRUE;
        const int area = w * h;
        if (area > st->best_area) {
            st->best_area = area;
            st->best = hwnd;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&f));
    return f.best;
}

bool is_process_foreground() noexcept {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

std::wstring detect_game_root_from_exe() {
    wchar_t exe_path[MAX_PATH * 2]{};
    const DWORD len = GetModuleFileNameW(nullptr, exe_path, static_cast<DWORD>(std::size(exe_path)));
    if (len == 0 || len >= std::size(exe_path)) {
        return {};
    }
    std::wstring p(exe_path, len);
    const size_t slash1 = p.find_last_of(L"\\/");
    if (slash1 == std::wstring::npos) return {};
    const std::wstring dir1 = p.substr(0, slash1);
    const size_t slash2 = dir1.find_last_of(L"\\/");
    if (slash2 != std::wstring::npos) {
        const std::wstring leaf = dir1.substr(slash2 + 1);
        if (_wcsicmp(leaf.c_str(), L"bin64") == 0) {
            return dir1.substr(0, slash2);
        }
    }
    return dir1;
}

void draw_icon_bmp(HDC dst, HBITMAP bmp, int x, int y, int size) {
    if (!dst || !bmp || size <= 0) return;
    HDC src_dc = CreateCompatibleDC(dst);
    if (!src_dc) return;
    HGDIOBJ old = SelectObject(src_dc, bmp);
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;
    AlphaBlend(dst, x, y, size, size, src_dc, 0, 0, size, size, bf);
    SelectObject(src_dc, old);
    DeleteDC(src_dc);
}

uint32_t get_hotkey_by_slot(const SpouseJobsConfig& cfg, int slot) noexcept {
    switch (slot) {
        case 0: return cfg.hotkey_menu;
        case 1: return cfg.hotkey_wardrobe;
        case 2: return cfg.hotkey_summon;
        case 3: return cfg.hotkey_toggle_follow;
        case 4: return cfg.hotkey_toggle_combat_mode;
        case 5: return cfg.hotkey_toggle_ride;
        case 6: return cfg.hotkey_banter;
        case 7: return cfg.hotkey_equip_weapon;
        case 8: return cfg.hotkey_toggle;
        case 9: return cfg.hotkey_dump;
        default: return 0u;
    }
}

bool can_edit_wardrobe_locked(const WardrobeUiSnapshot& snap) noexcept {
    return snap.has_live_spouse && snap.config.enabled && snap.config.enable_spouse_wardrobe;
}

LRESULT CALLBACK hub_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = reinterpret_cast<SpouseWardrobeOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (!self) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    switch (msg) {
        case WM_NCHITTEST: {
            POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
            ScreenToClient(hwnd, &pt);
            if (pt.y >= 0 && pt.y < kHeaderH && pt.x < (kWinW - 44)) {
                return HTCAPTION;
            }
            return HTCLIENT;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd, &ps);
            EndPaint(hwnd, &ps);
            self->on_wm_paint();
            return 0;
        }

        case WM_CLOSE:
            if (!self->is_stop_requested()) {
                self->set_visible(false);
                return 0;
            }
            DestroyWindow(hwnd);
            PostQuitMessage(0);
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

SpouseWardrobeOverlay::~SpouseWardrobeOverlay() {
    stop();
}

void SpouseWardrobeOverlay::start() {
    if (thread_handle_) {
        return;
    }
    stop_requested_.store(false, std::memory_order_release);
    thread_handle_ = CreateThread(nullptr, 0, &SpouseWardrobeOverlay::thread_entry, this, 0, nullptr);
}

void SpouseWardrobeOverlay::request_stop_async() noexcept {
    stop_requested_.store(true, std::memory_order_release);
    visible_.store(false, std::memory_order_release);
    capture_hotkey_slot_.store(-1, std::memory_order_release);
    HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
    if (h && IsWindow(h)) {
        PostMessageW(h, WM_CLOSE, 0, 0);
    }
}

void SpouseWardrobeOverlay::stop() noexcept {
    request_stop_async();
    if (thread_handle_) {
        HANDLE h = reinterpret_cast<HANDLE>(thread_handle_);
        WaitForSingleObject(h, 1500);
        CloseHandle(h);
        thread_handle_ = nullptr;
    }
}

void SpouseWardrobeOverlay::toggle_visible() {
    set_visible(!visible_.load(std::memory_order_acquire));
}

void SpouseWardrobeOverlay::open_tab(HubTab tab) {
    active_tab_.store(static_cast<int>(tab), std::memory_order_release);
    capture_hotkey_slot_.store(-1, std::memory_order_release);
    if (!visible_.load(std::memory_order_acquire)) {
        set_visible(true);
    } else {
        HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
        if (h && IsWindow(h)) {
            PostMessageW(h, kMsgRepaint, 0, 0);
        }
    }
}

void SpouseWardrobeOverlay::set_visible(bool visible) {
    if (!visible) {
        capture_hotkey_slot_.store(-1, std::memory_order_release);
    }
    if (visible_.exchange(visible, std::memory_order_acq_rel) == visible) {
        return;
    }
    HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
    if (h && IsWindow(h)) {
        PostMessageW(h, kMsgSetVisible, visible ? 1 : 0, 0);
    }
}

void SpouseWardrobeOverlay::finish_hotkey_capture() noexcept {
    capture_hotkey_slot_.store(-1, std::memory_order_release);
    live_capture_mods_.store(0u, std::memory_order_release);
    HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
    if (h && IsWindow(h) && visible_.load(std::memory_order_acquire)) {
        PostMessageW(h, kMsgRepaint, 0, 0);
    }
}

void SpouseWardrobeOverlay::set_live_capture_mods(uint32_t mods) noexcept {
    if (live_capture_mods_.exchange(mods, std::memory_order_acq_rel) != mods) {
        HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
        if (h && IsWindow(h) && visible_.load(std::memory_order_acquire)) {
            PostMessageW(h, kMsgRepaint, 0, 0);
        }
    }
}

void SpouseWardrobeOverlay::update_snapshot(const WardrobeUiSnapshot& snap) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        snap_ = snap;
        // Preserve any not-yet-drained incremental UI config deltas so rapid clicks never flicker back.
        for (const auto& cmd : pending_cmds_) {
            if (cmd.kind == WardrobeUiCommand::Kind::ToggleConfigField) {
                apply_hub_toggle_field(snap_.config, cmd.field_id);
            } else if (cmd.kind == WardrobeUiCommand::Kind::StepConfigField) {
                apply_hub_step_field(snap_.config, cmd.field_id, cmd.step_delta);
            } else if (cmd.kind == WardrobeUiCommand::Kind::ClearHotkeySlot) {
                assign_hub_hotkey_slot(snap_.config, cmd.field_id, 0u);
            }
        }
    }
    snapshot_dirty_.store(true, std::memory_order_release);
    HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
    if (h && IsWindow(h) && visible_.load(std::memory_order_acquire)) {
        PostMessageW(h, kMsgRepaint, 0, 0);
    }
}

std::vector<WardrobeUiCommand> SpouseWardrobeOverlay::drain_commands() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<WardrobeUiCommand> out;
    out.swap(pending_cmds_);
    return out;
}

unsigned long __stdcall SpouseWardrobeOverlay::thread_entry(void* param) {
    auto* self = reinterpret_cast<SpouseWardrobeOverlay*>(param);
    if (self) {
        self->run_ui_loop();
    }
    return 0;
}

void SpouseWardrobeOverlay::position_window() {
    HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
    if (!h) return;
    RECT grc{};
    HWND game = find_game_window();
    if (game && GetWindowRect(game, &grc)) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        HMONITOR mon = MonitorFromWindow(game, MONITOR_DEFAULTTONEAREST);
        RECT work = grc;
        if (mon && GetMonitorInfoW(mon, &mi)) {
            work = mi.rcWork;
        }
        const int min_x = static_cast<int>(work.left) + 16;
        const int max_x = std::max(min_x, static_cast<int>(work.right) - kWinW - 16);
        const int min_y = static_cast<int>(work.top) + 16;
        const int max_y = std::max(min_y, static_cast<int>(work.bottom) - kWinH - 16);
        // Dock to the left side of the game viewport so the player's spouse remains visible in 3D while browsing.
        const int gx = std::clamp(static_cast<int>(grc.left) + 28, min_x, max_x);
        const int gy = std::clamp(
            static_cast<int>(grc.top) + (static_cast<int>(grc.bottom - grc.top) - kWinH) / 2,
            min_y,
            max_y);
        SetWindowPos(h, HWND_TOPMOST, gx, gy, kWinW, kWinH,
            SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    } else {
        const int sh = GetSystemMetrics(SM_CYSCREEN);
        SetWindowPos(h, HWND_TOPMOST, 28, std::max(16, (sh - kWinH) / 2),
            kWinW, kWinH, SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
}

void* SpouseWardrobeOverlay::get_or_load_icon_bmp(const std::string& icon_key, int size) {
    if (icon_key.empty() || size <= 0 || !icon_archive_.is_open()) {
        return nullptr;
    }
    const std::string cache_key = icon_key + "@" + std::to_string(size);
    const auto it = icon_bmp_cache_.find(cache_key);
    if (it != icon_bmp_cache_.end()) {
        return it->second;
    }
    if (icon_bmp_cache_.size() >= 256u) {
        clear_icon_cache();
    }
    std::vector<uint8_t> bgra;
    if (!icon_archive_.decode_icon_bgra32(icon_key, size, bgra) ||
        bgra.size() != static_cast<size_t>(size) * static_cast<size_t>(size) * 4u) {
        icon_bmp_cache_.emplace(cache_key, nullptr);
        return nullptr;
    }
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = size;
    bmi.bmiHeader.biHeight = -size;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        icon_bmp_cache_.emplace(cache_key, nullptr);
        return nullptr;
    }
    std::memcpy(bits, bgra.data(), bgra.size());
    icon_bmp_cache_.emplace(cache_key, bmp);
    return bmp;
}

void SpouseWardrobeOverlay::clear_icon_cache() noexcept {
    for (auto& kv : icon_bmp_cache_) {
        if (kv.second) {
            DeleteObject(reinterpret_cast<HBITMAP>(kv.second));
            kv.second = nullptr;
        }
    }
    icon_bmp_cache_.clear();
}

void SpouseWardrobeOverlay::run_ui_loop() {
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = hub_wnd_proc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWardrobeWndClass;
    RegisterClassExW(&wc);

    HWND h = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kWardrobeWndClass,
        L"Nax-SpouseJobs Hub",
        WS_POPUP,
        100, 100, kWinW, kWinH,
        nullptr, nullptr, hinst, this);
    if (!h) {
        return;
    }
    hwnd_.store(h, std::memory_order_release);

    // Index Crimson Desert's 0012/0.pamt UI icon archive read-only on the UI thread for real DDS icons.
    const std::wstring game_root = detect_game_root_from_exe();
    if (!game_root.empty()) {
        icon_archive_.open_from_game_root(game_root);
    }

    font_title_ = CreateFontW(-16, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    font_bold_ = CreateFontW(-13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    font_norm_ = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    font_small_ = CreateFontW(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

    SetTimer(h, kTimerGuardId, 150, nullptr);
    position_window();

    MSG msg{};
    while (!stop_requested_.load(std::memory_order_acquire) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.hwnd == h) {
            if (msg.message == kMsgSetVisible) {
                const bool show = (msg.wParam != 0);
                if (show) {
                    HWND fg = GetForegroundWindow();
                    if (fg && fg != h) {
                        return_hwnd_ = fg;
                    }
                    position_window();
                    ClipCursor(nullptr);
                    ShowWindow(h, SW_SHOW);
                    SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
                    SetForegroundWindow(h);
                    SetFocus(h);
                    handle_paint();
                } else {
                    search_focused_ = false;
                    if (dragging_scroll_) {
                        dragging_scroll_ = false;
                        ReleaseCapture();
                    }
                    ShowWindow(h, SW_HIDE);
                    HWND ret = reinterpret_cast<HWND>(return_hwnd_);
                    if (ret && IsWindow(ret) && ret != h) {
                        SetForegroundWindow(ret);
                    }
                }
                continue;
            }
            if (msg.message == kMsgRepaint) {
                if (visible_.load(std::memory_order_acquire) && IsWindowVisible(h)) {
                    handle_paint();
                }
                continue;
            }
            if (msg.message == WM_LBUTTONDOWN) {
                const int x = static_cast<short>(LOWORD(msg.lParam));
                const int y = static_cast<short>(HIWORD(msg.lParam));
                handle_lbutton_down(x, y);
                continue;
            }
            if (msg.message == WM_MOUSEMOVE) {
                if (dragging_scroll_) {
                    const int x = static_cast<short>(LOWORD(msg.lParam));
                    const int y = static_cast<short>(HIWORD(msg.lParam));
                    handle_mouse_move(x, y);
                }
                continue;
            }
            if (msg.message == WM_LBUTTONUP) {
                handle_lbutton_up();
                continue;
            }
            if (msg.message == WM_MOUSEWHEEL) {
                const int delta = GET_WHEEL_DELTA_WPARAM(msg.wParam);
                handle_mouse_wheel(delta);
                continue;
            }
            if (msg.message == WM_CHAR) {
                handle_char(static_cast<wchar_t>(msg.wParam));
                continue;
            }
            if (msg.message == WM_KEYDOWN) {
                handle_keydown(static_cast<unsigned int>(msg.wParam));
                continue;
            }
            if (msg.message == WM_TIMER && msg.wParam == kTimerGuardId) {
                if (visible_.load(std::memory_order_acquire)) {
                    if (!is_process_foreground()) {
                        capture_hotkey_slot_.store(-1, std::memory_order_release);
                        if (IsWindowVisible(h)) ShowWindow(h, SW_HIDE);
                    } else if (!IsWindowVisible(h)) {
                        ClipCursor(nullptr);
                        ShowWindow(h, SW_SHOW);
                        SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
                        SetForegroundWindow(h);
                        handle_paint();
                    }
                } else if (IsWindowVisible(h)) {
                    ShowWindow(h, SW_HIDE);
                }
                continue;
            }
            if (msg.message == WM_CLOSE) {
                DestroyWindow(h);
                break;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    KillTimer(h, kTimerGuardId);
    hwnd_.store(nullptr, std::memory_order_release);
    if (IsWindow(h)) {
        DestroyWindow(h);
    }

    clear_icon_cache();
    if (font_title_) { DeleteObject(reinterpret_cast<HFONT>(font_title_)); font_title_ = nullptr; }
    if (font_bold_) { DeleteObject(reinterpret_cast<HFONT>(font_bold_)); font_bold_ = nullptr; }
    if (font_norm_) { DeleteObject(reinterpret_cast<HFONT>(font_norm_)); font_norm_ = nullptr; }
    if (font_small_) { DeleteObject(reinterpret_cast<HFONT>(font_small_)); font_small_ = nullptr; }
    UnregisterClassW(kWardrobeWndClass, hinst);
}

void SpouseWardrobeOverlay::step_slot_item(int delta) {
    bool blocked_audio = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!can_edit_wardrobe_locked(snap_)) {
            blocked_audio = snap_.config.audio_feedback;
        } else {
        const size_t sidx = static_cast<size_t>(selected_slot_);
        const auto& items = snap_.items_by_slot[sidx];
        if (items.empty()) return;

        const auto& cur = snap_.active_preset.slots[sidx];
        int cur_idx = -1;
        if (cur.mode == WardrobeSlotMode::Custom) {
            for (size_t i = 0; i < items.size(); ++i) {
                if (items[i].name == cur.part_name) {
                    cur_idx = static_cast<int>(i);
                    break;
                }
            }
        }
        const int n = static_cast<int>(items.size());
        const int next_idx = (cur_idx < 0) ? (delta > 0 ? 0 : n - 1) : ((cur_idx + delta) % n + n) % n;
        if (next_idx < scroll_offset_) {
            scroll_offset_ = next_idx;
        } else if (next_idx >= scroll_offset_ + kVisibleRows) {
            scroll_offset_ = std::max(0, next_idx - kVisibleRows + 1);
        }
        const std::string& chosen = items[static_cast<size_t>(next_idx)].name;
        snap_.active_preset.slots[sidx] = WardrobeSlotChoice{WardrobeSlotMode::Custom, chosen};
        WardrobeUiCommand cmd{};
        cmd.kind = WardrobeUiCommand::Kind::SelectPart;
        cmd.slot = selected_slot_;
        cmd.part_name = chosen;
        if (pending_cmds_.size() < 64u) {
            pending_cmds_.push_back(std::move(cmd));
        }
        }
    }
    if (blocked_audio) nax::play_ui_sound_async(nax::UiSoundKind::ToggleOff);
    handle_paint();
}

void SpouseWardrobeOverlay::pick_random_slot_item() {
    bool blocked_audio = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!can_edit_wardrobe_locked(snap_)) {
            blocked_audio = snap_.config.audio_feedback;
        } else {
        const size_t sidx = static_cast<size_t>(selected_slot_);
        const auto& items = snap_.items_by_slot[sidx];
        if (items.empty()) return;

        rng_state_ ^= rng_state_ << 13;
        rng_state_ ^= rng_state_ >> 17;
        rng_state_ ^= rng_state_ << 5;
        const int idx = static_cast<int>(rng_state_ % items.size());
        scroll_offset_ = std::clamp(idx - kVisibleRows / 2, 0, std::max(0, static_cast<int>(items.size()) - kVisibleRows));

        const std::string& chosen = items[static_cast<size_t>(idx)].name;
        snap_.active_preset.slots[sidx] = WardrobeSlotChoice{WardrobeSlotMode::Custom, chosen};
        WardrobeUiCommand cmd{};
        cmd.kind = WardrobeUiCommand::Kind::SelectPart;
        cmd.slot = selected_slot_;
        cmd.part_name = chosen;
        if (pending_cmds_.size() < 64u) {
            pending_cmds_.push_back(std::move(cmd));
        }
        }
    }
    if (blocked_audio) nax::play_ui_sound_async(nax::UiSoundKind::ToggleOff);
    handle_paint();
}

void SpouseWardrobeOverlay::apply_toggle_chip(int toggle_id) {
    bool audio = true;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!apply_hub_toggle_field(snap_.config, toggle_id)) {
            return;
        }
        audio = snap_.config.audio_feedback;
        WardrobeUiCommand cmd{};
        cmd.kind = WardrobeUiCommand::Kind::ToggleConfigField;
        cmd.field_id = toggle_id;
        if (pending_cmds_.size() < 64u) {
            pending_cmds_.push_back(std::move(cmd));
        }
    }
    if (audio) {
        nax::play_ui_sound_async(nax::UiSoundKind::ToggleOn);
    }
    handle_paint();
}

void SpouseWardrobeOverlay::apply_stepper(int stepper_id, int delta) {
    bool audio = true;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!apply_hub_step_field(snap_.config, stepper_id, delta)) {
            return;
        }
        audio = snap_.config.audio_feedback;
        WardrobeUiCommand cmd{};
        cmd.kind = WardrobeUiCommand::Kind::StepConfigField;
        cmd.field_id = stepper_id;
        cmd.step_delta = (delta > 0) ? 1 : -1;
        if (pending_cmds_.size() < 64u) {
            pending_cmds_.push_back(std::move(cmd));
        }
    }
    if (audio) {
        nax::play_ui_sound_async(nax::UiSoundKind::ActionSweep);
    }
    handle_paint();
}

std::vector<int> SpouseWardrobeOverlay::build_filtered_indices(const std::vector<WardrobeUiItem>& items) const {
    std::vector<int> out;
    out.reserve(items.size());
    if (search_query_.empty()) {
        for (size_t i = 0; i < items.size(); ++i) {
            out.push_back(static_cast<int>(i));
        }
        return out;
    }
    auto to_low = [](std::string_view sv) {
        std::string r(sv.size(), '\0');
        for (size_t i = 0; i < sv.size(); ++i) {
            r[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(sv[i])));
        }
        return r;
    };
    const std::string needle = to_low(search_query_);
    for (size_t i = 0; i < items.size(); ++i) {
        if (to_low(items[i].label).find(needle) != std::string::npos ||
            to_low(items[i].name).find(needle) != std::string::npos) {
            out.push_back(static_cast<int>(i));
        }
    }
    return out;
}

void SpouseWardrobeOverlay::handle_char(wchar_t ch) {
    if (!search_focused_ || static_cast<HubTab>(active_tab_.load(std::memory_order_acquire)) != HubTab::Wardrobe) {
        return;
    }
    if (ch >= 0x20 && ch <= 0x7E && search_query_.size() < 40u) {
        search_query_.push_back(static_cast<char>(ch));
        scroll_offset_ = 0;
        handle_paint();
    }
}

void SpouseWardrobeOverlay::handle_keydown(unsigned int vk) {
    if (!search_focused_ || static_cast<HubTab>(active_tab_.load(std::memory_order_acquire)) != HubTab::Wardrobe) {
        return;
    }
    if (vk == VK_BACK) {
        if (!search_query_.empty()) {
            search_query_.pop_back();
            scroll_offset_ = 0;
            handle_paint();
        }
    } else if (vk == VK_RETURN) {
        search_focused_ = false;
        handle_paint();
    }
}

void SpouseWardrobeOverlay::handle_mouse_move(int /*x*/, int y) {
    if (!dragging_scroll_) return;
    const int max_scroll = std::max(0, last_filtered_count_ - kVisibleRows);
    const int travel = std::max(1, (scroll_track_bot_ - scroll_track_top_) - scroll_thumb_h_);
    const int rel = std::clamp(y - scroll_track_top_ - scroll_drag_offset_, 0, travel);
    const int next_off = (max_scroll > 0) ? static_cast<int>((static_cast<int64_t>(rel) * max_scroll + travel / 2) / travel) : 0;
    if (next_off != scroll_offset_) {
        scroll_offset_ = std::clamp(next_off, 0, max_scroll);
        handle_paint();
    }
}

void SpouseWardrobeOverlay::handle_lbutton_up() {
    if (dragging_scroll_) {
        dragging_scroll_ = false;
        ReleaseCapture();
        handle_paint();
    }
}

void SpouseWardrobeOverlay::handle_mouse_wheel(int delta) {
    if (static_cast<HubTab>(active_tab_.load(std::memory_order_acquire)) != HubTab::Wardrobe) {
        return;
    }
    WardrobeUiSnapshot snap{};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        snap = snap_;
    }
    const size_t sidx = static_cast<size_t>(selected_slot_);
    const auto filtered = build_filtered_indices(snap.items_by_slot[sidx]);
    const int total = static_cast<int>(filtered.size());
    const int max_scroll = std::max(0, total - kVisibleRows);
    const int step = (delta > 0) ? -3 : 3;
    scroll_offset_ = std::clamp(scroll_offset_ + step, 0, max_scroll);
    handle_paint();
}

void SpouseWardrobeOverlay::handle_lbutton_down(int x, int y) {
    bool hit_search = false;
    for (const auto& hr : hit_rects_) {
        if (x < hr.left || x > hr.right || y < hr.top || y > hr.bottom) {
            continue;
        }
        if (hr.kind == HitRect::Kind::SearchBox) {
            hit_search = true;
        }
        // Clicking any other control cancels active hotkey capture cleanly.
        if (hr.kind != HitRect::Kind::HotkeyRow && capture_hotkey_slot_.load(std::memory_order_acquire) >= 0) {
            capture_hotkey_slot_.store(-1, std::memory_order_release);
        }
        if (!hit_search && search_focused_) {
            search_focused_ = false;
        }

        switch (hr.kind) {
            case HitRect::Kind::CloseBtn:
                set_visible(false);
                return;
            case HitRect::Kind::NavTab:
                if (hr.index >= 0 && hr.index <= 2) {
                    active_tab_.store(hr.index, std::memory_order_release);
                    handle_paint();
                }
                return;
            case HitRect::Kind::SlotTab:
                if (hr.index >= 0 && hr.index < static_cast<int>(kWardrobeSlotCount)) {
                    selected_slot_ = static_cast<WardrobeSlot>(hr.index);
                    scroll_offset_ = 0;
                    handle_paint();
                }
                return;
            case HitRect::Kind::SearchBox:
                search_focused_ = true;
                handle_paint();
                return;
            case HitRect::Kind::SearchClear:
                search_query_.clear();
                search_focused_ = false;
                scroll_offset_ = 0;
                handle_paint();
                return;
            case HitRect::Kind::ScrollThumb: {
                dragging_scroll_ = true;
                scroll_drag_offset_ = y - hr.top;
                if (HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire))) {
                    SetCapture(h);
                }
                handle_paint();
                return;
            }
            case HitRect::Kind::ScrollTrack: {
                const int max_scroll = std::max(0, last_filtered_count_ - kVisibleRows);
                const int travel = std::max(1, (scroll_track_bot_ - scroll_track_top_) - scroll_thumb_h_);
                const int rel = std::clamp(y - scroll_track_top_ - scroll_thumb_h_ / 2, 0, travel);
                scroll_offset_ = (max_scroll > 0)
                    ? std::clamp(static_cast<int>((static_cast<int64_t>(rel) * max_scroll + travel / 2) / travel), 0, max_scroll)
                    : 0;
                handle_paint();
                return;
            }
            case HitRect::Kind::BtnPrev:
                step_slot_item(-1);
                return;
            case HitRect::Kind::BtnNext:
                step_slot_item(+1);
                return;
            case HitRect::Kind::BtnRandom:
                pick_random_slot_item();
                return;
            case HitRect::Kind::BtnHide: {
                bool audio = false;
                bool allowed = false;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    audio = snap_.config.audio_feedback;
                    allowed = can_edit_wardrobe_locked(snap_);
                    if (allowed) {
                        snap_.active_preset.slots[static_cast<size_t>(selected_slot_)] =
                            WardrobeSlotChoice{WardrobeSlotMode::Hidden, {}};
                        WardrobeUiCommand cmd{};
                        cmd.kind = WardrobeUiCommand::Kind::HideSlot;
                        cmd.slot = selected_slot_;
                        if (pending_cmds_.size() < 64u) {
                            pending_cmds_.push_back(std::move(cmd));
                        }
                    }
                }
                if (!allowed && audio) nax::play_ui_sound_async(nax::UiSoundKind::ToggleOff);
                handle_paint();
                return;
            }
            case HitRect::Kind::BtnResetSlot: {
                bool audio = false;
                bool allowed = false;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    audio = snap_.config.audio_feedback;
                    allowed = can_edit_wardrobe_locked(snap_);
                    if (allowed) {
                        snap_.active_preset.slots[static_cast<size_t>(selected_slot_)] = WardrobeSlotChoice{};
                        WardrobeUiCommand cmd{};
                        cmd.kind = WardrobeUiCommand::Kind::ResetSlot;
                        cmd.slot = selected_slot_;
                        if (pending_cmds_.size() < 64u) {
                            pending_cmds_.push_back(std::move(cmd));
                        }
                    }
                }
                if (!allowed && audio) nax::play_ui_sound_async(nax::UiSoundKind::ToggleOff);
                handle_paint();
                return;
            }
            case HitRect::Kind::BtnResetAll: {
                bool audio = false;
                bool allowed = false;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    audio = snap_.config.audio_feedback;
                    allowed = can_edit_wardrobe_locked(snap_);
                    if (allowed) {
                        snap_.active_preset.reset_all();
                        WardrobeUiCommand cmd{};
                        cmd.kind = WardrobeUiCommand::Kind::ResetAll;
                        if (pending_cmds_.size() < 64u) {
                            pending_cmds_.push_back(std::move(cmd));
                        }
                    }
                }
                if (!allowed && audio) nax::play_ui_sound_async(nax::UiSoundKind::ToggleOff);
                handle_paint();
                return;
            }
            case HitRect::Kind::ScrollUp:
                handle_mouse_wheel(+120);
                return;
            case HitRect::Kind::ScrollDown:
                handle_mouse_wheel(-120);
                return;
            case HitRect::Kind::PartRow: {
                bool audio = false;
                bool allowed = false;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    audio = snap_.config.audio_feedback;
                    const size_t sidx = static_cast<size_t>(selected_slot_);
                    allowed = can_edit_wardrobe_locked(snap_) && hr.index >= 0 &&
                        static_cast<size_t>(hr.index) < snap_.items_by_slot[sidx].size();
                    if (allowed) {
                        const std::string& chosen = snap_.items_by_slot[sidx][static_cast<size_t>(hr.index)].name;
                        snap_.active_preset.slots[sidx] = WardrobeSlotChoice{WardrobeSlotMode::Custom, chosen};
                        WardrobeUiCommand cmd{};
                        cmd.kind = WardrobeUiCommand::Kind::SelectPart;
                        cmd.slot = selected_slot_;
                        cmd.part_name = chosen;
                        if (pending_cmds_.size() < 64u) {
                            pending_cmds_.push_back(std::move(cmd));
                        }
                    }
                }
                if (!allowed && audio) nax::play_ui_sound_async(nax::UiSoundKind::ToggleOff);
                handle_paint();
                return;
            }
            case HitRect::Kind::ActionBtn: {
                if (hr.index >= 0 && hr.index <= static_cast<int>(HubActionId::DumpStatus)) {
                    std::lock_guard<std::mutex> lock(mutex_);
                    WardrobeUiCommand cmd{};
                    cmd.kind = WardrobeUiCommand::Kind::TriggerAction;
                    cmd.action = static_cast<HubActionId>(hr.index);
                    if (pending_cmds_.size() < 64u) {
                        pending_cmds_.push_back(std::move(cmd));
                    }
                }
                handle_paint();
                return;
            }
            case HitRect::Kind::ToggleChip:
                apply_toggle_chip(hr.index);
                return;
            case HitRect::Kind::StepperMinus:
                apply_stepper(hr.index, -1);
                return;
            case HitRect::Kind::StepperPlus:
                apply_stepper(hr.index, +1);
                return;
            case HitRect::Kind::HotkeyRow:
                if (hr.index >= 0 && hr.index < kHubHotkeySlotCount) {
                    const int cur = capture_hotkey_slot_.load(std::memory_order_acquire);
                    capture_hotkey_slot_.store((cur == hr.index) ? -1 : hr.index, std::memory_order_release);
                    live_capture_mods_.store(0u, std::memory_order_release);
                    handle_paint();
                }
                return;
            case HitRect::Kind::HotkeyClear: {
                if (hr.index >= 0 && hr.index < kHubHotkeySlotCount) {
                    std::lock_guard<std::mutex> lock(mutex_);
                    assign_hub_hotkey_slot(snap_.config, hr.index, 0u);
                    WardrobeUiCommand cmd{};
                    cmd.kind = WardrobeUiCommand::Kind::ClearHotkeySlot;
                    cmd.field_id = hr.index;
                    if (pending_cmds_.size() < 64u) {
                        pending_cmds_.push_back(std::move(cmd));
                    }
                }
                handle_paint();
                return;
            }
        }
    }
    if (search_focused_) {
        search_focused_ = false;
        handle_paint();
    }
}

void SpouseWardrobeOverlay::on_wm_paint() {
    if (visible_.load(std::memory_order_acquire)) {
        handle_paint();
    }
}

void SpouseWardrobeOverlay::paint_wardrobe_tab(void* hdc_ptr, const WardrobeUiSnapshot& snap, int body_top, int body_bot) {
    HDC mem = reinterpret_cast<HDC>(hdc_ptr);
    HFONT f_bold = reinterpret_cast<HFONT>(font_bold_);
    HFONT f_norm = reinterpret_cast<HFONT>(font_norm_);
    HFONT f_small = reinterpret_cast<HFONT>(font_small_);

    auto push_hit = [&](const RECT& rc, HitRect::Kind kind, int idx = 0) {
        hit_rects_.push_back(HitRect{rc.left, rc.top, rc.right, rc.bottom, kind, idx});
    };

    // Left sidebar: show only populated outfit slots (or slots with an active override) with real DDS category icons.
    RECT side_rc{kPad, body_top, kPad + kSidebarW, body_bot};
    draw_round_box(mem, side_rc, kColPanel, kColBorder, 6);

    std::vector<size_t> visible_slots;
    visible_slots.reserve(kWardrobeSlotCount);
    for (size_t i = 0; i < kWardrobeSlotCount; ++i) {
        if (!snap.items_by_slot[i].empty() || snap.active_preset.slots[i].mode != WardrobeSlotMode::Vanilla) {
            visible_slots.push_back(i);
        }
    }
    if (visible_slots.empty()) {
        for (size_t i = 0; i < kWardrobeSlotCount; ++i) {
            visible_slots.push_back(i);
        }
    } else {
        const size_t cur_sidx = static_cast<size_t>(selected_slot_);
        if (std::find(visible_slots.begin(), visible_slots.end(), cur_sidx) == visible_slots.end()) {
            selected_slot_ = static_cast<WardrobeSlot>(visible_slots.front());
            scroll_offset_ = 0;
        }
    }

    const int tab_h = std::min(40, (body_bot - body_top - 12) / std::max(1, static_cast<int>(visible_slots.size())));
    for (size_t vi = 0; vi < visible_slots.size(); ++vi) {
        const size_t i = visible_slots[vi];
        const auto s = static_cast<WardrobeSlot>(i);
        const bool sel = (s == selected_slot_);
        const auto mode = snap.active_preset.slots[i].mode;
        const size_t cnt = snap.items_by_slot[i].size();

        RECT tr{side_rc.left + 6, body_top + 6 + static_cast<int>(vi) * tab_h,
                side_rc.right - 6, body_top + 6 + static_cast<int>(vi + 1) * tab_h - 4};
        draw_round_box(mem, tr, sel ? kColRowActive : kColCard, sel ? kColAccent : kColBorder, 4);

        const int icon_sz = std::min(22, std::max(16, static_cast<int>(tr.bottom - tr.top) - 6));
        const int icon_y = (tr.top + tr.bottom - icon_sz) / 2;
        std::string cat_key;
        HBITMAP cat_bmp = nullptr;
        if (icon_archive_.resolve_slot_category_icon(s, cat_key)) {
            cat_bmp = reinterpret_cast<HBITMAP>(get_or_load_icon_bmp(cat_key, icon_sz));
        }
        if (cat_bmp) {
            draw_icon_bmp(mem, cat_bmp, tr.left + 6, icon_y, icon_sz);
        }

        if (mode != WardrobeSlotMode::Vanilla) {
            RECT dot{tr.left + 4, tr.top + 4, tr.left + 10, tr.top + 10};
            fill_rect_solid(mem, dot, (mode == WardrobeSlotMode::Custom) ? kColGreen : kColGold);
        }

        const int text_left = cat_bmp ? (tr.left + 10 + icon_sz) : (tr.left + 14);
        const std::wstring sname = utf8_to_wide(wardrobe_slot_display_name(s));
        draw_text_line(mem, sel ? f_bold : f_norm, RECT{text_left, tr.top, tr.right - 36, tr.bottom},
            sname, sel ? kColText : kColMuted);

        wchar_t cnt_buf[16]{};
        swprintf_s(cnt_buf, L"%zu", cnt);
        draw_text_line(mem, f_small, RECT{tr.right - 36, tr.top, tr.right - 6, tr.bottom},
            cnt_buf, kColMuted, DT_RIGHT);

        push_hit(tr, HitRect::Kind::SlotTab, static_cast<int>(i));
    }

    // Right pane: active slot card + toolbar + scrollable outfit list with real DDS icons.
    const int rx = side_rc.right + kPad;
    const int rw = kWinW - rx - kPad;
    const size_t sidx = static_cast<size_t>(selected_slot_);
    const auto& slot_items = snap.items_by_slot[sidx];
    const auto& active_choice = snap.active_preset.slots[sidx];

    RECT info_rc{rx, body_top, rx + rw, body_top + 56};
    draw_round_box(mem, info_rc, kColPanel, kColBorder, 6);

    const int hero_icon_sz = 40;
    RECT hero_box{info_rc.left + 8, info_rc.top + 8, info_rc.left + 8 + hero_icon_sz, info_rc.top + 8 + hero_icon_sz};
    draw_round_box(mem, hero_box, RGB(16, 18, 24), kColBorder, 5);
    {
        std::string hero_key;
        bool hero_exact = false;
        const std::string& ref_part = (active_choice.mode == WardrobeSlotMode::Custom && !active_choice.part_name.empty())
            ? active_choice.part_name
            : snap.live_attached_part[sidx];
        if (!ref_part.empty()) {
            icon_archive_.resolve_icon_for_part(ref_part, selected_slot_, hero_key, hero_exact);
        } else {
            icon_archive_.resolve_slot_category_icon(selected_slot_, hero_key);
        }
        if (HBITMAP hbmp = reinterpret_cast<HBITMAP>(get_or_load_icon_bmp(hero_key, hero_icon_sz - 4))) {
            draw_icon_bmp(mem, hbmp, hero_box.left + 2, hero_box.top + 2, hero_icon_sz - 4);
        }
    }

    const int info_text_x = hero_box.right + 10;
    std::wstring slot_hdr = utf8_to_wide(wardrobe_slot_display_name(selected_slot_)) + L"  -  ";
    COLORREF mode_col = kColMuted;
    if (!snap.config.enabled) {
        slot_hdr += L"Mod Disabled (enable in Companion tab)";
        mode_col = kColAccent;
    } else if (!snap.config.enable_spouse_wardrobe) {
        slot_hdr += L"Wardrobe Disabled (enable in Companion tab)";
        mode_col = kColAccent;
    } else if (active_choice.mode == WardrobeSlotMode::Custom) {
        slot_hdr += utf8_to_wide(format_part_prefab_label(active_choice.part_name, selected_slot_));
        mode_col = kColGreen;
    } else if (active_choice.mode == WardrobeSlotMode::Hidden) {
        slot_hdr += L"Hidden (Slot Removed)";
        mode_col = kColGold;
    } else {
        slot_hdr += L"Vanilla Default";
    }
    const bool can_edit = can_edit_wardrobe_locked(snap);
    const int info_right_pad = (!snap.has_live_spouse && snap.config.enabled) ? 136 : 12;
    draw_text_line(mem, f_bold, RECT{info_text_x, info_rc.top + 6, info_rc.right - info_right_pad, info_rc.top + 28},
        slot_hdr, mode_col);

    const std::string& live_mesh = snap.live_attached_part[sidx];
    const std::wstring live_txt = live_mesh.empty()
        ? (snap.has_live_spouse ? L"Currently wearing: Default outfit" : L"Approach or summon your married spouse to preview outfits live")
        : (L"Currently wearing: " + utf8_to_wide(format_part_prefab_label(live_mesh, selected_slot_)));
    draw_text_line(mem, f_small, RECT{info_text_x, info_rc.top + 29, info_rc.right - info_right_pad, info_rc.bottom - 5},
        live_txt, kColMuted);

    if (!snap.has_live_spouse && snap.config.enabled) {
        RECT sum_rc{info_rc.right - 126, info_rc.top + 13, info_rc.right - 10, info_rc.bottom - 13};
        draw_round_box(mem, sum_rc, kColBtnAccent, kColAccent, 5);
        draw_text_line(mem, f_bold, sum_rc, L"Summon Spouse", kColText, DT_CENTER);
        push_hit(sum_rc, HitRect::Kind::ActionBtn, static_cast<int>(HubActionId::SummonSpouse));
    }

    // Toolbar buttons (visibly dimmed when no married spouse is nearby or wardrobe is disabled).
    const int tb_y = info_rc.bottom + 8;
    const int tb_h = 28;
    const int gap = 6;
    const int btn_w = (rw - 5 * gap) / 6;
    struct TbBtn {
        const wchar_t* text;
        HitRect::Kind kind;
        COLORREF fill;
        COLORREF border;
    };
    const TbBtn btns[6] = {
        {L"< Prev", HitRect::Kind::BtnPrev, kColBtn, kColBorder},
        {L"Next >", HitRect::Kind::BtnNext, kColBtn, kColBorder},
        {L"Random", HitRect::Kind::BtnRandom, kColBtn, kColGold},
        {L"Hide Slot", HitRect::Kind::BtnHide, RGB(52, 42, 26), kColGold},
        {L"Reset Slot", HitRect::Kind::BtnResetSlot, kColBtn, kColBorder},
        {L"Reset All", HitRect::Kind::BtnResetAll, kColBtnAccent, kColAccent},
    };
    constexpr COLORREF kColDisabledFill = RGB(26, 29, 38);
    constexpr COLORREF kColDisabledBorder = RGB(42, 46, 58);
    constexpr COLORREF kColDisabledText = RGB(95, 102, 118);
    for (int i = 0; i < 6; ++i) {
        RECT br{rx + i * (btn_w + gap), tb_y, rx + i * (btn_w + gap) + btn_w, tb_y + tb_h};
        draw_round_box(mem, br,
            can_edit ? btns[i].fill : kColDisabledFill,
            can_edit ? btns[i].border : kColDisabledBorder, 5);
        draw_text_line(mem, f_bold, br, btns[i].text, can_edit ? kColText : kColDisabledText, DT_CENTER);
        push_hit(br, btns[i].kind);
    }

    // Live Search bar right above the list.
    const auto filtered = build_filtered_indices(slot_items);
    last_filtered_count_ = static_cast<int>(filtered.size());

    const int search_y = tb_y + tb_h + 7;
    const int search_h = 26;
    RECT search_rc{rx, search_y, rx + rw, search_y + search_h};
    draw_round_box(mem, search_rc, RGB(16, 18, 24), search_focused_ ? kColAccent : kColBorder, 5);
    const int clear_w = search_query_.empty() ? 0 : 24;
    RECT search_text_rc{search_rc.left + 10, search_rc.top, search_rc.right - 96 - clear_w, search_rc.bottom};
    if (search_query_.empty() && !search_focused_) {
        draw_text_line(mem, f_small, search_text_rc, L"Search outfits... (click and type, e.g. Demeniss, Southern, #12)", kColMuted);
    } else {
        std::wstring q = utf8_to_wide(search_query_);
        if (search_focused_) q += L"|";
        draw_text_line(mem, f_norm, search_text_rc, q, kColText);
    }
    wchar_t match_buf[32]{};
    swprintf_s(match_buf, L"%zu / %zu", filtered.size(), slot_items.size());
    draw_text_line(mem, f_small, RECT{search_rc.right - 92 - clear_w, search_rc.top, search_rc.right - 8 - clear_w, search_rc.bottom},
        match_buf, kColMuted, DT_RIGHT);
    if (!search_query_.empty()) {
        RECT clr_rc{search_rc.right - 24, search_rc.top + 3, search_rc.right - 4, search_rc.bottom - 3};
        draw_round_box(mem, clr_rc, kColBtn, kColBorder, 4);
        draw_text_line(mem, f_bold, clr_rc, L"x", kColText, DT_CENTER);
        push_hit(clr_rc, HitRect::Kind::SearchClear);
    }
    push_hit(RECT{search_rc.left, search_rc.top, search_rc.right - clear_w, search_rc.bottom}, HitRect::Kind::SearchBox);

    // Scrollable list container with real draggable scrollbar track & proportional thumb.
    const int list_top = search_rc.bottom + 6;
    RECT list_rc{rx, list_top, rx + rw, body_bot};
    draw_round_box(mem, list_rc, kColPanel, kColBorder, 6);

    const int max_scroll = std::max(0, static_cast<int>(filtered.size()) - kVisibleRows);
    scroll_offset_ = std::clamp(scroll_offset_, 0, max_scroll);

    const int scroll_col_w = 22;
    const int sb_left = list_rc.right - scroll_col_w - 5;
    const int sb_right = list_rc.right - 5;
    RECT up_rc{sb_left, list_rc.top + 6, sb_right, list_rc.top + 26};
    RECT dn_rc{sb_left, list_rc.bottom - 26, sb_right, list_rc.bottom - 6};
    draw_round_box(mem, up_rc, kColBtn, kColBorder, 4);
    draw_text_line(mem, f_bold, up_rc, L"^", kColText, DT_CENTER);
    push_hit(up_rc, HitRect::Kind::ScrollUp);
    draw_round_box(mem, dn_rc, kColBtn, kColBorder, 4);
    draw_text_line(mem, f_bold, dn_rc, L"v", kColText, DT_CENTER);
    push_hit(dn_rc, HitRect::Kind::ScrollDown);

    scroll_track_top_ = up_rc.bottom + 4;
    scroll_track_bot_ = dn_rc.top - 4;
    RECT track_rc{sb_left + 3, scroll_track_top_, sb_right - 3, scroll_track_bot_};
    draw_round_box(mem, track_rc, RGB(15, 17, 23), kColBorder, 4);
    const int track_h = std::max(1, scroll_track_bot_ - scroll_track_top_);
    if (max_scroll > 0) {
        scroll_thumb_h_ = std::clamp(
            static_cast<int>((static_cast<int64_t>(track_h) * kVisibleRows) / static_cast<int64_t>(filtered.size())),
            24, track_h);
        const int travel = std::max(0, track_h - scroll_thumb_h_);
        const int thumb_top = scroll_track_top_ + (travel > 0
            ? static_cast<int>((static_cast<int64_t>(scroll_offset_) * travel) / max_scroll)
            : 0);
        RECT thumb_rc{sb_left + 2, thumb_top, sb_right - 2, thumb_top + scroll_thumb_h_};
        draw_round_box(mem, thumb_rc,
            dragging_scroll_ ? kColAccent : RGB(78, 86, 108),
            dragging_scroll_ ? kColAccent : RGB(104, 114, 140), 4);
        push_hit(thumb_rc, HitRect::Kind::ScrollThumb);
        push_hit(track_rc, HitRect::Kind::ScrollTrack);
    } else {
        scroll_thumb_h_ = track_h;
    }

    if (filtered.empty()) {
        draw_text_line(mem, f_norm, RECT{list_rc.left + 16, list_rc.top + 24, list_rc.right - 36, list_rc.top + 56},
            search_query_.empty()
                ? L"No outfits loaded yet for this slot."
                : L"No outfits match your search filter.",
            kColMuted);
    } else {
        const int row_left = list_rc.left + 8;
        const int row_right = sb_left - 6;
        const int inner_top = list_rc.top + 6;
        for (int r = 0; r < kVisibleRows; ++r) {
            const int fidx = scroll_offset_ + r;
            if (fidx >= static_cast<int>(filtered.size())) break;
            const int idx = filtered[static_cast<size_t>(fidx)];
            const auto& item = slot_items[static_cast<size_t>(idx)];
            const bool is_selected = (active_choice.mode == WardrobeSlotMode::Custom && active_choice.part_name == item.name);
            RECT rr{row_left, inner_top + r * kRowH, row_right, inner_top + (r + 1) * kRowH - 3};
            if (rr.bottom > list_rc.bottom - 4) break;
            draw_round_box(mem, rr, is_selected ? kColRowActive : kColCard,
                is_selected ? kColGreen : kColBorder, 4);

            const int row_icon_sz = 26;
            RECT ibox{rr.left + 5, (rr.top + rr.bottom - row_icon_sz) / 2,
                      rr.left + 5 + row_icon_sz, (rr.top + rr.bottom + row_icon_sz) / 2};
            draw_round_box(mem, ibox, RGB(16, 18, 24), is_selected ? kColGreen : kColBorder, 4);
            std::string row_icon_key;
            bool is_exact_icon = false;
            if (icon_archive_.resolve_icon_for_part(item.name, selected_slot_, row_icon_key, is_exact_icon)) {
                if (HBITMAP rbmp = reinterpret_cast<HBITMAP>(get_or_load_icon_bmp(row_icon_key, row_icon_sz - 2))) {
                    draw_icon_bmp(mem, rbmp, ibox.left + 1, ibox.top + 1, row_icon_sz - 2);
                }
            }

            wchar_t idx_buf[24]{};
            swprintf_s(idx_buf, L"%d.", idx + 1);
            draw_text_line(mem, f_small, RECT{ibox.right + 8, rr.top, ibox.right + 44, rr.bottom}, idx_buf, kColMuted);
            draw_text_line(mem, is_selected ? f_bold : f_norm, RECT{ibox.right + 44, rr.top, rr.right - 10, rr.bottom},
                utf8_to_wide(item.label), can_edit ? kColText : kColMuted);
            push_hit(rr, HitRect::Kind::PartRow, idx);
        }
    }
}

void SpouseWardrobeOverlay::paint_companion_tab(void* hdc_ptr, const WardrobeUiSnapshot& snap, int body_top, int body_bot) {
    HDC mem = reinterpret_cast<HDC>(hdc_ptr);
    HFONT f_bold = reinterpret_cast<HFONT>(font_bold_);
    HFONT f_norm = reinterpret_cast<HFONT>(font_norm_);
    HFONT f_small = reinterpret_cast<HFONT>(font_small_);

    auto push_hit = [&](const RECT& rc, HitRect::Kind kind, int idx = 0) {
        hit_rects_.push_back(HitRect{rc.left, rc.top, rc.right, rc.bottom, kind, idx});
    };

    const int content_w = kWinW - 2 * kPad;
    int y = body_top;

    // 1. Live Spouse Quick Actions card.
    RECT act_card{kPad, y, kWinW - kPad, y + 66};
    draw_round_box(mem, act_card, kColPanel, kColBorder, 6);
    draw_text_line(mem, f_small, RECT{act_card.left + 12, act_card.top + 4, act_card.right - 12, act_card.top + 22},
        L"QUICK SPOUSE ACTIONS (ONE-CLICK, NO HOTKEY REQUIRED)", kColGold);

    const bool is_passive = (snap.config.spouse_combat_mode == SpouseCombatMode::Passive);
    struct ActBtn {
        std::wstring label;
        HubActionId id;
        COLORREF fill;
        COLORREF border;
    };
    const ActBtn actions[6] = {
        {L"Summon Spouse", HubActionId::SummonSpouse, kColBtnAccent, kColAccent},
        {snap.spouse_following ? L"Stop Follow" : L"Follow Me", HubActionId::ToggleFollow,
            snap.spouse_following ? kColToggleOn : kColBtn, snap.spouse_following ? kColGreen : kColBorder},
        {is_passive ? L"Mode: Passive" : L"Mode: Fight", HubActionId::ToggleCombatMode,
            is_passive ? RGB(52, 42, 26) : kColToggleOn, is_passive ? kColGold : kColGreen},
        {L"Ride / Dismount", HubActionId::ToggleRide, kColBtn, kColBorder},
        {L"Speak Banter", HubActionId::TriggerBanter, kColBtn, kColBorder},
        {L"Dump Log", HubActionId::DumpStatus, kColBtn, kColBorder},
    };
    const int gap = 8;
    const int aw = (content_w - 20 - 5 * gap) / 6;
    for (int i = 0; i < 6; ++i) {
        RECT br{act_card.left + 10 + i * (aw + gap), act_card.top + 26,
                act_card.left + 10 + i * (aw + gap) + aw, act_card.bottom - 10};
        draw_round_box(mem, br, actions[i].fill, actions[i].border, 5);
        draw_text_line(mem, f_bold, br, actions[i].label, kColText, DT_CENTER);
        push_hit(br, HitRect::Kind::ActionBtn, static_cast<int>(actions[i].id));
    }
    y = act_card.bottom + 10;

    // 2. Feature Toggles (2 columns x 11 rows = 22 live switches, auto-saved to NaxSpouseJobs.ini).
    const auto& c = snap.config;
    struct ToggleDef {
        int id;
        const wchar_t* label;
        bool on;
    };
    const ToggleDef toggles[22] = {
        {0, L"Master Enabled (All Features)", c.enabled},
        {1, L"Preserve All 4 Witch Stores", c.preserve_witches},
        {2, L"Preserve All 171 Job NPCs", c.preserve_all_job_npcs},
        {3, L"Live Married Guard & Server Mirror", c.live_dynamic_guard},
        {4, L"Spouse Romance (Hug & CheekKiss)", c.enable_romance_interactions},
        {5, L"Companion Follow Radial Orders", c.enable_companion_orders},
        {6, L"Auto-Follow on Summon Spouse", c.auto_follow_on_summon},
        {7, L"Timed Affection Buff (on Hug/Kiss)", c.enable_affection_buff},
        {8, L"Dynamic NPC Pronoun Fix (he/she)", c.fix_npc_pronouns},
        {9, L"Situational Spouse Banter", c.enable_banter},
        {10, L"Native Vanilla Recorded Voice Barks", c.enable_native_voice_barks},
        {11, L"Custom Subtitle Banter Bar", c.enable_custom_banter},
        {12, L"Spouse Combat Control", c.enable_spouse_combat},
        {13, L"Mirror Player Aggro in Fight Mode", c.sync_player_aggro_in_fight_mode},
        {20, L"Witch Elemental Combat Magic", c.enable_witch_combat_magic},
        {21, L"Witch Combat Player Blessing", c.witch_magic_blessing_player},
        {14, L"Auto-Equip Configured Weapon", c.auto_equip_weapon},
        {15, L"Ride Together (Horse & Wyvern)", c.enable_ride_together},
        {16, L"Auto-Ride When Mounting", c.auto_ride_with_player},
        {17, L"Enable Live Spouse Wardrobe", c.enable_spouse_wardrobe},
        {18, L"Auto-Apply Saved Outfit on Spawn", c.auto_apply_saved_outfit},
        {19, L"UI Audio Sound Feedback", c.audio_feedback},
    };

    const int col_gap = 10;
    const int col_w = (content_w - col_gap) / 2;
    const int row_h = 28;
    for (int i = 0; i < 22; ++i) {
        const int col = i % 2;
        const int row = i / 2;
        RECT r{kPad + col * (col_w + col_gap), y + row * row_h,
               kPad + col * (col_w + col_gap) + col_w, y + row * row_h + 24};
        draw_round_box(mem, r, toggles[i].on ? kColToggleOn : kColCard,
            toggles[i].on ? kColGreen : kColBorder, 5);
        RECT badge{r.left + 8, r.top + 6, r.left + 19, r.bottom - 6};
        draw_round_box(mem, badge, toggles[i].on ? kColGreen : kColBtn,
            toggles[i].on ? kColGreen : kColBorder, 3);
        draw_text_line(mem, f_norm, RECT{r.left + 26, r.top, r.right - 8, r.bottom},
            toggles[i].label, toggles[i].on ? kColText : kColMuted);
        push_hit(r, HitRect::Kind::ToggleChip, toggles[i].id);
    }
    y += 11 * row_h + 6;

    // 3. Compact timing steppers card at bottom of Companion tab.
    if (y + 38 <= body_bot) {
        RECT st_card{kPad, y, kWinW - kPad, body_bot};
        draw_round_box(mem, st_card, kColPanel, kColBorder, 6);
        struct StepDef {
            int id;
            const wchar_t* label;
            uint32_t value;
        };
        const StepDef steps[4] = {
            {0, L"Banter CD", c.banter_cooldown_seconds},
            {1, L"Idle Banter", c.idle_banter_interval_seconds},
            {2, L"Buff CD", c.affection_buff_cooldown_seconds},
            {3, L"Magic CD", c.witch_magic_cooldown_seconds},
        };
        const int sw = (content_w - 20 - 3 * 8) / 4;
        const int cy = (st_card.top + st_card.bottom) / 2;
        for (int i = 0; i < 4; ++i) {
            const int sx = st_card.left + 10 + i * (sw + 8);
            draw_text_line(mem, f_small, RECT{sx, cy - 11, sx + 72, cy + 11}, steps[i].label, kColMuted);
            RECT mrc{sx + 74, cy - 11, sx + 94, cy + 11};
            draw_round_box(mem, mrc, kColBtn, kColBorder, 4);
            draw_text_line(mem, f_bold, mrc, L"-", kColText, DT_CENTER);
            push_hit(mrc, HitRect::Kind::StepperMinus, steps[i].id);

            wchar_t vbuf[24]{};
            swprintf_s(vbuf, L"%us", steps[i].value);
            draw_text_line(mem, f_bold, RECT{sx + 96, cy - 11, sx + sw - 24, cy + 11}, vbuf, kColGold, DT_CENTER);

            RECT prc{sx + sw - 22, cy - 11, sx + sw - 2, cy + 11};
            draw_round_box(mem, prc, kColBtn, kColBorder, 4);
            draw_text_line(mem, f_bold, prc, L"+", kColText, DT_CENTER);
            push_hit(prc, HitRect::Kind::StepperPlus, steps[i].id);
        }
    }
}

void SpouseWardrobeOverlay::paint_hotkeys_tab(void* hdc_ptr, const WardrobeUiSnapshot& snap, int body_top, int body_bot) {
    HDC mem = reinterpret_cast<HDC>(hdc_ptr);
    HFONT f_bold = reinterpret_cast<HFONT>(font_bold_);
    HFONT f_small = reinterpret_cast<HFONT>(font_small_);

    auto push_hit = [&](const RECT& rc, HitRect::Kind kind, int idx = 0) {
        hit_rects_.push_back(HitRect{rc.left, rc.top, rc.right, rc.bottom, kind, idx});
    };

    RECT card{kPad, body_top, kWinW - kPad, body_bot};
    draw_round_box(mem, card, kColPanel, kColBorder, 6);

    draw_text_line(mem, f_small, RECT{card.left + 14, card.top + 8, card.right - 14, card.top + 26},
        L"CLICK ANY ROW TO REBIND LIVE (SUPPORTS CTRL/ALT/SHIFT CHORDS  |  ESC = CANCEL  |  BACKSPACE = CLEAR)",
        kColGold);

    struct HkRowDef {
        int slot;
        const wchar_t* title;
        const wchar_t* desc;
        bool required;
    };
    const HkRowDef rows[kHubHotkeySlotCount] = {
        {0, L"Open SpouseJobs Hub", L"Opens this 3-tab Dark-Mode UI (default Ctrl+F2)", true},
        {1, L"Open Wardrobe Directly", L"Optional shortcut directly to the Spouse Wardrobe tab", false},
        {2, L"Summon Spouse", L"Spawns your married spouse directly at your location", false},
        {3, L"Toggle Spouse Follow", L"Joins or leaves your native Party follow & combat assist", false},
        {4, L"Toggle Combat Mode", L"Switches live between Fight Together and Passive mode", false},
        {5, L"Toggle Ride Together", L"Mounts or dismounts your spouse on your Horse or Wyvern", false},
        {6, L"Trigger Spouse Banter", L"Plays an on-demand voiced bark and custom subtitle line", false},
        {7, L"Equip Spouse Weapon", L"Equips configured SpouseWeaponItemKey onto your spouse", false},
        {8, L"Toggle Mod Enabled", L"Master enable/disable switch for Nax-SpouseJobs", false},
        {9, L"Dump Spouse Diagnostics", L"Logs active spouse state and job tables to NaxSpouseJobs.log", false},
    };

    const int cap_slot = capture_hotkey_slot_.load(std::memory_order_acquire);
    const uint32_t live_mods = live_capture_mods_.load(std::memory_order_acquire);
    const int start_y = card.top + 32;
    const int rh = 40;

    for (int i = 0; i < kHubHotkeySlotCount; ++i) {
        const int ry = start_y + i * rh;
        if (ry + 34 > card.bottom - 6) break;
        const bool is_cap = (cap_slot == rows[i].slot);
        RECT row_rc{card.left + 12, ry, card.right - 82, ry + 34};
        draw_round_box(mem, row_rc, is_cap ? kColCapture : kColCard, is_cap ? kColGold : kColBorder, 5);

        draw_text_line(mem, f_bold, RECT{row_rc.left + 12, row_rc.top + 2, row_rc.left + 215, row_rc.top + 19},
            rows[i].title, kColText);
        draw_text_line(mem, f_small, RECT{row_rc.left + 12, row_rc.top + 17, row_rc.right - 170, row_rc.bottom - 2},
            rows[i].desc, kColMuted);

        const uint32_t hk = get_hotkey_by_slot(snap.config, rows[i].slot);
        std::wstring key_label;
        if (is_cap) {
            key_label = nax::hk::format_capture_prompt_w(live_mods);
        } else {
            key_label = utf8_to_wide(hotkey_name(hk));
        }

        RECT pill{row_rc.right - 160, row_rc.top + 5, row_rc.right - 8, row_rc.bottom - 5};
        draw_round_box(mem, pill, is_cap ? kColBtnAccent : kColBtn, is_cap ? kColGold : (hk != 0u ? kColGreen : kColBorder), 4);
        draw_text_line(mem, f_bold, pill, key_label, is_cap ? kColGold : (hk != 0u ? kColText : kColMuted), DT_CENTER);
        push_hit(row_rc, HitRect::Kind::HotkeyRow, rows[i].slot);

        RECT clr_rc{card.right - 74, ry + 3, card.right - 12, ry + 31};
        draw_round_box(mem, clr_rc, kColBtn, kColBorder, 4);
        draw_text_line(mem, f_small, clr_rc, rows[i].required ? L"Default" : L"Clear", kColMuted, DT_CENTER);
        push_hit(clr_rc, HitRect::Kind::HotkeyClear, rows[i].slot);
    }
}

void SpouseWardrobeOverlay::handle_paint() {
    HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
    if (!h || !IsWindow(h)) return;

    WardrobeUiSnapshot snap{};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        snap = snap_;
    }

    HDC screen_dc = GetDC(h);
    if (!screen_dc) return;
    HDC mem = CreateCompatibleDC(screen_dc);
    HBITMAP bmp = CreateCompatibleBitmap(screen_dc, kWinW, kWinH);
    HGDIOBJ old_bmp = SelectObject(mem, bmp);

    hit_rects_.clear();
    auto push_hit = [&](const RECT& rc, HitRect::Kind kind, int idx = 0) {
        hit_rects_.push_back(HitRect{rc.left, rc.top, rc.right, rc.bottom, kind, idx});
    };

    HFONT f_title = reinterpret_cast<HFONT>(font_title_);
    HFONT f_bold = reinterpret_cast<HFONT>(font_bold_);
    HFONT f_small = reinterpret_cast<HFONT>(font_small_);

    RECT full{0, 0, kWinW, kWinH};
    fill_rect_solid(mem, full, kColBg);
    draw_round_box(mem, full, kColBg, kColBorder, 8);

    // Header bar.
    RECT hdr{1, 1, kWinW - 1, kHeaderH};
    fill_rect_solid(mem, hdr, kColPanel);
    RECT acc_line{1, kHeaderH - 2, kWinW - 1, kHeaderH};
    fill_rect_solid(mem, acc_line, kColAccent);

    draw_text_line(mem, f_title, RECT{kPad + 4, 4, 330, kHeaderH - 4},
        L"Nax-SpouseJobs v1.7.0  |  Spouse Hub", kColText);

    std::wstring status_pill;
    COLORREF status_col = kColMuted;
    if (!snap.config.enabled) {
        status_pill = L"Plugin Paused (Enabled=0)";
        status_col = kColAccent;
    } else if (!snap.has_live_spouse) {
        status_pill = L"No Spouse Nearby - Open Tab 2 to Summon";
        status_col = kColGold;
    } else {
        const wchar_t* gtxt = (snap.spouse_gender == NpcGender::Male) ? L"Male" : L"Female";
        status_pill = utf8_to_wide(snap.spouse_name) + L"  (" + gtxt + L")";
        status_col = kColGreen;
    }
    draw_text_line(mem, f_bold, RECT{335, 4, kWinW - 44, kHeaderH - 4}, status_pill, status_col, DT_RIGHT);

    RECT close_rc{kWinW - 36, 9, kWinW - 10, 35};
    draw_round_box(mem, close_rc, kColBtn, kColBorder, 5);
    draw_text_line(mem, f_bold, close_rc, L"X", kColText, DT_CENTER);
    push_hit(close_rc, HitRect::Kind::CloseBtn);

    // Top Navigation Tabs (Wardrobe | Companion & Features | Hotkeys).
    const int cur_tab = active_tab_.load(std::memory_order_acquire);
    const wchar_t* tab_labels[3] = {
        L"1. Spouse Wardrobe (Outfits)",
        L"2. Companion & Features",
        L"3. Hotkeys (Click to Rebind)",
    };
    const int tab_top = kHeaderH + 8;
    const int tab_bot = tab_top + kTabBarH - 6;
    const int tgap = 8;
    const int tw = (kWinW - 2 * kPad - 2 * tgap) / 3;
    for (int i = 0; i < 3; ++i) {
        RECT tr{kPad + i * (tw + tgap), tab_top, kPad + i * (tw + tgap) + tw, tab_bot};
        const bool sel = (cur_tab == i);
        draw_round_box(mem, tr, sel ? kColRowActive : kColPanel, sel ? kColAccent : kColBorder, 5);
        draw_text_line(mem, sel ? f_bold : f_small, tr, tab_labels[i], sel ? kColText : kColMuted, DT_CENTER);
        push_hit(tr, HitRect::Kind::NavTab, i);
    }

    const int body_top = tab_bot + 8;
    const int body_bot = kWinH - 32;

    if (cur_tab == static_cast<int>(HubTab::Wardrobe)) {
        paint_wardrobe_tab(mem, snap, body_top, body_bot);
    } else if (cur_tab == static_cast<int>(HubTab::Companion)) {
        paint_companion_tab(mem, snap, body_top, body_bot);
    } else {
        paint_hotkeys_tab(mem, snap, body_top, body_bot);
    }

    // Footer bar.
    const std::wstring menu_hk = utf8_to_wide(hotkey_name(snap.config.hotkey_menu));
    wchar_t foot_buf[256]{};
    swprintf_s(foot_buf,
        L"Menu: %ls  |  ESC to close  |  Changes auto-save to NaxSpouseJobs.ini & NaxSpouseOutfits.ini  |  %zu parts loaded",
        menu_hk.c_str(),
        snap.total_catalog_parts);
    draw_text_line(mem, f_small, RECT{kPad + 4, body_bot + 6, kWinW - kPad - 4, kWinH - 6}, foot_buf, kColMuted);

    BitBlt(screen_dc, 0, 0, kWinW, kWinH, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(h, screen_dc);
}

} // namespace nax::sj
