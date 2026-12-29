#include "sj_subtitle_overlay.h"

#include "sj_model.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace nax::sj {

namespace {

constexpr wchar_t kSubtitleWindowClass[] = L"NaxSpouseBanterSubtitleWindow";
constexpr UINT_PTR kTimerTickId = 1;
constexpr UINT kTimerIntervalMs = 33; // ~30 FPS smooth fade
constexpr UINT kMsgRefresh = WM_APP + 0x41;
constexpr uint64_t kFadeInMs = 220;
constexpr uint64_t kFadeOutMs = 450;

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

bool is_game_window_foreground(HWND game_hwnd) noexcept {
    if (!game_hwnd || !IsWindow(game_hwnd) || IsIconic(game_hwnd) || !IsWindowVisible(game_hwnd)) {
        return false;
    }
    HWND fg = GetForegroundWindow();
    if (!fg) {
        return false;
    }
    DWORD fg_pid = 0;
    GetWindowThreadProcessId(fg, &fg_pid);
    return fg_pid == GetCurrentProcessId();
}

struct EnumGameWindowCtx {
    DWORD pid = 0;
    HWND best = nullptr;
    int best_area = 0;
};

BOOL CALLBACK enum_game_windows_proc(HWND hwnd, LPARAM lparam) {
    auto* ctx = reinterpret_cast<EnumGameWindowCtx*>(lparam);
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
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w < 320 || h < 200) {
        return TRUE;
    }
    const int area = w * h;
    if (area > ctx->best_area) {
        ctx->best_area = area;
        ctx->best = hwnd;
    }
    return TRUE;
}

int get_window_dpi(HWND hwnd) noexcept {
    using FnGetDpiForWindow = UINT(WINAPI*)(HWND);
    static FnGetDpiForWindow fn = []() -> FnGetDpiForWindow {
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        return u32 ? reinterpret_cast<FnGetDpiForWindow>(GetProcAddress(u32, "GetDpiForWindow")) : nullptr;
    }();
    if (fn && hwnd) {
        const UINT d = fn(hwnd);
        if (d >= 72 && d <= 384) {
            return static_cast<int>(d);
        }
    }
    return 96;
}

void draw_filled_rounded_rect_argb(
    uint32_t* pixels,
    int width,
    int height,
    int radius,
    uint8_t r,
    uint8_t g,
    uint8_t b,
    uint8_t a,
    uint8_t border_r,
    uint8_t border_g,
    uint8_t border_b,
    uint8_t border_a) noexcept {
    const int r_clamped = std::min(radius, std::min(width, height) / 2);
    const float rf = static_cast<float>(r_clamped);

    auto pack_premul = [](uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca) -> uint32_t {
        const uint32_t pr = (static_cast<uint32_t>(cr) * ca + 127u) / 255u;
        const uint32_t pg = (static_cast<uint32_t>(cg) * ca + 127u) / 255u;
        const uint32_t pb = (static_cast<uint32_t>(cb) * ca + 127u) / 255u;
        return (static_cast<uint32_t>(ca) << 24) | (pr << 16) | (pg << 8) | pb;
    };

    const uint32_t fill_px = pack_premul(r, g, b, a);
    const uint32_t border_px = pack_premul(border_r, border_g, border_b, border_a);

    for (int y = 0; y < height; ++y) {
        uint32_t* row = pixels + static_cast<size_t>(y) * static_cast<size_t>(width);
        const float dy = (y < r_clamped)
            ? (rf - static_cast<float>(y) - 0.5f)
            : ((y >= height - r_clamped) ? (static_cast<float>(y) - static_cast<float>(height - r_clamped) + 0.5f) : 0.0f);
        for (int x = 0; x < width; ++x) {
            const float dx = (x < r_clamped)
                ? (rf - static_cast<float>(x) - 0.5f)
                : ((x >= width - r_clamped) ? (static_cast<float>(x) - static_cast<float>(width - r_clamped) + 0.5f) : 0.0f);
            if (dx > 0.0f && dy > 0.0f) {
                const float dist_sq = dx * dx + dy * dy;
                if (dist_sq > rf * rf) {
                    row[x] = 0;
                    continue;
                }
                const float inner_r = std::max(0.0f, rf - 1.25f);
                row[x] = (dist_sq >= inner_r * inner_r) ? border_px : fill_px;
            } else {
                const bool on_edge = (x == 0 || y == 0 || x == width - 1 || y == height - 1);
                row[x] = on_edge ? border_px : fill_px;
            }
        }
    }
}

