#include "sj_wardrobe_overlay.h"

#include "../common/ui_sound.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cwchar>

namespace nax::sj {

namespace {

constexpr wchar_t kWardrobeWndClass[] = L"NaxSpouseWardrobeOverlayWnd";
constexpr int kWinW = 740;
constexpr int kWinH = 560;
constexpr int kHeaderH = 44;
constexpr int kPad = 12;
constexpr int kSidebarW = 186;
constexpr int kVisibleRows = 12;
constexpr int kRowH = 29;

constexpr UINT kMsgSetVisible = WM_APP + 0x51;
constexpr UINT kMsgRepaint = WM_APP + 0x52;
constexpr UINT_PTR kTimerGuardId = 91;

// Dark-mode palette consistent with Nax-AutoLoot, Nax-QuestHelper, and Nax-HDRFix.
constexpr COLORREF kColBg = RGB(18, 20, 26);
constexpr COLORREF kColPanel = RGB(24, 27, 35);
constexpr COLORREF kColCard = RGB(31, 35, 45);
constexpr COLORREF kColRowHover = RGB(38, 43, 56);
constexpr COLORREF kColRowActive = RGB(58, 32, 36);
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

LRESULT CALLBACK wardrobe_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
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
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_NCHITTEST: {
            POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
            ScreenToClient(hwnd, &pt);
            // Allow dragging via the title bar, except on the top-right close button.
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

void SpouseWardrobeOverlay::set_visible(bool visible) {
    if (visible_.exchange(visible, std::memory_order_acq_rel) == visible) {
        return;
    }
    HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
    if (h && IsWindow(h)) {
        PostMessageW(h, kMsgSetVisible, visible ? 1 : 0, 0);
    }
}

void SpouseWardrobeOverlay::update_snapshot(const WardrobeUiSnapshot& snap) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        snap_ = snap;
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

void SpouseWardrobeOverlay::push_command(WardrobeUiCommand cmd) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (pending_cmds_.size() < 64u) {
        pending_cmds_.push_back(std::move(cmd));
    }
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
        const int gx = std::clamp(static_cast<int>(grc.right) - kWinW - 36, min_x, max_x);
        const int gy = std::clamp(
            static_cast<int>(grc.top) + (static_cast<int>(grc.bottom - grc.top) - kWinH) / 2,
            min_y,
            max_y);
        SetWindowPos(h, HWND_TOPMOST, gx, gy, kWinW, kWinH,
            SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    } else {
        const int sw = GetSystemMetrics(SM_CXSCREEN);
        const int sh = GetSystemMetrics(SM_CYSCREEN);
        SetWindowPos(h, HWND_TOPMOST, std::max(16, sw - kWinW - 48), std::max(16, (sh - kWinH) / 2),
            kWinW, kWinH, SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
}

void SpouseWardrobeOverlay::run_ui_loop() {
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wardrobe_wnd_proc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWardrobeWndClass;
    RegisterClassExW(&wc);

    HWND h = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kWardrobeWndClass,
        L"Nax-SpouseJobs Wardrobe",
        WS_POPUP,
        100, 100, kWinW, kWinH,
        nullptr, nullptr, hinst, this);
    if (!h) {
        return;
    }
    hwnd_.store(h, std::memory_order_release);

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
                    position_window();
                    ShowWindow(h, SW_SHOWNOACTIVATE);
                    handle_paint();
                } else {
                    ShowWindow(h, SW_HIDE);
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
            if (msg.message == WM_MOUSEWHEEL) {
                const int delta = GET_WHEEL_DELTA_WPARAM(msg.wParam);
                handle_mouse_wheel(delta);
                continue;
            }
            if (msg.message == WM_TIMER && msg.wParam == kTimerGuardId) {
                if (visible_.load(std::memory_order_acquire)) {
                    if (!is_process_foreground()) {
                        if (IsWindowVisible(h)) ShowWindow(h, SW_HIDE);
                    } else {
                        if (!IsWindowVisible(h)) {
                            ShowWindow(h, SW_SHOWNOACTIVATE);
                            handle_paint();
                        }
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

    if (font_title_) { DeleteObject(reinterpret_cast<HFONT>(font_title_)); font_title_ = nullptr; }
    if (font_bold_) { DeleteObject(reinterpret_cast<HFONT>(font_bold_)); font_bold_ = nullptr; }
    if (font_norm_) { DeleteObject(reinterpret_cast<HFONT>(font_norm_)); font_norm_ = nullptr; }
    if (font_small_) { DeleteObject(reinterpret_cast<HFONT>(font_small_)); font_small_ = nullptr; }
    UnregisterClassW(kWardrobeWndClass, hinst);
}

void SpouseWardrobeOverlay::step_slot_item(int delta) {
    WardrobeUiCommand cmd{};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!snap_.has_live_spouse) return;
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
        // Optimistically update local UI state so rapid clicks advance cleanly before the next simulation snapshot.
        snap_.active_preset.slots[sidx] = WardrobeSlotChoice{WardrobeSlotMode::Custom, chosen};
        cmd.kind = WardrobeUiCommand::Kind::SelectPart;
        cmd.slot = selected_slot_;
        cmd.part_name = chosen;
        if (pending_cmds_.size() < 64u) {
            pending_cmds_.push_back(std::move(cmd));
        }
    }
    handle_paint();
}

void SpouseWardrobeOverlay::pick_random_slot_item() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!snap_.has_live_spouse) return;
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
    handle_paint();
}

void SpouseWardrobeOverlay::handle_key_down(uint32_t vk) {
    if (vk == VK_ESCAPE) {
        set_visible(false);
    }
}

void SpouseWardrobeOverlay::handle_mouse_wheel(int delta) {
    WardrobeUiSnapshot snap{};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        snap = snap_;
    }
    const size_t sidx = static_cast<size_t>(selected_slot_);
    const int total = static_cast<int>(snap.items_by_slot[sidx].size());
    const int max_scroll = std::max(0, total - kVisibleRows);
    const int step = (delta > 0) ? -3 : 3;
    scroll_offset_ = std::clamp(scroll_offset_ + step, 0, max_scroll);
    handle_paint();
}

void SpouseWardrobeOverlay::handle_lbutton_down(int x, int y) {
    for (const auto& hr : hit_rects_) {
        if (x < hr.left || x > hr.right || y < hr.top || y > hr.bottom) {
            continue;
        }
        switch (hr.kind) {
            case HitRect::Kind::CloseBtn:
                set_visible(false);
                return;
            case HitRect::Kind::SlotTab:
                if (hr.index >= 0 && hr.index < static_cast<int>(kWardrobeSlotCount)) {
                    selected_slot_ = static_cast<WardrobeSlot>(hr.index);
                    scroll_offset_ = 0;
                    handle_paint();
                }
                return;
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
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (!snap_.has_live_spouse) return;
                    snap_.active_preset.slots[static_cast<size_t>(selected_slot_)] =
                        WardrobeSlotChoice{WardrobeSlotMode::Hidden, {}};
                    WardrobeUiCommand cmd{};
                    cmd.kind = WardrobeUiCommand::Kind::HideSlot;
                    cmd.slot = selected_slot_;
                    if (pending_cmds_.size() < 64u) {
                        pending_cmds_.push_back(std::move(cmd));
                    }
                }
                handle_paint();
                return;
            }
            case HitRect::Kind::BtnResetSlot: {
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (!snap_.has_live_spouse) return;
                    snap_.active_preset.slots[static_cast<size_t>(selected_slot_)] = WardrobeSlotChoice{};
                    WardrobeUiCommand cmd{};
                    cmd.kind = WardrobeUiCommand::Kind::ResetSlot;
                    cmd.slot = selected_slot_;
                    if (pending_cmds_.size() < 64u) {
                        pending_cmds_.push_back(std::move(cmd));
                    }
                }
                handle_paint();
                return;
            }
            case HitRect::Kind::BtnResetAll: {
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (!snap_.has_live_spouse) return;
                    snap_.active_preset.reset_all();
                    WardrobeUiCommand cmd{};
                    cmd.kind = WardrobeUiCommand::Kind::ResetAll;
                    if (pending_cmds_.size() < 64u) {
                        pending_cmds_.push_back(std::move(cmd));
                    }
                }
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
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    const size_t sidx = static_cast<size_t>(selected_slot_);
                    if (!snap_.has_live_spouse || hr.index < 0 ||
                        static_cast<size_t>(hr.index) >= snap_.items_by_slot[sidx].size()) {
                        return;
                    }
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
                handle_paint();
                return;
            }
        }
    }
}

void SpouseWardrobeOverlay::on_wm_paint() {
    if (visible_.load(std::memory_order_acquire)) {
        handle_paint();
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
    HFONT f_norm = reinterpret_cast<HFONT>(font_norm_);
    HFONT f_small = reinterpret_cast<HFONT>(font_small_);

    RECT full{0, 0, kWinW, kWinH};
    fill_rect_solid(mem, full, kColBg);
    draw_round_box(mem, full, kColBg, kColBorder, 8);

    // Header bar.
    RECT hdr{1, 1, kWinW - 1, kHeaderH};
    fill_rect_solid(mem, hdr, kColPanel);
    RECT acc_line{1, kHeaderH - 2, kWinW - 1, kHeaderH};
    fill_rect_solid(mem, acc_line, kColAccent);

    draw_text_line(mem, f_title, RECT{kPad + 4, 4, 340, kHeaderH - 4},
        L"Nax-SpouseJobs  |  Spouse Wardrobe", kColText);

    std::wstring status_pill;
    COLORREF status_col = kColMuted;
    if (!snap.wardrobe_api_ready) {
        status_pill = L"Wardrobe Engine API Unavailable";
        status_col = kColAccent;
    } else if (!snap.has_live_spouse) {
        status_pill = L"No Married Spouse Nearby (Summon or approach)";
        status_col = kColGold;
    } else {
        const wchar_t* gtxt = (snap.spouse_gender == NpcGender::Male) ? L"Male" : L"Female";
        status_pill = utf8_to_wide(snap.spouse_name) + L"  (" + gtxt + L")";
        status_col = kColGreen;
    }
    draw_text_line(mem, f_bold, RECT{345, 4, kWinW - 48, kHeaderH - 4}, status_pill, status_col, DT_RIGHT);

    RECT close_rc{kWinW - 36, 9, kWinW - 10, 35};
    draw_round_box(mem, close_rc, kColBtn, kColBorder, 5);
    draw_text_line(mem, f_bold, close_rc, L"X", kColText, DT_CENTER);
    push_hit(close_rc, HitRect::Kind::CloseBtn);

    // Left sidebar: 15 outfit slots.
    const int body_top = kHeaderH + kPad;
    const int body_bot = kWinH - 34;
    RECT side_rc{kPad, body_top, kPad + kSidebarW, body_bot};
    draw_round_box(mem, side_rc, kColPanel, kColBorder, 6);

    const int tab_h = (body_bot - body_top - 12) / static_cast<int>(kWardrobeSlotCount);
    for (size_t i = 0; i < kWardrobeSlotCount; ++i) {
        const auto s = static_cast<WardrobeSlot>(i);
        const bool sel = (s == selected_slot_);
        const auto mode = snap.active_preset.slots[i].mode;
        const size_t cnt = snap.items_by_slot[i].size();

        RECT tr{side_rc.left + 6, body_top + 6 + static_cast<int>(i) * tab_h,
                side_rc.right - 6, body_top + 6 + static_cast<int>(i + 1) * tab_h - 3};
        draw_round_box(mem, tr, sel ? kColRowActive : kColCard, sel ? kColAccent : kColBorder, 4);

        // Status indicator dot on the left.
        if (mode != WardrobeSlotMode::Vanilla) {
            RECT dot{tr.left + 7, (tr.top + tr.bottom) / 2 - 3, tr.left + 13, (tr.top + tr.bottom) / 2 + 3};
            fill_rect_solid(mem, dot, (mode == WardrobeSlotMode::Custom) ? kColGreen : kColGold);
        }

        const std::wstring sname = utf8_to_wide(wardrobe_slot_display_name(s));
        draw_text_line(mem, sel ? f_bold : f_norm, RECT{tr.left + 18, tr.top, tr.right - 38, tr.bottom},
            sname, sel ? kColText : kColMuted);

        wchar_t cnt_buf[16]{};
        swprintf_s(cnt_buf, L"%zu", cnt);
        draw_text_line(mem, f_small, RECT{tr.right - 38, tr.top, tr.right - 6, tr.bottom},
            cnt_buf, kColMuted, DT_RIGHT);

        push_hit(tr, HitRect::Kind::SlotTab, static_cast<int>(i));
    }

    // Right pane: active slot card + toolbar + scrollable PartPrefab list.
    const int rx = side_rc.right + kPad;
    const int rw = kWinW - rx - kPad;
    const size_t sidx = static_cast<size_t>(selected_slot_);
    const auto& slot_items = snap.items_by_slot[sidx];
    const auto& active_choice = snap.active_preset.slots[sidx];

    RECT info_rc{rx, body_top, rx + rw, body_top + 58};
    draw_round_box(mem, info_rc, kColPanel, kColBorder, 6);

    std::wstring slot_hdr = utf8_to_wide(wardrobe_slot_display_name(selected_slot_)) + L"  -  ";
    COLORREF mode_col = kColMuted;
    if (active_choice.mode == WardrobeSlotMode::Custom) {
        slot_hdr += L"Custom: " + utf8_to_wide(active_choice.part_name);
        mode_col = kColGreen;
    } else if (active_choice.mode == WardrobeSlotMode::Hidden) {
        slot_hdr += L"Hidden (Slot Removed)";
        mode_col = kColGold;
    } else {
        slot_hdr += L"Vanilla Default";
    }
    draw_text_line(mem, f_bold, RECT{info_rc.left + 12, info_rc.top + 6, info_rc.right - 12, info_rc.top + 28},
        slot_hdr, mode_col);

    const std::string& live_mesh = snap.live_attached_part[sidx];
    const std::wstring live_txt = live_mesh.empty()
        ? L"Currently equipped mesh: (none / default body)"
        : (L"Currently equipped mesh: " + utf8_to_wide(live_mesh));
    draw_text_line(mem, f_small, RECT{info_rc.left + 12, info_rc.top + 30, info_rc.right - 12, info_rc.bottom - 6},
        live_txt, kColMuted);

    // Toolbar buttons.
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
    for (int i = 0; i < 6; ++i) {
        RECT br{rx + i * (btn_w + gap), tb_y, rx + i * (btn_w + gap) + btn_w, tb_y + tb_h};
        draw_round_box(mem, br, btns[i].fill, btns[i].border, 5);
        draw_text_line(mem, f_bold, br, btns[i].text, kColText, DT_CENTER);
        push_hit(br, btns[i].kind);
    }

    // Scrollable list container.
    const int list_top = tb_y + tb_h + 8;
    RECT list_rc{rx, list_top, rx + rw, body_bot};
    draw_round_box(mem, list_rc, kColPanel, kColBorder, 6);

    const int max_scroll = std::max(0, static_cast<int>(slot_items.size()) - kVisibleRows);
    scroll_offset_ = std::clamp(scroll_offset_, 0, max_scroll);

    const int scroll_col_w = 24;
    RECT up_rc{list_rc.right - scroll_col_w - 4, list_rc.top + 6, list_rc.right - 4, list_rc.top + 30};
    RECT dn_rc{list_rc.right - scroll_col_w - 4, list_rc.bottom - 30, list_rc.right - 4, list_rc.bottom - 6};
    draw_round_box(mem, up_rc, kColBtn, kColBorder, 4);
    draw_text_line(mem, f_bold, up_rc, L"^", kColText, DT_CENTER);
    push_hit(up_rc, HitRect::Kind::ScrollUp);
    draw_round_box(mem, dn_rc, kColBtn, kColBorder, 4);
    draw_text_line(mem, f_bold, dn_rc, L"v", kColText, DT_CENTER);
    push_hit(dn_rc, HitRect::Kind::ScrollDown);

    if (slot_items.empty()) {
        draw_text_line(mem, f_norm, RECT{list_rc.left + 16, list_rc.top + 24, list_rc.right - 36, list_rc.top + 56},
            L"No PartPrefabs loaded yet for this slot (enter the world first).", kColMuted);
    } else {
        const int row_left = list_rc.left + 8;
        const int row_right = list_rc.right - scroll_col_w - 10;
        const int inner_top = list_rc.top + 6;
        for (int r = 0; r < kVisibleRows; ++r) {
            const int idx = scroll_offset_ + r;
            if (idx >= static_cast<int>(slot_items.size())) break;
            const auto& item = slot_items[static_cast<size_t>(idx)];
            const bool is_selected = (active_choice.mode == WardrobeSlotMode::Custom && active_choice.part_name == item.name);
            RECT rr{row_left, inner_top + r * kRowH, row_right, inner_top + (r + 1) * kRowH - 3};
            if (rr.bottom > list_rc.bottom - 4) break;
            draw_round_box(mem, rr, is_selected ? kColRowActive : kColCard,
                is_selected ? kColGreen : kColBorder, 4);

            wchar_t idx_buf[24]{};
            swprintf_s(idx_buf, L"%d.", idx + 1);
            draw_text_line(mem, f_small, RECT{rr.left + 8, rr.top, rr.left + 44, rr.bottom}, idx_buf, kColMuted);
            draw_text_line(mem, is_selected ? f_bold : f_norm, RECT{rr.left + 46, rr.top, rr.right - 10, rr.bottom},
                utf8_to_wide(item.label), is_selected ? kColText : kColMuted);
            push_hit(rr, HitRect::Kind::PartRow, idx);
        }
    }

    // Footer bar.
    wchar_t foot_buf[256]{};
    swprintf_s(foot_buf,
        L"Live preview on spouse  |  Auto-saves to NaxSpouseOutfits.ini  |  %zu parts loaded  |  ESC to close",
        snap.total_catalog_parts);
    draw_text_line(mem, f_small, RECT{kPad + 4, body_bot + 6, kWinW - kPad - 4, kWinH - 6}, foot_buf, kColMuted);

    BitBlt(screen_dc, 0, 0, kWinW, kWinH, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(h, screen_dc);
}

} // namespace nax::sj