void premultiply_gdi_text_region(
    uint32_t* bg_pixels,
    const uint32_t* text_mask_pixels,
    int width,
    int height,
    uint8_t tr,
    uint8_t tg,
    uint8_t tb) noexcept {
    // text_mask_pixels was drawn white-on-black via GDI; use green channel as coverage alpha.
    const size_t total = static_cast<size_t>(width) * static_cast<size_t>(height);
    for (size_t i = 0; i < total; ++i) {
        const uint8_t cov = static_cast<uint8_t>((text_mask_pixels[i] >> 8) & 0xFFu);
        if (cov == 0) {
            continue;
        }
        const uint32_t dst = bg_pixels[i];
        const uint32_t da = (dst >> 24) & 0xFFu;
        const uint32_t dr = (dst >> 16) & 0xFFu;
        const uint32_t dg = (dst >> 8) & 0xFFu;
        const uint32_t db = dst & 0xFFu;

        const uint32_t sa = cov;
        const uint32_t sr = (static_cast<uint32_t>(tr) * sa + 127u) / 255u;
        const uint32_t sg = (static_cast<uint32_t>(tg) * sa + 127u) / 255u;
        const uint32_t sb = (static_cast<uint32_t>(tb) * sa + 127u) / 255u;

        const uint32_t inv_sa = 255u - sa;
        const uint32_t oa = std::min<uint32_t>(255u, sa + (da * inv_sa + 127u) / 255u);
        const uint32_t or_ = std::min<uint32_t>(255u, sr + (dr * inv_sa + 127u) / 255u);
        const uint32_t og = std::min<uint32_t>(255u, sg + (dg * inv_sa + 127u) / 255u);
        const uint32_t ob = std::min<uint32_t>(255u, sb + (db * inv_sa + 127u) / 255u);

        bg_pixels[i] = (oa << 24) | (or_ << 16) | (og << 8) | ob;
    }
}

} // namespace

BanterSubtitleOverlay::~BanterSubtitleOverlay() {
    shutdown();
}

void BanterSubtitleOverlay::start() {
    if (thread_handle_ != nullptr || stop_requested_.load(std::memory_order_acquire)) {
        return;
    }
    thread_handle_ = CreateThread(nullptr, 0, &BanterSubtitleOverlay::ui_thread_proc, this, 0, nullptr);
}

void BanterSubtitleOverlay::request_stop_async() noexcept {
    stop_requested_.store(true, std::memory_order_release);
    active_hint_.store(false, std::memory_order_release);
    HWND h = hwnd_.load(std::memory_order_acquire);
    if (h != nullptr) {
        PostMessageW(h, WM_CLOSE, 0, 0);
    }
}

void BanterSubtitleOverlay::shutdown() {
    request_stop_async();
    if (thread_handle_ != nullptr) {
        WaitForSingleObject(thread_handle_, 1500);
        CloseHandle(thread_handle_);
        thread_handle_ = nullptr;
    }
}

void BanterSubtitleOverlay::show_line(
    const std::string& speaker_utf8,
    const std::string& text_utf8,
    uint32_t duration_ms,
    uint8_t opacity,
    uint32_t bottom_offset_px,
    uint32_t ui_scale_percent) noexcept {
    if (text_utf8.empty()) {
        return;
    }
    try {
        const uint64_t now = GetTickCount64();
        std::wstring sp = utf8_to_wide(speaker_utf8);
        std::wstring tx = utf8_to_wide(text_utf8);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            speaker_w_ = std::move(sp);
            text_w_ = std::move(tx);
            show_start_ms_ = now;
            show_end_ms_ = now + std::clamp<uint32_t>(duration_ms, 2000u, 15000u);
            target_opacity_ = std::clamp<uint8_t>(opacity, 80u, 255u);
            // Raise slightly above vanilla bottom subtitles so custom text never overlaps ambient dialogue.
            bottom_offset_px_ = std::clamp<uint32_t>(bottom_offset_px + 68u, 88u, 420u);
            ui_scale_percent_ = ui_scale_percent;
            active_ = true;
            dirty_ = true;
        }
        active_hint_.store(true, std::memory_order_release);
        if (HWND h = hwnd_.load(std::memory_order_acquire)) {
            PostMessageW(h, kMsgRefresh, 0, 0);
        }
    } catch (...) {
    }
}

void BanterSubtitleOverlay::clear() noexcept {
    if (!active_hint_.load(std::memory_order_acquire)) {
        return;
    }
    try {
        bool was_active = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            was_active = active_;
            active_ = false;
            dirty_ = was_active;
        }
        active_hint_.store(false, std::memory_order_release);
        if (was_active) {
            if (HWND h = hwnd_.load(std::memory_order_acquire)) {
                PostMessageW(h, kMsgRefresh, 0, 0);
            }
        }
    } catch (...) {
    }
}

DWORD WINAPI BanterSubtitleOverlay::ui_thread_proc(LPVOID param) {
    auto* self = reinterpret_cast<BanterSubtitleOverlay*>(param);
    if (self) {
        self->run_ui_loop();
    }
    return 0;
}

LRESULT CALLBACK BanterSubtitleOverlay::wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    auto* self = reinterpret_cast<BanterSubtitleOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_TIMER:
            if (wp == kTimerTickId && self) {
                if (!self->active_hint_.load(std::memory_order_acquire) && !IsWindowVisible(hwnd)) {
                    return 0;
                }
                self->render_layered(hwnd);
            }
            return 0;
        case kMsgRefresh:
            if (self) {
                self->render_layered(hwnd);
            }
            return 0;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

HWND BanterSubtitleOverlay::find_game_window() const noexcept {
    EnumGameWindowCtx ctx{};
    ctx.pid = GetCurrentProcessId();
    EnumWindows(&enum_game_windows_proc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.best;
}

void BanterSubtitleOverlay::run_ui_loop() {
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &BanterSubtitleOverlay::wnd_proc;
    wc.hInstance = hinst;
    wc.lpszClassName = kSubtitleWindowClass;
    RegisterClassExW(&wc);

    constexpr DWORD ex_style =
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    HWND hwnd = CreateWindowExW(
        ex_style,
        kSubtitleWindowClass,
        L"",
        WS_POPUP,
        0, 0, 1, 1,
        nullptr, nullptr, hinst, this);
    if (!hwnd) {
        return;
    }

    hwnd_.store(hwnd, std::memory_order_release);
    SetTimer(hwnd, kTimerTickId, kTimerIntervalMs, nullptr);

    MSG msg{};
    while (!stop_requested_.load(std::memory_order_acquire) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    KillTimer(hwnd, kTimerTickId);
    hwnd_.store(nullptr, std::memory_order_release);
    if (IsWindow(hwnd)) {
        DestroyWindow(hwnd);
    }
    if (cached_bmp_) {
        DeleteObject(cached_bmp_);
        cached_bmp_ = nullptr;
    }
    if (font_speaker_) {
        DeleteObject(font_speaker_);
        font_speaker_ = nullptr;
    }
    if (font_body_) {
        DeleteObject(font_body_);
        font_body_ = nullptr;
    }
    UnregisterClassW(kSubtitleWindowClass, hinst);
}

void BanterSubtitleOverlay::render_layered(HWND hwnd) {
    std::wstring speaker;
    std::wstring text;
    uint64_t start_ms = 0;
    uint64_t end_ms = 0;
    uint8_t target_opacity = 225;
    uint32_t bottom_offset_px = 110;
    uint32_t ui_scale_percent = 0u;
    bool active = false;
    bool was_dirty = false;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        active = active_;
        was_dirty = dirty_;
        if (active) {
            speaker = speaker_w_;
            text = text_w_;
            start_ms = show_start_ms_;
            end_ms = show_end_ms_;
            target_opacity = target_opacity_;
            bottom_offset_px = bottom_offset_px_;
            ui_scale_percent = ui_scale_percent_;
        }
        dirty_ = false;
    }

    const uint64_t now = GetTickCount64();
    if (!active || text.empty() || now >= end_ms) {
        if (active) {
            std::lock_guard<std::mutex> lock(mutex_);
            if (show_end_ms_ <= now) {
                active_ = false;
                active_hint_.store(false, std::memory_order_release);
            }
        }
        has_presented_ = false;
        last_applied_alpha_ = 0;
        if (IsWindowVisible(hwnd)) {
            ShowWindow(hwnd, SW_HIDE);
        }
        return;
    }

    if (!cached_game_hwnd_ || !IsWindow(cached_game_hwnd_) ||
        now < cached_game_hwnd_ms_ || (now - cached_game_hwnd_ms_) >= 2000u) {
        cached_game_hwnd_ = find_game_window();
        cached_game_hwnd_ms_ = now;
    }
    HWND game_hwnd = cached_game_hwnd_;
    if (!is_game_window_foreground(game_hwnd)) {
        has_presented_ = false;
        last_applied_alpha_ = 0;
        if (IsWindowVisible(hwnd)) {
            ShowWindow(hwnd, SW_HIDE);
        }
        return;
    }

    RECT game_rc{};
    if (!GetWindowRect(game_hwnd, &game_rc)) {
        return;
    }
    const int game_w = game_rc.right - game_rc.left;
    const int game_h = game_rc.bottom - game_rc.top;
    if (game_w < 320 || game_h < 200) {
        return;
    }

    const int raw_dpi = get_window_dpi(game_hwnd);
    const float eff_scale = compute_effective_ui_scale(ui_scale_percent, raw_dpi, game_h);
    const int dpi = std::clamp(static_cast<int>(std::lround(96.0f * eff_scale)), 72, 192);
    if (!font_speaker_ || !font_body_ || dpi != cached_dpi_) {
        if (font_speaker_) DeleteObject(font_speaker_);
        if (font_body_) DeleteObject(font_body_);
        cached_dpi_ = dpi;
        const int sp_h = -MulDiv(12, dpi, 72);
        const int body_h = -MulDiv(14, dpi, 72);
        font_speaker_ = CreateFontW(sp_h, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        font_body_ = CreateFontW(body_h, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        if (cached_bmp_) {
            DeleteObject(cached_bmp_);
            cached_bmp_ = nullptr;
        }
    }

    const bool need_rebuild =
        !cached_bmp_ || was_dirty ||
        speaker != cached_speaker_ || text != cached_text_ ||
        game_w != cached_game_w_;

    // Compute smooth fade-in / fade-out alpha multiplier (floor initial fade so frame 0 renders visibly).
    const uint64_t elapsed = (now >= start_ms) ? (now - start_ms + kTimerIntervalMs) : kTimerIntervalMs;
    float fade = 1.0f;
    if (elapsed < kFadeInMs) {
        fade = static_cast<float>(elapsed) / static_cast<float>(kFadeInMs);
    } else if (end_ms > now && (end_ms - now) < kFadeOutMs) {
        fade = static_cast<float>(end_ms - now) / static_cast<float>(kFadeOutMs);
    }
    fade = std::clamp(fade, 0.0f, 1.0f);
    const BYTE alpha = static_cast<BYTE>(static_cast<float>(target_opacity) * fade);

    const bool was_visible = IsWindowVisible(hwnd) != FALSE;
    if (!need_rebuild) {
        const int scaled_offset = MulDiv(static_cast<int>(bottom_offset_px), dpi, 96);
        const int pos_x = game_rc.left + (game_w - cached_win_w_) / 2;
        const int pos_y = std::max<int>(game_rc.top + 20, game_rc.bottom - scaled_offset - cached_win_h_);
        if (has_presented_ && was_visible &&
            alpha == last_applied_alpha_ && pos_x == last_pos_x_ && pos_y == last_pos_y_) {
            return;
        }
    }

    HDC screen_dc = GetDC(nullptr);
    HDC mem_dc = CreateCompatibleDC(screen_dc);
    if (!mem_dc) {
        ReleaseDC(nullptr, screen_dc);
        return;
    }

    if (need_rebuild) {
        if (cached_bmp_) {
            DeleteObject(cached_bmp_);
            cached_bmp_ = nullptr;
        }

        const int pad_x = MulDiv(24, dpi, 96);
        const int pad_y = MulDiv(12, dpi, 96);
        const int gap_y = MulDiv(4, dpi, 96);
        const int max_text_w = std::clamp(game_w * 55 / 100, MulDiv(420, dpi, 96), MulDiv(920, dpi, 96));

        RECT sp_rc{0, 0, max_text_w, 0};
        int sp_h = 0;
        int sp_w = 0;
        if (!speaker.empty()) {
            SelectObject(mem_dc, font_speaker_);
            DrawTextW(mem_dc, speaker.c_str(), static_cast<int>(speaker.size()), &sp_rc,
                DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
            sp_h = sp_rc.bottom - sp_rc.top;
            sp_w = sp_rc.right - sp_rc.left;
        }

        RECT body_rc{0, 0, max_text_w, 0};
        SelectObject(mem_dc, font_body_);
        DrawTextW(mem_dc, text.c_str(), static_cast<int>(text.size()), &body_rc,
            DT_CALCRECT | DT_WORDBREAK | DT_CENTER | DT_NOPREFIX);
        const int body_w = body_rc.right - body_rc.left;
        const int body_h = body_rc.bottom - body_rc.top;

        const int content_w = std::max(sp_w, body_w);
        const int win_w = std::min(game_w - 40, std::max(MulDiv(260, dpi, 96), content_w + pad_x * 2));
        const int win_h = pad_y * 2 + (sp_h > 0 ? (sp_h + gap_y) : 0) + body_h;

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = win_w;
        bmi.bmiHeader.biHeight = -win_h; // top-down DIB
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        uint32_t* bg_pixels = nullptr;
        HBITMAP bg_bmp = CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bg_pixels), nullptr, 0);
        uint32_t* mask_pixels = nullptr;
        HBITMAP mask_bmp = CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&mask_pixels), nullptr, 0);

        if (bg_bmp && mask_bmp && bg_pixels && mask_pixels) {
            const int radius = MulDiv(10, dpi, 96);
            draw_filled_rounded_rect_argb(
                bg_pixels, win_w, win_h, radius,
                14, 15, 20, 212,      // dark slate-obsidian backdrop
                198, 166, 98, 130);   // subtle warm gold border

            auto composite_text = [&](HFONT font, const std::wstring& str, RECT rc, UINT flags, uint8_t r, uint8_t g, uint8_t b) {
                std::memset(mask_pixels, 0, static_cast<size_t>(win_w) * static_cast<size_t>(win_h) * sizeof(uint32_t));
                HGDIOBJ old_bmp = SelectObject(mem_dc, mask_bmp);
                HGDIOBJ old_font = SelectObject(mem_dc, font);
                SetBkMode(mem_dc, TRANSPARENT);
                SetTextColor(mem_dc, RGB(255, 255, 255));
                DrawTextW(mem_dc, str.c_str(), static_cast<int>(str.size()), &rc, flags | DT_NOPREFIX);
                SelectObject(mem_dc, old_font);
                SelectObject(mem_dc, old_bmp);
                premultiply_gdi_text_region(bg_pixels, mask_pixels, win_w, win_h, r, g, b);
            };

            int cur_y = pad_y;
            if (!speaker.empty()) {
                RECT r_sp{pad_x, cur_y, win_w - pad_x, cur_y + sp_h};
                composite_text(font_speaker_, speaker, r_sp, DT_CENTER | DT_SINGLELINE, 232, 196, 108);
                cur_y += sp_h + gap_y;
            }
            RECT r_body{pad_x, cur_y, win_w - pad_x, win_h - pad_y};
            composite_text(font_body_, text, r_body, DT_CENTER | DT_WORDBREAK, 244, 246, 250);

            cached_bmp_ = bg_bmp;
            cached_win_w_ = win_w;
            cached_win_h_ = win_h;
            cached_game_w_ = game_w;
            cached_speaker_ = speaker;
            cached_text_ = text;
            bg_bmp = nullptr;
        }
        if (bg_bmp) DeleteObject(bg_bmp);
        if (mask_bmp) DeleteObject(mask_bmp);
    }

    if (cached_bmp_ && cached_win_w_ > 0 && cached_win_h_ > 0) {
        const int scaled_offset = MulDiv(static_cast<int>(bottom_offset_px), dpi, 96);
        const int pos_x = game_rc.left + (game_w - cached_win_w_) / 2;
        const int pos_y = std::max<int>(game_rc.top + 20, game_rc.bottom - scaled_offset - cached_win_h_);

        HGDIOBJ old_bmp = SelectObject(mem_dc, cached_bmp_);
        POINT pt_dst{pos_x, pos_y};
        POINT pt_src{0, 0};
        SIZE sz{cached_win_w_, cached_win_h_};
        BLENDFUNCTION bf{};
        bf.BlendOp = AC_SRC_OVER;
        bf.SourceConstantAlpha = alpha;
        bf.AlphaFormat = AC_SRC_ALPHA;

        UpdateLayeredWindow(hwnd, screen_dc, &pt_dst, &sz, mem_dc, &pt_src, 0, &bf, ULW_ALPHA);
        SelectObject(mem_dc, old_bmp);

        if (!was_visible) {
            ShowWindow(hwnd, SW_SHOWNOACTIVATE);
            SetWindowPos(hwnd, HWND_TOPMOST, pos_x, pos_y, cached_win_w_, cached_win_h_,
                SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
        last_applied_alpha_ = alpha;
        last_pos_x_ = pos_x;
        last_pos_y_ = pos_y;
        has_presented_ = true;
    }

    DeleteDC(mem_dc);
    ReleaseDC(nullptr, screen_dc);
}

} // namespace nax::sj
