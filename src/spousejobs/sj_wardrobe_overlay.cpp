#include "sj_wardrobe_overlay.h"

#include "../common/hotkey_chord.h"
#include "../common/ui_sound.h"

#include <d2d1.h>
#include <dwrite.h>
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>

namespace nax::sj {

namespace {

constexpr wchar_t kWardrobeWndClass[] = L"NaxSpouseJobsHubOverlayWnd";
constexpr int kWinW = 560;
constexpr int kWinH = 660;
constexpr float kHeaderH = 54.0f;
constexpr float kTabBarH = 34.0f;
constexpr float kPad = 16.0f;
constexpr int kGridCols = 4;
constexpr int kGridRows = 4;
constexpr int kGridVisibleItems = kGridCols * kGridRows;
constexpr int kSettingsVisibleRows = 12;
constexpr int kSettingsItemCount = 47;

constexpr UINT kMsgSetVisible = WM_APP + 0x51;
constexpr UINT kMsgRepaint = WM_APP + 0x52;
constexpr UINT_PTR kTimerGuardId = 91;

// Crimson Desert dark obsidian + warm gold palette.
D2D1_COLOR_F rgba(uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) noexcept {
    return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a);
}

const D2D1_COLOR_F kColBg          = rgba(12, 14, 20, 1.0f);
const D2D1_COLOR_F kColHeader      = rgba(16, 19, 27, 1.0f);
const D2D1_COLOR_F kColPanel       = rgba(18, 21, 30, 1.0f);
const D2D1_COLOR_F kColCard        = rgba(24, 28, 39, 1.0f);
const D2D1_COLOR_F kColCardHover   = rgba(33, 38, 52, 1.0f);
const D2D1_COLOR_F kColCardActive  = rgba(38, 33, 25, 1.0f);
const D2D1_COLOR_F kColBorder      = rgba(46, 51, 66, 1.0f);
const D2D1_COLOR_F kColBorderDim   = rgba(34, 38, 50, 1.0f);
const D2D1_COLOR_F kColGold        = rgba(209, 174, 108, 1.0f);
const D2D1_COLOR_F kColGoldBright  = rgba(238, 204, 134, 1.0f);
const D2D1_COLOR_F kColGoldMuted   = rgba(154, 128, 82, 1.0f);
const D2D1_COLOR_F kColText        = rgba(242, 238, 228, 1.0f);
const D2D1_COLOR_F kColMuted       = rgba(152, 150, 145, 1.0f);
const D2D1_COLOR_F kColDimText     = rgba(96, 98, 108, 1.0f);
const D2D1_COLOR_F kColGreen       = rgba(74, 196, 132, 1.0f);
const D2D1_COLOR_F kColGreenBg     = rgba(22, 48, 38, 1.0f);
const D2D1_COLOR_F kColCrimson     = rgba(198, 70, 62, 1.0f);
const D2D1_COLOR_F kColCrimsonBg   = rgba(56, 26, 26, 1.0f);
const D2D1_COLOR_F kColSwitchOff   = rgba(48, 53, 68, 1.0f);
const D2D1_COLOR_F kColKnob        = rgba(246, 244, 238, 1.0f);

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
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
    if (len == 0 || len >= std::size(exe_path)) return {};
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

uint32_t get_hotkey_by_slot(const SpouseJobsConfig& cfg, int slot) noexcept {
    switch (slot) {
        case 0: return cfg.hotkey_menu;
        case 1: return cfg.hotkey_wardrobe;
        case 2: return cfg.hotkey_summon;
        case 3: return cfg.hotkey_kiss;
        case 4: return cfg.hotkey_open_shop;
        case 5: return cfg.hotkey_toggle_follow;
        case 6: return cfg.hotkey_toggle_combat_mode;
        case 7: return cfg.hotkey_toggle_ride;
        case 8: return cfg.hotkey_banter;
        case 9: return cfg.hotkey_equip_weapon;
        case 10: return cfg.hotkey_toggle;
        case 11: return cfg.hotkey_dump;
        default: return 0u;
    }
}

bool can_edit_wardrobe_locked(const WardrobeUiSnapshot& snap) noexcept {
    return snap.has_live_spouse && snap.config.enabled && snap.config.enable_spouse_wardrobe;
}

void draw_rrect(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br,
    const D2D1_RECT_F& rc, float radius, const D2D1_COLOR_F& fill, const D2D1_COLOR_F& stroke, float stroke_w = 1.0f) {
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rc, radius, radius);
    br->SetColor(fill);
    rt->FillRoundedRectangle(rr, br);
    if (stroke_w > 0.0f) {
        br->SetColor(stroke);
        rt->DrawRoundedRectangle(rr, br, stroke_w);
    }
}

void draw_text_d2d(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, IDWriteTextFormat* fmt,
    const D2D1_RECT_F& rc, const std::wstring& text, const D2D1_COLOR_F& col,
    DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
    if (!fmt || text.empty()) return;
    fmt->SetTextAlignment(align);
    br->SetColor(col);
    rt->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), fmt, rc, br, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void draw_pill_switch_d2d(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br,
    const D2D1_RECT_F& rc, bool on, bool hovered) {
    const float h = rc.bottom - rc.top;
    const float r = h * 0.5f;
    const D2D1_COLOR_F track = on ? (hovered ? rgba(92, 214, 148) : kColGreen)
                                  : (hovered ? rgba(64, 70, 88) : kColSwitchOff);
    const D2D1_COLOR_F border = on ? kColGreen : (hovered ? kColGoldMuted : kColBorder);
    draw_rrect(rt, br, rc, r, track, border, 1.0f);

    const float knob_r = (h - 5.0f) * 0.5f;
    const float cx = on ? (rc.right - r) : (rc.left + r);
    const float cy = (rc.top + rc.bottom) * 0.5f;
    br->SetColor(kColKnob);
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), knob_r, knob_r), br);
}

LRESULT CALLBACK hub_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    auto* self = reinterpret_cast<SpouseWardrobeOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_ERASEBKGND) {
        return 1;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        if (self) self->on_wm_paint();
        return 0;
    }
    if (msg == WM_CLOSE) {
        if (self && !self->is_stop_requested()) {
            self->set_visible(false);
            return 0;
        }
        DestroyWindow(hwnd);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// Trims the redundant slot noun ("Headwear", "Gloves", etc.) from a tile caption so the unique style + ID
// ("Heroine #29", "Demeniss #4") fits cleanly inside a 100px wardrobe tile without clipping off the number.
std::string compact_tile_label(const std::string& full_label, WardrobeSlot slot) {
    static const char* const kNouns[] = {
        " Headwear", " Hairstyle", " Trousers", " Shoulders", " Accessory", " Earrings", " Underwear",
        " Gloves", " Boots", " Cloak", " Jacket", " Outfit", " Armor", " Vest", " Belt", " Mask",
    };
    (void)slot;
    std::string out = full_label;
    for (const char* noun : kNouns) {
        const size_t nlen = std::strlen(noun);
        const size_t pos = out.find(noun);
        if (pos != std::string::npos) {
            const size_t after = pos + nlen;
            const bool boundary = (after == out.size()) || (out[after] == ' ') || (out[after] == '(') || (out[after] == '[');
            if (boundary) {
                out.erase(pos, nlen);
                break;
            }
        }
    }
    return out.empty() ? full_label : out;
}

} // namespace

SpouseWardrobeOverlay::~SpouseWardrobeOverlay() {
    stop();
}

void SpouseWardrobeOverlay::start() {
    if (thread_handle_ != nullptr || stop_requested_.load(std::memory_order_acquire)) {
        return;
    }
    thread_handle_ = CreateThread(nullptr, 0, &SpouseWardrobeOverlay::thread_entry, this, 0, nullptr);
}

void SpouseWardrobeOverlay::request_stop_async() noexcept {
    stop_requested_.store(true, std::memory_order_release);
    visible_.store(false, std::memory_order_release);
    capture_hotkey_slot_.store(-1, std::memory_order_release);
    HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
    if (h != nullptr) {
        PostMessageW(h, WM_CLOSE, 0, 0);
    }
}

void SpouseWardrobeOverlay::stop() noexcept {
    request_stop_async();
    if (thread_handle_ != nullptr) {
        WaitForSingleObject(reinterpret_cast<HANDLE>(thread_handle_), 1500);
        CloseHandle(reinterpret_cast<HANDLE>(thread_handle_));
        thread_handle_ = nullptr;
    }
}

void SpouseWardrobeOverlay::toggle_visible() {
    set_visible(!visible_.load(std::memory_order_acquire));
}

void SpouseWardrobeOverlay::open_tab(HubTab tab) {
    active_tab_.store(static_cast<int>(tab), std::memory_order_release);
    set_visible(true);
    HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
    if (h != nullptr) {
        PostMessageW(h, kMsgRepaint, 0, 0);
    }
}

void SpouseWardrobeOverlay::set_visible(bool visible) {
    if (visible && thread_handle_ == nullptr && !stop_requested_.load(std::memory_order_acquire)) {
        start();
    }
    visible_.store(visible, std::memory_order_release);
    if (!visible) {
        capture_hotkey_slot_.store(-1, std::memory_order_release);
        live_capture_mods_.store(0u, std::memory_order_release);
    }
    HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
    if (h != nullptr) {
        PostMessageW(h, kMsgSetVisible, visible ? 1 : 0, 0);
    }
}

void SpouseWardrobeOverlay::finish_hotkey_capture() noexcept {
    capture_hotkey_slot_.store(-1, std::memory_order_release);
    live_capture_mods_.store(0u, std::memory_order_release);
    HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
    if (h != nullptr && visible_.load(std::memory_order_acquire)) {
        PostMessageW(h, kMsgRepaint, 0, 0);
    }
}

void SpouseWardrobeOverlay::set_live_capture_mods(uint32_t mods) noexcept {
    const uint32_t prev = live_capture_mods_.exchange(mods, std::memory_order_acq_rel);
    if (prev != mods) {
        HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
        if (h != nullptr && visible_.load(std::memory_order_acquire)) {
            PostMessageW(h, kMsgRepaint, 0, 0);
        }
    }
}

void SpouseWardrobeOverlay::update_snapshot(const WardrobeUiSnapshot& snap) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        bool has_pending_aura_cmd = false;
        for (const auto& cmd : pending_cmds_) {
            if (cmd.kind == WardrobeUiCommand::Kind::AuraUpdateLayer ||
                cmd.kind == WardrobeUiCommand::Kind::AuraBlacklistKey ||
                cmd.kind == WardrobeUiCommand::Kind::AuraResetLayer ||
                cmd.kind == WardrobeUiCommand::Kind::AuraResetSchool ||
                cmd.kind == WardrobeUiCommand::Kind::AuraDetachAll) {
                has_pending_aura_cmd = true;
                break;
            }
        }
        const bool keep_local_aura = aura_edit_in_progress_.load(std::memory_order_acquire) || has_pending_aura_cmd;
        const auto saved_profiles = snap_.config.aura_profiles;
        const auto saved_blacklist = snap_.config.aura_blacklisted_keys;
        snap_ = snap;
        if (keep_local_aura) {
            snap_.config.aura_profiles = saved_profiles;
            snap_.config.aura_blacklisted_keys = saved_blacklist;
        }
    }
    snapshot_dirty_.store(true, std::memory_order_release);
    HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
    if (h != nullptr && visible_.load(std::memory_order_acquire)) {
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
    if (self) self->run_ui_loop();
    return 0;
}

void SpouseWardrobeOverlay::set_lang_dir(const std::wstring& lang_dir) {
    std::lock_guard<std::mutex> lock(mutex_);
    lang_dir_ = lang_dir;
    lang_choices_ = scan_hub_languages(lang_dir_, true);
}

void SpouseWardrobeOverlay::recreate_text_formats(const std::string& lang_code) noexcept {
    auto* dw = reinterpret_cast<IDWriteFactory*>(dwrite_factory_);
    if (!dw) {
        return;
    }
    auto rel = [](void*& p) {
        if (p) {
            reinterpret_cast<IUnknown*>(p)->Release();
            p = nullptr;
        }
    };
    rel(tf_serif_title_);
    rel(tf_serif_sub_);
    rel(tf_bold_);
    rel(tf_norm_);
    rel(tf_small_);
    rel(tf_tiny_);

    const std::string norm = normalize_language_code(lang_code);
    const bool is_zh = (norm == "zh" || norm.rfind("zh-", 0) == 0);
    const bool is_ja = (norm == "ja" || norm.rfind("ja-", 0) == 0);
    const bool is_ko = (norm == "ko" || norm.rfind("ko-", 0) == 0);
    const bool is_cjk = (is_zh || is_ja || is_ko);
    const wchar_t* title_face = is_zh ? L"Microsoft YaHei UI"
        : (is_ja ? L"Yu Gothic UI" : (is_ko ? L"Malgun Gothic" : L"Georgia"));
    const wchar_t* body_face = is_zh ? L"Microsoft YaHei UI"
        : (is_ja ? L"Yu Gothic UI" : (is_ko ? L"Malgun Gothic" : L"Segoe UI"));
    const wchar_t* locale = is_zh ? L"zh-cn" : (is_ja ? L"ja-jp" : (is_ko ? L"ko-kr" : L"en-us"));

    auto make_fmt = [&](const wchar_t* family, DWRITE_FONT_WEIGHT weight, float sz) -> IDWriteTextFormat* {
        IDWriteTextFormat* tf = nullptr;
        if (SUCCEEDED(dw->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL, sz, locale, &tf)) && tf) {
            tf->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            tf->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            DWRITE_TRIMMING trim{};
            trim.granularity = DWRITE_TRIMMING_GRANULARITY_CHARACTER;
            IDWriteInlineObject* ellip = nullptr;
            if (SUCCEEDED(dw->CreateEllipsisTrimmingSign(tf, &ellip)) && ellip) {
                tf->SetTrimming(&trim, ellip);
                ellip->Release();
            }
        }
        return tf;
    };
    tf_serif_title_ = make_fmt(title_face, is_cjk ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL, is_cjk ? 16.5f : 18.0f);
    tf_serif_sub_   = make_fmt(title_face, is_cjk ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL, is_cjk ? 14.0f : 14.5f);
    tf_bold_        = make_fmt(body_face,  DWRITE_FONT_WEIGHT_SEMI_BOLD, 13.0f);
    tf_norm_        = make_fmt(body_face,  DWRITE_FONT_WEIGHT_NORMAL, 12.5f);
    tf_small_       = make_fmt(body_face,  DWRITE_FONT_WEIGHT_NORMAL, 11.0f);
    tf_tiny_        = make_fmt(body_face,  DWRITE_FONT_WEIGHT_SEMI_BOLD, 10.0f);
}

std::wstring SpouseWardrobeOverlay::current_language_display_label(const std::string& lang_code) const {
    const std::string norm = normalize_language_code(lang_code);
    for (const auto& ch : lang_choices_) {
        if (ch.code == norm) {
            return ch.display_name;
        }
    }
    return language_code_display_label(norm.empty() ? "en" : norm);
}

void SpouseWardrobeOverlay::sync_language_and_fonts(const std::string& lang_code) {
    std::string norm = normalize_language_code(lang_code);
    if (norm.empty()) {
        norm = "en";
    }
    if (lang_initialized_ && norm == applied_lang_code_) {
        return;
    }
    applied_lang_code_ = norm;
    lang_initialized_ = true;
    active_lang_file_path_.clear();
    lang_mtime_raw_ = 0u;

    if (norm == "en" || norm == "de") {
        lang_.load_builtin(norm);
    } else {
        std::wstring file_path;
        for (const auto& ch : lang_choices_) {
            if (ch.code == norm && !ch.file_path.empty()) {
                file_path = ch.file_path;
                break;
            }
        }
        if (file_path.empty() && !lang_dir_.empty()) {
            file_path = lang_dir_ + L"\\" + utf8_to_wide(norm) + L".ini";
        }
        if (!file_path.empty() && load_hub_lang_file(file_path, lang_)) {
            active_lang_file_path_ = file_path;
            WIN32_FILE_ATTRIBUTE_DATA fad{};
            if (GetFileAttributesExW(file_path.c_str(), GetFileExInfoStandard, &fad)) {
                lang_mtime_raw_ = (static_cast<uint64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32) |
                                  static_cast<uint64_t>(fad.ftLastWriteTime.dwLowDateTime);
            }
        } else {
            lang_.load_builtin("en");
        }
    }
    recreate_text_formats(norm);
}

void SpouseWardrobeOverlay::reload_lang_if_changed(uint64_t now_ms, bool force) {
    if (!lang_initialized_ || active_lang_file_path_.empty()) {
        return;
    }
    if (!force && last_lang_check_ms_ != 0u && now_ms >= last_lang_check_ms_ && (now_ms - last_lang_check_ms_) < 2000u) {
        return;
    }
    last_lang_check_ms_ = now_ms;
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(active_lang_file_path_.c_str(), GetFileExInfoStandard, &fad)) {
        return;
    }
    const uint64_t cur_mtime = (static_cast<uint64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32) |
                               static_cast<uint64_t>(fad.ftLastWriteTime.dwLowDateTime);
    if (!force && cur_mtime == lang_mtime_raw_) {
        return;
    }
    HubLangTable fresh{};
    if (load_hub_lang_file(active_lang_file_path_, fresh)) {
        lang_ = std::move(fresh);
        lang_mtime_raw_ = cur_mtime;
        if (visible_.load(std::memory_order_acquire)) {
            handle_paint();
        }
    }
}

const wchar_t* SpouseWardrobeOverlay::tr(const char* key, const wchar_t* fallback) const noexcept {
    return lang_.tr(key, fallback);
}

const wchar_t* SpouseWardrobeOverlay::translated_slot_label(WardrobeSlot s) const noexcept {
    switch (s) {
        case WardrobeSlot::UpperBody: return tr("slot_top", L"Top");
        case WardrobeSlot::LowerBody: return tr("slot_legs", L"Legs");
        case WardrobeSlot::Gloves: return tr("slot_gloves", L"Gloves");
        case WardrobeSlot::Boots: return tr("slot_boots", L"Boots");
        case WardrobeSlot::Helm: return tr("slot_head", L"Head");
        case WardrobeSlot::Cloak: return tr("slot_cloak", L"Cloak");
        case WardrobeSlot::Jacket: return tr("slot_jacket", L"Jacket");
        case WardrobeSlot::Vest: return tr("slot_vest", L"Vest");
        case WardrobeSlot::Shoulder: return tr("slot_shoulder", L"Shldr");
        case WardrobeSlot::Belt: return tr("slot_belt", L"Belt");
        case WardrobeSlot::Mask: return tr("slot_mask", L"Mask");
        case WardrobeSlot::Accessory: return tr("slot_acc", L"Acc");
        case WardrobeSlot::Earring: return tr("slot_ear", L"Ear");
        case WardrobeSlot::Underwear: return tr("slot_under", L"Under");
        case WardrobeSlot::Hair: return tr("slot_hair", L"Hair");
        default: return tr("slot_part", L"Part");
    }
}

float SpouseWardrobeOverlay::resolve_ui_scale(uint32_t ui_scale_percent) const noexcept {
    int raw_dpi = 96;
    int game_h = 1080;
    HWND game = find_game_window();
    if (game) {
        using FnGetDpiForWindow = UINT(WINAPI*)(HWND);
        static FnGetDpiForWindow fn_dpi = []() -> FnGetDpiForWindow {
            HMODULE u32 = GetModuleHandleW(L"user32.dll");
            return u32 ? reinterpret_cast<FnGetDpiForWindow>(GetProcAddress(u32, "GetDpiForWindow")) : nullptr;
        }();
        if (fn_dpi) {
            const UINT d = fn_dpi(game);
            if (d >= 72u && d <= 480u) {
                raw_dpi = static_cast<int>(d);
            }
        }
        RECT rc{};
        if (GetWindowRect(game, &rc)) {
            const int gh = rc.bottom - rc.top;
            if (gh >= 480) {
                game_h = gh;
            }
        }
    }
    return compute_effective_ui_scale(ui_scale_percent, raw_dpi, game_h);
}

void SpouseWardrobeOverlay::sync_window_scale(uint32_t ui_scale_percent) {
    const float next_scale = resolve_ui_scale(ui_scale_percent);
    const int next_w = std::max(320, static_cast<int>(std::lround(static_cast<float>(kWinW) * next_scale)));
    const int next_h = std::max(380, static_cast<int>(std::lround(static_cast<float>(kWinH) * next_scale)));
    if (next_w == phys_win_w_ && next_h == phys_win_h_ && std::fabs(next_scale - ui_scale_) < 0.001f) {
        return;
    }
    ui_scale_ = next_scale;
    phys_win_w_ = next_w;
    phys_win_h_ = next_h;
    HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
    if (!h || !IsWindow(h)) {
        return;
    }
    if (user_positioned_) {
        SetWindowPos(h, HWND_TOPMOST, 0, 0, phys_win_w_, phys_win_h_, SWP_NOMOVE | SWP_NOACTIVATE);
    } else {
        position_window();
    }
}

void SpouseWardrobeOverlay::position_window() {
    HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
    if (!h) return;
    HWND game = find_game_window();
    int x = 36;
    int y = 72;
    if (game) {
        RECT rc{};
        if (GetWindowRect(game, &rc)) {
            const int gh = rc.bottom - rc.top;
            x = rc.left + 32;
            y = rc.top + std::max(32, (gh - phys_win_h_) / 2);
        }
    }
    SetWindowPos(h, HWND_TOPMOST, x, y, phys_win_w_, phys_win_h_, SWP_NOACTIVATE);
}

void SpouseWardrobeOverlay::clear_icon_cache() noexcept {
    for (auto& kv : icon_bmp_cache_) {
        if (kv.second) {
            reinterpret_cast<ID2D1Bitmap*>(kv.second)->Release();
        }
    }
    icon_bmp_cache_.clear();
}

void* SpouseWardrobeOverlay::get_or_load_d2d_icon(const std::string& icon_key, int size) {
    if (icon_key.empty() || size <= 0 || !icon_archive_.is_open() || !d2d_rt_) {
        return nullptr;
    }
    const std::string cache_key = icon_key + "#" + std::to_string(size);
    const auto it = icon_bmp_cache_.find(cache_key);
    if (it != icon_bmp_cache_.end()) {
        return it->second;
    }
    if (icon_bmp_cache_.size() >= 384u) {
        clear_icon_cache();
    }
    std::vector<uint8_t> bgra;
    if (!icon_archive_.decode_icon_bgra32(icon_key, size, bgra) || bgra.size() < static_cast<size_t>(size) * size * 4u) {
        icon_bmp_cache_[cache_key] = nullptr;
        return nullptr;
    }
    auto* rt = reinterpret_cast<ID2D1DCRenderTarget*>(d2d_rt_);
    D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    ID2D1Bitmap* bmp = nullptr;
    const HRESULT hr = rt->CreateBitmap(
        D2D1::SizeU(static_cast<UINT32>(size), static_cast<UINT32>(size)),
        bgra.data(),
        static_cast<UINT32>(size * 4),
        props,
        &bmp);
    if (FAILED(hr) || !bmp) {
        icon_bmp_cache_[cache_key] = nullptr;
        return nullptr;
    }
    icon_bmp_cache_[cache_key] = bmp;
    return bmp;
}

bool SpouseWardrobeOverlay::ensure_d2d_resources(void* hwnd_ptr) {
    HWND h = reinterpret_cast<HWND>(hwnd_ptr);
    if (!h) return false;
    if (!d2d_factory_) {
        ID2D1Factory* fac = nullptr;
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &fac)) || !fac) {
            return false;
        }
        d2d_factory_ = fac;
    }
    if (!dwrite_factory_) {
        IDWriteFactory* dw = nullptr;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown**>(&dw))) || !dw) {
            return false;
        }
        dwrite_factory_ = dw;
        recreate_text_formats(applied_lang_code_);
    }
    if (!d2d_rt_) {
        auto* fac = reinterpret_cast<ID2D1Factory*>(d2d_factory_);
        // Use ID2D1DCRenderTarget (software Direct2D + ClearType DirectWrite onto an offscreen HDC) so zero DXGI
        // swapchain is created inside CrimsonDesert.exe, preventing ReShade/RTSS/overlays from hooking our Hub window.
        ID2D1DCRenderTarget* rt = nullptr;
        D2D1_RENDER_TARGET_PROPERTIES rt_props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f,
            96.0f);
        if (FAILED(fac->CreateDCRenderTarget(&rt_props, &rt)) || !rt) {
            return false;
        }
        rt->SetDpi(96.0f, 96.0f);
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
        d2d_rt_ = rt;
    }
    return true;
}

void SpouseWardrobeOverlay::release_d2d_target_resources() noexcept {
    clear_icon_cache();
    if (d2d_rt_) {
        reinterpret_cast<ID2D1DCRenderTarget*>(d2d_rt_)->Release();
        d2d_rt_ = nullptr;
    }
}

void SpouseWardrobeOverlay::release_d2d_all_resources() noexcept {
    release_d2d_target_resources();
    auto rel = [](void*& p) {
        if (p) {
            reinterpret_cast<IUnknown*>(p)->Release();
            p = nullptr;
        }
    };
    rel(tf_serif_title_);
    rel(tf_serif_sub_);
    rel(tf_bold_);
    rel(tf_norm_);
    rel(tf_small_);
    rel(tf_tiny_);
    rel(dwrite_factory_);
    rel(d2d_factory_);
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
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
        kWardrobeWndClass,
        L"Nax-SpouseJobs Hub",
        WS_POPUP,
        40, 80, kWinW, kWinH,
        nullptr, nullptr, hinst, this);
    if (!h) {
        return;
    }
    // Crisp ~92% translucent obsidian glass over the live 3D game world.
    SetLayeredWindowAttributes(h, 0, 236, LWA_ALPHA);
    hwnd_.store(h, std::memory_order_release);

    const std::wstring game_root = detect_game_root_from_exe();
    if (!game_root.empty()) {
        icon_archive_.open_from_game_root(game_root);
    }

    ensure_d2d_resources(h);
    SetTimer(h, kTimerGuardId, 150, nullptr);
    position_window();
    if (visible_.load(std::memory_order_acquire)) {
        PostMessageW(h, kMsgSetVisible, 1, 0);
    }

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
                    uint32_t cur_scale_pct = 0u;
                    std::wstring dir_copy;
                    {
                        std::lock_guard<std::mutex> lock(mutex_);
                        cur_scale_pct = snap_.config.ui_scale_percent;
                        dir_copy = lang_dir_;
                    }
                    if (!dir_copy.empty()) {
                        lang_choices_ = scan_hub_languages(dir_copy, true);
                    }
                    sync_window_scale(cur_scale_pct);
                    if (!user_positioned_) {
                        position_window();
                    }
                    ClipCursor(nullptr);
                    ShowWindow(h, SW_SHOW);
                    SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
                    SetForegroundWindow(h);
                    SetFocus(h);
                    handle_paint();
                } else {
                    const bool was_dragging_aura = (dragging_aura_slider_ >= 0);
                    dragging_aura_slider_ = -1;
                    if (dragging_scroll_ || dragging_window_ || was_dragging_aura) {
                        dragging_scroll_ = false;
                        dragging_window_ = false;
                        ReleaseCapture();
                    }
                    if (was_dragging_aura) {
                        emit_aura_layer_update(false);
                    } else {
                        flush_aura_debounce_if_due(GetTickCount64(), true);
                    }
                    aura_key_focused_ = false;
                    set_search_focused(false);
                    hover_hit_idx_ = -1;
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
                const float inv = (ui_scale_ > 0.1f) ? (1.0f / ui_scale_) : 1.0f;
                const int lx = static_cast<int>(std::lround(static_cast<float>(static_cast<short>(LOWORD(msg.lParam))) * inv));
                const int ly = static_cast<int>(std::lround(static_cast<float>(static_cast<short>(HIWORD(msg.lParam))) * inv));
                handle_lbutton_down(lx, ly);
                continue;
            }
            if (msg.message == WM_MOUSEMOVE) {
                const float inv = (ui_scale_ > 0.1f) ? (1.0f / ui_scale_) : 1.0f;
                const int lx = static_cast<int>(std::lround(static_cast<float>(static_cast<short>(LOWORD(msg.lParam))) * inv));
                const int ly = static_cast<int>(std::lround(static_cast<float>(static_cast<short>(HIWORD(msg.lParam))) * inv));
                handle_mouse_move(lx, ly);
                continue;
            }
            if (msg.message == WM_MOUSELEAVE) {
                handle_mouse_leave();
                continue;
            }
            if (msg.message == WM_LBUTTONUP) {
                handle_lbutton_up();
                continue;
            }
            if (msg.message == WM_CAPTURECHANGED) {
                dragging_window_ = false;
                dragging_scroll_ = false;
                if (dragging_aura_slider_ >= 0) {
                    dragging_aura_slider_ = -1;
                    emit_aura_layer_update(false);
                }
                continue;
            }
            if (msg.message == WM_MOUSEWHEEL) {
                handle_mouse_wheel(GET_WHEEL_DELTA_WPARAM(msg.wParam));
                continue;
            }
            if (msg.message == WM_CHAR) {
                handle_char(static_cast<wchar_t>(msg.wParam));
                continue;
            }
            if (msg.message == WM_KEYDOWN) {
                handle_keydown(static_cast<unsigned int>(msg.wParam));
                // Always run TranslateMessage so WM_KEYDOWN translates into WM_CHAR for typing in the search bar.
                TranslateMessage(&msg);
                continue;
            }
            if (msg.message == WM_TIMER && msg.wParam == kTimerGuardId) {
                const uint64_t now_t_ms = GetTickCount64();
                flush_aura_debounce_if_due(now_t_ms, false);
                reload_lang_if_changed(now_t_ms, false);
                if (visible_.load(std::memory_order_acquire)) {
                    if (!is_process_foreground()) {
                        const bool was_dragging_aura = (dragging_aura_slider_ >= 0);
                        dragging_aura_slider_ = -1;
                        if (dragging_window_ || dragging_scroll_ || was_dragging_aura) {
                            dragging_window_ = false;
                            dragging_scroll_ = false;
                            ReleaseCapture();
                        }
                        if (was_dragging_aura) {
                            emit_aura_layer_update(false);
                        } else {
                            flush_aura_debounce_if_due(now_t_ms, true);
                        }
                        capture_hotkey_slot_.store(-1, std::memory_order_release);
                        visible_.store(false, std::memory_order_release);
                        aura_key_focused_ = false;
                        set_search_focused(false);
                        hover_hit_idx_ = -1;
                        if (IsWindowVisible(h)) ShowWindow(h, SW_HIDE);
                    } else if (IsWindowVisible(h) && !toast_text_.empty() && now_t_ms >= toast_until_ms_) {
                        toast_text_.clear();
                        handle_paint();
                    }
                } else if (IsWindowVisible(h)) {
                    ShowWindow(h, SW_HIDE);
                }
                continue;
            }
            if (msg.message == WM_CLOSE) {
                if (stop_requested_.load(std::memory_order_acquire)) {
                    DestroyWindow(h);
                    break;
                }
                set_visible(false);
                continue;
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
    release_d2d_all_resources();
    UnregisterClassW(kWardrobeWndClass, hinst);
}

void SpouseWardrobeOverlay::show_toast(const std::wstring& msg, bool warn) noexcept {
    toast_text_ = msg;
    toast_is_warn_ = warn;
    toast_until_ms_ = GetTickCount64() + 2600u;
}

void SpouseWardrobeOverlay::step_slot_item(int delta) {
    bool blocked_audio = false;
    std::wstring chosen_lbl;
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
            const int row = next_idx / kGridCols;
            if (row < scroll_offset_) scroll_offset_ = row;
            else if (row >= scroll_offset_ + kGridRows) scroll_offset_ = std::max(0, row - kGridRows + 1);
            const auto& it = items[static_cast<size_t>(next_idx)];
            chosen_lbl = utf8_to_wide(it.label);
            snap_.active_preset.slots[sidx] = WardrobeSlotChoice{WardrobeSlotMode::Custom, it.name};
            WardrobeUiCommand cmd{};
            cmd.kind = WardrobeUiCommand::Kind::SelectPart;
            cmd.slot = selected_slot_;
            cmd.part_name = it.name;
            if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
        }
    }
    if (!chosen_lbl.empty()) show_toast(L"Equipped " + chosen_lbl, false);
    else {
        show_toast(L"Stand near your spouse or click Summon to Me first", true);
        if (blocked_audio) nax::play_ui_sound_async(nax::UiSoundKind::ToggleOff);
    }
    handle_paint();
}

void SpouseWardrobeOverlay::pick_random_slot_item() {
    bool blocked_audio = false;
    std::wstring chosen_lbl;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!can_edit_wardrobe_locked(snap_)) {
            blocked_audio = snap_.config.audio_feedback;
        } else {
            const size_t sidx = static_cast<size_t>(selected_slot_);
            const auto& items = snap_.items_by_slot[sidx];
            if (items.empty()) return;
            const auto filtered = build_filtered_indices(items);
            if (filtered.empty()) return;
            rng_state_ ^= rng_state_ << 13;
            rng_state_ ^= rng_state_ >> 17;
            rng_state_ ^= rng_state_ << 5;
            const int fidx = static_cast<int>(rng_state_ % filtered.size());
            const int idx = filtered[static_cast<size_t>(fidx)];
            const int total_rows = (static_cast<int>(filtered.size()) + kGridCols - 1) / kGridCols;
            scroll_offset_ = std::clamp(fidx / kGridCols - 1, 0, std::max(0, total_rows - kGridRows));
            const auto& it = items[static_cast<size_t>(idx)];
            chosen_lbl = utf8_to_wide(it.label);
            snap_.active_preset.slots[sidx] = WardrobeSlotChoice{WardrobeSlotMode::Custom, it.name};
            WardrobeUiCommand cmd{};
            cmd.kind = WardrobeUiCommand::Kind::SelectPart;
            cmd.slot = selected_slot_;
            cmd.part_name = it.name;
            if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
        }
    }
    if (!chosen_lbl.empty()) {
        show_toast(L"Equipped " + chosen_lbl, false);
        nax::play_ui_sound_async(nax::UiSoundKind::ToggleOn);
    } else {
        show_toast(L"Stand near your spouse or click Summon to Me first", true);
        if (blocked_audio) nax::play_ui_sound_async(nax::UiSoundKind::ToggleOff);
    }
    handle_paint();
}

void SpouseWardrobeOverlay::apply_toggle_chip(int toggle_id) {
    bool audio = true;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!apply_hub_toggle_field(snap_.config, toggle_id)) return;
        audio = snap_.config.audio_feedback;
        WardrobeUiCommand cmd{};
        cmd.kind = WardrobeUiCommand::Kind::ToggleConfigField;
        cmd.field_id = toggle_id;
        if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
    }
    if (audio) nax::play_ui_sound_async(nax::UiSoundKind::ToggleOn);
    handle_paint();
}

void SpouseWardrobeOverlay::apply_stepper(int stepper_id, int delta) {
    bool audio = true;
    if (stepper_id == 15) {
        if (lang_choices_.empty()) {
            lang_choices_ = scan_hub_languages(lang_dir_, true);
        }
        const int count = static_cast<int>(lang_choices_.size());
        if (count <= 0) return;
        const int sign = (delta >= 0) ? 1 : -1;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const std::string cur = normalize_language_code(snap_.config.language_code);
            int cur_idx = 0;
            for (int i = 0; i < count; ++i) {
                if (lang_choices_[static_cast<size_t>(i)].code == cur) {
                    cur_idx = i;
                    break;
                }
            }
            const int next_idx = (cur_idx + sign + count) % count;
            const std::string next_code = lang_choices_[static_cast<size_t>(next_idx)].code;
            snap_.config.language_code = next_code;
            audio = snap_.config.audio_feedback;
            WardrobeUiCommand cmd{};
            cmd.kind = WardrobeUiCommand::Kind::SetLanguageCode;
            cmd.part_name = next_code;
            if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
        }
        if (audio) nax::play_ui_sound_async(nax::UiSoundKind::ActionSweep);
        handle_paint();
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!apply_hub_step_field(snap_.config, stepper_id, delta)) return;
        if (stepper_id == 9 && snap_.has_live_spouse) {
            const WitchSchool base_school = snap_.spouse_is_witch ? snap_.spouse_native_school : WitchSchool::None;
            const WitchSchool eff_school = resolve_effective_witch_school(base_school, snap_.config.witch_school_override);
            snap_.spouse_native_school = eff_school;
            snap_.loadout_stats = compute_companion_loadout_stats(snap_.config, eff_school);
        }
        audio = snap_.config.audio_feedback;
        WardrobeUiCommand cmd{};
        cmd.kind = WardrobeUiCommand::Kind::StepConfigField;
        cmd.field_id = stepper_id;
        cmd.step_delta = (delta > 0) ? 1 : -1;
        if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
    }
    if (audio) nax::play_ui_sound_async(nax::UiSoundKind::ActionSweep);
    handle_paint();
}

void SpouseWardrobeOverlay::set_search_focused(bool focused) noexcept {
    search_focused_ = focused;
    search_focused_atomic_.store(focused || aura_key_focused_, std::memory_order_release);
}

void SpouseWardrobeOverlay::sync_aura_key_input_from_snap() {
    uint32_t k = 0u;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const int s = std::clamp(aura_school_idx_, 0, static_cast<int>(kAuraSchoolCount) - 1);
        const int l = std::clamp(aura_layer_idx_, 0, static_cast<int>(kAuraLayerCount) - 1);
        k = snap_.config.aura_profiles[static_cast<size_t>(s)].layers[static_cast<size_t>(l)].effect_key;
    }
    aura_key_input_ = std::to_string(k);
}

void SpouseWardrobeOverlay::emit_aura_layer_update(bool save_ini) {
    aura_debounce_pending_ = false;
    aura_debounce_due_ms_ = 0u;
    std::lock_guard<std::mutex> lock(mutex_);
    const int s = std::clamp(aura_school_idx_, 0, static_cast<int>(kAuraSchoolCount) - 1);
    const int l = std::clamp(aura_layer_idx_, 0, static_cast<int>(kAuraLayerCount) - 1);
    WardrobeUiCommand cmd{};
    cmd.kind = WardrobeUiCommand::Kind::AuraUpdateLayer;
    cmd.aura_school_idx = static_cast<uint8_t>(s);
    cmd.aura_layer_idx = static_cast<uint8_t>(l);
    cmd.aura_save_ini = save_ini;
    cmd.aura_layer_cfg = clamp_aura_layer_config(
        snap_.config.aura_profiles[static_cast<size_t>(s)].layers[static_cast<size_t>(l)]);
    snap_.config.aura_profiles[static_cast<size_t>(s)].layers[static_cast<size_t>(l)] = cmd.aura_layer_cfg;
    if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
    aura_edit_in_progress_.store(dragging_aura_slider_ >= 0, std::memory_order_release);
}

void SpouseWardrobeOverlay::schedule_aura_debounce() noexcept {
    aura_debounce_pending_ = true;
    aura_debounce_due_ms_ = GetTickCount64() + 200u;
    aura_edit_in_progress_.store(true, std::memory_order_release);
}

void SpouseWardrobeOverlay::flush_aura_debounce_if_due(uint64_t now_ms, bool force) {
    if (!aura_debounce_pending_) return;
    if (!force && now_ms < aura_debounce_due_ms_) return;
    emit_aura_layer_update(false);
}

void SpouseWardrobeOverlay::apply_aura_slider_at_x(int slider_idx, int x) {
    if (slider_idx < 0 || slider_idx >= 4) return;
    const int l_px = aura_slider_left_[slider_idx];
    const int r_px = aura_slider_right_[slider_idx];
    if (r_px <= l_px) return;
    const float t = std::clamp(static_cast<float>(x - l_px) / static_cast<float>(r_px - l_px), 0.0f, 1.0f);
    std::lock_guard<std::mutex> lock(mutex_);
    const int s = std::clamp(aura_school_idx_, 0, static_cast<int>(kAuraSchoolCount) - 1);
    const int l = std::clamp(aura_layer_idx_, 0, static_cast<int>(kAuraLayerCount) - 1);
    auto& lc = snap_.config.aura_profiles[static_cast<size_t>(s)].layers[static_cast<size_t>(l)];
    if (slider_idx == 0) {
        const float v = -1.00f + t * 2.00f;
        lc.offset_x = std::round(v * 50.0f) / 50.0f;
    } else if (slider_idx == 1) {
        const float v = -0.50f + t * 2.00f;
        lc.offset_y = std::round(v * 50.0f) / 50.0f;
    } else if (slider_idx == 2) {
        const float v = -1.00f + t * 2.00f;
        lc.offset_z = std::round(v * 50.0f) / 50.0f;
    } else if (slider_idx == 3) {
        const int v = static_cast<int>(std::round((5.0f + t * 195.0f) / 5.0f)) * 5;
        lc.scale_pct = static_cast<uint32_t>(std::clamp(v, 5, 200));
    }
    lc = clamp_aura_layer_config(lc);
}

bool SpouseWardrobeOverlay::resolve_item_icon(
    const WardrobeUiItem& item,
    WardrobeSlot slot,
    std::string& out_key,
    bool& out_exact) const {
    if (!item.icon_key.empty() && icon_archive_.has_icon_key(item.icon_key)) {
        out_key = item.icon_key;
        out_exact = true;
        return true;
    }
    return icon_archive_.resolve_icon_for_part(item.name, slot, out_key, out_exact);
}

bool SpouseWardrobeOverlay::resolve_gear_icon(const GearUiItem& item, std::string& out_key) const {
    out_key.clear();
    if (!icon_archive_.is_open()) {
        return false;
    }
    if (!item.icon_key.empty() && icon_archive_.has_icon_key(item.icon_key)) {
        out_key = item.icon_key;
        return true;
    }
    if (!item.internal_name.empty()) {
        std::string low = item.internal_name;
        for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const std::string prefixes[2] = {"itemicon_", "cd_itemicon_"};
        for (const std::string& pfx : prefixes) {
            const std::string direct = pfx + low;
            if (icon_archive_.has_icon_key(direct)) {
                out_key = direct;
                return true;
            }
            // Strip trailing tier/variant suffix (_i, _ii, _iii, _iv, _v, _vi, _vii, _viii, _01, _02, etc.)
            const size_t us = low.rfind('_');
            if (us != std::string::npos && us >= 4u) {
                const std::string base = pfx + low.substr(0, us);
                if (icon_archive_.has_icon_key(base)) {
                    out_key = base;
                    return true;
                }
            }
        }
    }
    // Clean category fallback icon so Gear cards never show a leather glove for weapons.
    if (selected_gear_cat_ == GearCategory::Weapon) {
        return false;
    }
    WardrobeSlot fallback_slot = WardrobeSlot::UpperBody;
    switch (selected_gear_cat_) {
        case GearCategory::Offhand: fallback_slot = WardrobeSlot::Cloak; break;
        case GearCategory::Armor: fallback_slot = WardrobeSlot::UpperBody; break;
        case GearCategory::Accessory: fallback_slot = WardrobeSlot::Accessory; break;
        default: return false;
    }
    return icon_archive_.resolve_slot_category_icon(fallback_slot, out_key);
}

std::vector<int> SpouseWardrobeOverlay::build_filtered_indices(const std::vector<WardrobeUiItem>& items) const {
    std::vector<int> with_preview;
    std::vector<int> without_preview;
    with_preview.reserve(items.size());
    without_preview.reserve(items.size());

    auto to_low = [](std::string_view sv) {
        std::string r(sv.size(), '\0');
        for (size_t i = 0; i < sv.size(); ++i) {
            r[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(sv[i])));
        }
        return r;
    };
    const std::string needle = search_query_.empty() ? std::string() : to_low(search_query_);

    std::vector<int> beauty_first;
    beauty_first.reserve(12);
    std::string resolved_key;
    bool exact = false;
    for (size_t i = 0; i < items.size(); ++i) {
        if (!needle.empty() &&
            to_low(items[i].label).find(needle) == std::string::npos &&
            to_low(items[i].name).find(needle) == std::string::npos &&
            to_low(items[i].icon_key).find(needle) == std::string::npos) {
            continue;
        }
        const bool is_beauty = (items[i].label.find("[Beauty]") != std::string::npos);
        exact = false;
        resolve_item_icon(items[i], selected_slot_, resolved_key, exact);
        if (is_beauty) {
            beauty_first.push_back(static_cast<int>(i));
        } else if (exact) {
            with_preview.push_back(static_cast<int>(i));
        } else {
            without_preview.push_back(static_cast<int>(i));
        }
    }
    if (!beauty_first.empty()) {
        with_preview.insert(with_preview.begin(), beauty_first.begin(), beauty_first.end());
    }
    if (previews_only_) {
        if (!with_preview.empty() || !needle.empty()) {
            return with_preview;
        }
        // Graceful fallback when a slot has zero 2D icons in the game archive so it never opens empty.
        return without_preview;
    }
    // Always sort real 2D preview icons first so matching clothing previews appear immediately at the top.
    with_preview.insert(with_preview.end(), without_preview.begin(), without_preview.end());
    return with_preview;
}

void SpouseWardrobeOverlay::handle_char(wchar_t ch) {
    const auto cur_tab = static_cast<HubTab>(active_tab_.load(std::memory_order_acquire));
    if (cur_tab == HubTab::Aura && aura_key_focused_) {
        if (ch >= L'0' && ch <= L'9' && aura_key_input_.size() < 8u) {
            aura_key_input_.push_back(static_cast<char>(ch));
            handle_paint();
        }
        return;
    }
    if (!search_focused_ || (cur_tab != HubTab::Wardrobe && cur_tab != HubTab::Gear)) {
        return;
    }
    std::string& q = (cur_tab == HubTab::Gear) ? gear_search_query_ : search_query_;
    int& sc = (cur_tab == HubTab::Gear) ? gear_scroll_offset_ : scroll_offset_;
    if (ch >= 0x20 && ch <= 0x7E && q.size() < 40u) {
        q.push_back(static_cast<char>(ch));
        sc = 0;
        handle_paint();
    }
}

void SpouseWardrobeOverlay::handle_keydown(unsigned int vk) {
    const auto cur_tab = static_cast<HubTab>(active_tab_.load(std::memory_order_acquire));
    if (cur_tab == HubTab::Aura && aura_key_focused_) {
        if (vk == VK_BACK) {
            if (!aura_key_input_.empty()) {
                aura_key_input_.pop_back();
                handle_paint();
            }
        } else if (vk == VK_DELETE) {
            aura_key_input_.clear();
            handle_paint();
        } else if (vk == VK_ESCAPE) {
            aura_key_focused_ = false;
            search_focused_atomic_.store(search_focused_, std::memory_order_release);
            sync_aura_key_input_from_snap();
            handle_paint();
        } else if (vk == VK_RETURN) {
            aura_key_focused_ = false;
            search_focused_atomic_.store(search_focused_, std::memory_order_release);
            uint32_t parsed_k = 0u;
            if (!aura_key_input_.empty()) {
                parsed_k = static_cast<uint32_t>(std::strtoull(aura_key_input_.c_str(), nullptr, 10));
            }
            bool blocked = false;
            bool unknown_key = false;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (parsed_k != 0u && is_aura_effect_blacklisted(parsed_k, snap_.config.aura_blacklisted_keys)) {
                    blocked = true;
                } else if (parsed_k != 0u && !snap_.valid_effect_keys.empty() &&
                           !std::binary_search(snap_.valid_effect_keys.begin(), snap_.valid_effect_keys.end(), parsed_k)) {
                    unknown_key = true;
                } else {
                    const int s = std::clamp(aura_school_idx_, 0, static_cast<int>(kAuraSchoolCount) - 1);
                    const int l = std::clamp(aura_layer_idx_, 0, static_cast<int>(kAuraLayerCount) - 1);
                    snap_.config.aura_profiles[static_cast<size_t>(s)].layers[static_cast<size_t>(l)].effect_key = parsed_k;
                }
            }
            if (blocked) {
                show_toast(L"Key is blacklisted - choose another EffectInfo ID", true);
                sync_aura_key_input_from_snap();
            } else if (unknown_key) {
                show_toast(L"Key " + std::to_wstring(parsed_k) + L" not found in EffectInfo table", true);
                sync_aura_key_input_from_snap();
            } else {
                emit_aura_layer_update(false);
                show_toast(parsed_k == 0u ? L"Disabled aura layer (key 0)" : (L"Applied EffectInfo key " + std::to_wstring(parsed_k)), false);
            }
            handle_paint();
        }
        return;
    }
    if (!search_focused_ || (cur_tab != HubTab::Wardrobe && cur_tab != HubTab::Gear)) {
        return;
    }
    std::string& q = (cur_tab == HubTab::Gear) ? gear_search_query_ : search_query_;
    int& sc = (cur_tab == HubTab::Gear) ? gear_scroll_offset_ : scroll_offset_;
    const bool ctrl_held = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (ctrl_held && vk == 'V') {
        HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
        if (OpenClipboard(h)) {
            HANDLE hdata = GetClipboardData(CF_UNICODETEXT);
            if (hdata) {
                const wchar_t* wtxt = static_cast<const wchar_t*>(GlobalLock(hdata));
                if (wtxt) {
                    bool changed = false;
                    for (const wchar_t* p = wtxt; *p != L'\0' && q.size() < 40u; ++p) {
                        if (*p >= 0x20 && *p <= 0x7E) {
                            q.push_back(static_cast<char>(*p));
                            changed = true;
                        }
                    }
                    GlobalUnlock(hdata);
                    if (changed) {
                        sc = 0;
                        handle_paint();
                    }
                }
            }
            CloseClipboard();
        }
        return;
    }
    if (ctrl_held && (vk == 'C' || vk == 'X')) {
        if (!q.empty()) {
            HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
            if (OpenClipboard(h)) {
                EmptyClipboard();
                const std::wstring wq = utf8_to_wide(q);
                const size_t bytes = (wq.size() + 1u) * sizeof(wchar_t);
                HGLOBAL hmem = GlobalAlloc(GMEM_MOVEABLE, bytes);
                if (hmem) {
                    void* dst = GlobalLock(hmem);
                    if (dst) {
                        std::memcpy(dst, wq.c_str(), bytes);
                        GlobalUnlock(hmem);
                        if (!SetClipboardData(CF_UNICODETEXT, hmem)) {
                            GlobalFree(hmem);
                        }
                    } else {
                        GlobalFree(hmem);
                    }
                }
                CloseClipboard();
            }
            if (vk == 'X') {
                q.clear();
                sc = 0;
                handle_paint();
            }
        }
        return;
    }
    if (vk == VK_BACK) {
        if (!q.empty()) {
            q.pop_back();
            sc = 0;
            handle_paint();
        }
    } else if (vk == VK_DELETE) {
        if (!q.empty()) {
            q.clear();
            sc = 0;
            handle_paint();
        }
    } else if (vk == VK_RETURN) {
        set_search_focused(false);
        handle_paint();
    } else if (vk == VK_ESCAPE) {
        if (!q.empty()) {
            q.clear();
            sc = 0;
        } else {
            set_search_focused(false);
        }
        handle_paint();
    }
}

void SpouseWardrobeOverlay::handle_mouse_move(int x, int y) {
    HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
    if (!mouse_tracking_ && h) {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = h;
        if (TrackMouseEvent(&tme)) mouse_tracking_ = true;
    }
    if (dragging_window_ && h) {
        POINT pt{};
        GetCursorPos(&pt);
        SetWindowPos(h, HWND_TOPMOST, drag_win_x_ + (pt.x - drag_start_screen_x_),
            drag_win_y_ + (pt.y - drag_start_screen_y_), 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        user_positioned_ = true;
        return;
    }
    if (dragging_aura_slider_ >= 0) {
        // Pure visual drag update only: never respawn VFX per frame while dragging; commit on mouse-up.
        apply_aura_slider_at_x(dragging_aura_slider_, x);
        handle_paint();
        return;
    }
    if (dragging_scroll_) {
        const auto cur_tab = static_cast<HubTab>(active_tab_.load(std::memory_order_acquire));
        const int max_scroll = (cur_tab == HubTab::Wardrobe)
            ? std::max(0, (last_filtered_count_ + kGridCols - 1) / kGridCols - kGridRows)
            : ((cur_tab == HubTab::Gear)
                ? std::max(0, last_filtered_count_ - 5)
                : std::max(0, kSettingsItemCount - kSettingsVisibleRows));
        const int travel = std::max(1, (scroll_track_bot_ - scroll_track_top_) - scroll_thumb_h_);
        const int rel = std::clamp(y - scroll_track_top_ - scroll_drag_offset_, 0, travel);
        const int next_off = (max_scroll > 0) ? static_cast<int>((static_cast<int64_t>(rel) * max_scroll + travel / 2) / travel) : 0;
        int& target_scroll = (cur_tab == HubTab::Wardrobe) ? scroll_offset_ :
            ((cur_tab == HubTab::Gear) ? gear_scroll_offset_ : settings_scroll_);
        if (next_off != target_scroll) {
            target_scroll = std::clamp(next_off, 0, max_scroll);
            handle_paint();
        }
        return;
    }
    int new_hover = -1;
    HitRect::Kind hkind = HitRect::Kind::TitleBar;
    for (size_t i = 0; i < hit_rects_.size(); ++i) {
        const auto& hr = hit_rects_[i];
        if (x >= hr.left && x <= hr.right && y >= hr.top && y <= hr.bottom) {
            new_hover = static_cast<int>(i);
            hkind = hr.kind;
            break;
        }
    }
    if (new_hover >= 0) {
        if (hkind == HitRect::Kind::SearchBox || hkind == HitRect::Kind::AuraKeyBox) SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
        else if (hkind == HitRect::Kind::TitleBar) SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
        else SetCursor(LoadCursorW(nullptr, IDC_HAND));
    } else {
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    }
    if (new_hover != hover_hit_idx_) {
        hover_hit_idx_ = new_hover;
        handle_paint();
    }
}

void SpouseWardrobeOverlay::handle_mouse_leave() {
    mouse_tracking_ = false;
    if (hover_hit_idx_ != -1) {
        hover_hit_idx_ = -1;
        handle_paint();
    }
}

void SpouseWardrobeOverlay::handle_lbutton_up() {
    if (dragging_window_) {
        dragging_window_ = false;
        ReleaseCapture();
    }
    if (dragging_aura_slider_ >= 0) {
        dragging_aura_slider_ = -1;
        ReleaseCapture();
        // Commit detach + re-attach once on slider release.
        emit_aura_layer_update(false);
        handle_paint();
    }
    if (dragging_scroll_) {
        dragging_scroll_ = false;
        ReleaseCapture();
        handle_paint();
    }
}

void SpouseWardrobeOverlay::handle_mouse_wheel(int delta) {
    const auto cur_tab = static_cast<HubTab>(active_tab_.load(std::memory_order_acquire));
    const int step = (delta > 0) ? -2 : 2;
    if (cur_tab == HubTab::Wardrobe) {
        WardrobeUiSnapshot snap{};
        {
            std::lock_guard<std::mutex> lock(mutex_);
            snap = snap_;
        }
        const auto filtered = build_filtered_indices(snap.items_by_slot[static_cast<size_t>(selected_slot_)]);
        const int total_rows = (static_cast<int>(filtered.size()) + kGridCols - 1) / kGridCols;
        const int max_scroll = std::max(0, total_rows - kGridRows);
        scroll_offset_ = std::clamp(scroll_offset_ + step, 0, max_scroll);
        handle_paint();
    } else if (cur_tab == HubTab::Gear) {
        const int max_scroll = std::max(0, last_filtered_count_ - 5);
        gear_scroll_offset_ = std::clamp(gear_scroll_offset_ + ((delta > 0) ? -1 : 1), 0, max_scroll);
        handle_paint();
    } else if (cur_tab == HubTab::Settings) {
        const int max_scroll = std::max(0, kSettingsItemCount - kSettingsVisibleRows);
        settings_scroll_ = std::clamp(settings_scroll_ + step, 0, max_scroll);
        handle_paint();
    }
}

void SpouseWardrobeOverlay::handle_lbutton_down(int x, int y) {
    bool hit_search = false;
    bool hit_aura_key = false;
    for (const auto& hr : hit_rects_) {
        if (x < hr.left || x > hr.right || y < hr.top || y > hr.bottom) continue;
        if (hr.kind == HitRect::Kind::SearchBox) hit_search = true;
        if (hr.kind == HitRect::Kind::AuraKeyBox) hit_aura_key = true;
        if (hr.kind != HitRect::Kind::HotkeyRow && capture_hotkey_slot_.load(std::memory_order_acquire) >= 0) {
            capture_hotkey_slot_.store(-1, std::memory_order_release);
        }
        if (!hit_search && search_focused_) set_search_focused(false);
        if (!hit_aura_key && aura_key_focused_) {
            aura_key_focused_ = false;
            search_focused_atomic_.store(search_focused_, std::memory_order_release);
        }

        switch (hr.kind) {
            case HitRect::Kind::CloseBtn:
                set_visible(false);
                return;
            case HitRect::Kind::TitleBar: {
                HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
                if (h) {
                    RECT wr{};
                    if (GetWindowRect(h, &wr)) {
                        POINT pt{};
                        GetCursorPos(&pt);
                        drag_start_screen_x_ = pt.x;
                        drag_start_screen_y_ = pt.y;
                        drag_win_x_ = wr.left;
                        drag_win_y_ = wr.top;
                        dragging_window_ = true;
                        SetCapture(h);
                    }
                }
                return;
            }
            case HitRect::Kind::NavTab:
                if (hr.index >= 0 && hr.index <= 4) {
                    active_tab_.store(hr.index, std::memory_order_release);
                    hover_hit_idx_ = -1;
                    handle_paint();
                }
                return;
            case HitRect::Kind::GearCatTab:
                if (hr.index >= 0 && hr.index < static_cast<int>(kGearCategoryCount)) {
                    selected_gear_cat_ = static_cast<GearCategory>(hr.index);
                    gear_scroll_offset_ = 0;
                    handle_paint();
                }
                return;
            case HitRect::Kind::GearRow: {
                GearUiItem chosen{};
                bool ok_item = false;
                bool has_sp = false;
                bool api_ok = false;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    has_sp = snap_.has_live_spouse;
                    api_ok = snap_.equip_gear_api_ready;
                    const auto& list = snap_.gear_by_cat[static_cast<size_t>(selected_gear_cat_)];
                    if (hr.index >= 0 && hr.index < static_cast<int>(list.size())) {
                        chosen = list[static_cast<size_t>(hr.index)];
                        ok_item = true;
                        switch (selected_gear_cat_) {
                            case GearCategory::Weapon: snap_.config.spouse_weapon_item_key = chosen.item_key; break;
                            case GearCategory::Offhand: snap_.config.spouse_offhand_item_key = chosen.item_key; break;
                            case GearCategory::Armor: snap_.config.spouse_armor_item_key = chosen.item_key; break;
                            case GearCategory::Accessory: snap_.config.spouse_accessory_item_key = chosen.item_key; break;
                        }
                        snap_.loadout_stats = compute_companion_loadout_stats(
                            snap_.config, snap_.spouse_native_school);
                        WardrobeUiCommand cmd{};
                        cmd.kind = WardrobeUiCommand::Kind::EquipGearItem;
                        cmd.gear_cat = static_cast<uint8_t>(selected_gear_cat_);
                        cmd.gear_item_idx = chosen.item_idx;
                        cmd.gear_item_key = chosen.item_key;
                        if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
                    }
                }
                if (ok_item) {
                    show_toast(L"Equipped " + utf8_to_wide(chosen.label), false);
                }
                handle_paint();
                return;
            }
            case HitRect::Kind::BtnClearGearSlot: {
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    switch (selected_gear_cat_) {
                        case GearCategory::Weapon: snap_.config.spouse_weapon_item_key = 0u; break;
                        case GearCategory::Offhand: snap_.config.spouse_offhand_item_key = 0u; break;
                        case GearCategory::Armor: snap_.config.spouse_armor_item_key = 0u; break;
                        case GearCategory::Accessory: snap_.config.spouse_accessory_item_key = 0u; break;
                    }
                    snap_.loadout_stats = compute_companion_loadout_stats(
                        snap_.config, snap_.spouse_native_school);
                    WardrobeUiCommand cmd{};
                    cmd.kind = WardrobeUiCommand::Kind::ClearGearSlot;
                    cmd.gear_cat = static_cast<uint8_t>(selected_gear_cat_);
                    if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
                }
                show_toast(L"Cleared loadout slot (reverted to native defaults)", false);
                handle_paint();
                return;
            }
            case HitRect::Kind::SlotTab:
                if (hr.index >= 0 && hr.index < static_cast<int>(kWardrobeSlotCount)) {
                    selected_slot_ = static_cast<WardrobeSlot>(hr.index);
                    scroll_offset_ = 0;
                    handle_paint();
                }
                return;
            case HitRect::Kind::SearchBox:
                set_search_focused(true);
                if (HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire))) {
                    SetForegroundWindow(h);
                    SetFocus(h);
                }
                handle_paint();
                return;
            case HitRect::Kind::SearchClear: {
                const auto cur_tab = static_cast<HubTab>(active_tab_.load(std::memory_order_acquire));
                if (cur_tab == HubTab::Gear) {
                    gear_search_query_.clear();
                    gear_scroll_offset_ = 0;
                } else {
                    search_query_.clear();
                    scroll_offset_ = 0;
                }
                set_search_focused(false);
                hover_hit_idx_ = -1;
                handle_paint();
                return;
            }
            case HitRect::Kind::BtnPreviewsOnly:
                previews_only_ = !previews_only_;
                scroll_offset_ = 0;
                handle_paint();
                return;
            case HitRect::Kind::ScrollThumb:
                dragging_scroll_ = true;
                scroll_drag_offset_ = y - hr.top;
                if (HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire))) SetCapture(h);
                handle_paint();
                return;
            case HitRect::Kind::ScrollTrack: {
                const auto cur_tab = static_cast<HubTab>(active_tab_.load(std::memory_order_acquire));
                const int max_scroll = (cur_tab == HubTab::Wardrobe || cur_tab == HubTab::Gear)
                    ? std::max(0, (last_filtered_count_ + kGridCols - 1) / kGridCols - kGridRows)
                    : std::max(0, kSettingsItemCount - kSettingsVisibleRows);
                const int travel = std::max(1, (scroll_track_bot_ - scroll_track_top_) - scroll_thumb_h_);
                const int rel = std::clamp(y - scroll_track_top_ - scroll_thumb_h_ / 2, 0, travel);
                const int val = (max_scroll > 0) ? std::clamp(static_cast<int>((static_cast<int64_t>(rel) * max_scroll + travel / 2) / travel), 0, max_scroll) : 0;
                if (cur_tab == HubTab::Wardrobe) scroll_offset_ = val;
                else if (cur_tab == HubTab::Gear) gear_scroll_offset_ = val;
                else settings_scroll_ = val;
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
                bool audio = false, allowed = false;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    audio = snap_.config.audio_feedback;
                    allowed = can_edit_wardrobe_locked(snap_);
                    if (allowed) {
                        snap_.active_preset.slots[static_cast<size_t>(selected_slot_)] = WardrobeSlotChoice{WardrobeSlotMode::Hidden, {}};
                        WardrobeUiCommand cmd{};
                        cmd.kind = WardrobeUiCommand::Kind::HideSlot;
                        cmd.slot = selected_slot_;
                        if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
                    }
                }
                if (allowed) show_toast(L"Hidden " + utf8_to_wide(wardrobe_slot_display_name(selected_slot_)), false);
                else {
                    show_toast(L"Stand near your spouse or click Summon to Me first", true);
                    if (audio) nax::play_ui_sound_async(nax::UiSoundKind::ToggleOff);
                }
                handle_paint();
                return;
            }
            case HitRect::Kind::BtnResetSlot: {
                bool audio = false, allowed = false;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    audio = snap_.config.audio_feedback;
                    allowed = can_edit_wardrobe_locked(snap_);
                    if (allowed) {
                        snap_.active_preset.slots[static_cast<size_t>(selected_slot_)] = WardrobeSlotChoice{};
                        WardrobeUiCommand cmd{};
                        cmd.kind = WardrobeUiCommand::Kind::ResetSlot;
                        cmd.slot = selected_slot_;
                        if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
                    }
                }
                if (allowed) show_toast(L"Reset " + utf8_to_wide(wardrobe_slot_display_name(selected_slot_)) + L" to default", false);
                else {
                    show_toast(L"Stand near your spouse or click Summon to Me first", true);
                    if (audio) nax::play_ui_sound_async(nax::UiSoundKind::ToggleOff);
                }
                handle_paint();
                return;
            }
            case HitRect::Kind::BtnResetAll: {
                bool audio = false, allowed = false;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    audio = snap_.config.audio_feedback;
                    allowed = can_edit_wardrobe_locked(snap_);
                    if (allowed) {
                        snap_.active_preset.reset_all();
                        WardrobeUiCommand cmd{};
                        cmd.kind = WardrobeUiCommand::Kind::ResetAll;
                        if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
                    }
                }
                if (allowed) show_toast(L"Restored full default outfit", false);
                else {
                    show_toast(L"Stand near your spouse or click Summon to Me first", true);
                    if (audio) nax::play_ui_sound_async(nax::UiSoundKind::ToggleOff);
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
                bool audio = false, allowed = false;
                std::wstring chosen_lbl;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    audio = snap_.config.audio_feedback;
                    const size_t sidx = static_cast<size_t>(selected_slot_);
                    allowed = can_edit_wardrobe_locked(snap_) && hr.index >= 0 &&
                        static_cast<size_t>(hr.index) < snap_.items_by_slot[sidx].size();
                    if (allowed) {
                        const auto& it = snap_.items_by_slot[sidx][static_cast<size_t>(hr.index)];
                        chosen_lbl = utf8_to_wide(it.label);
                        snap_.active_preset.slots[sidx] = WardrobeSlotChoice{WardrobeSlotMode::Custom, it.name};
                        WardrobeUiCommand cmd{};
                        cmd.kind = WardrobeUiCommand::Kind::SelectPart;
                        cmd.slot = selected_slot_;
                        cmd.part_name = it.name;
                        if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
                    }
                }
                if (allowed) {
                    show_toast(L"Equipped " + chosen_lbl, false);
                    if (audio) nax::play_ui_sound_async(nax::UiSoundKind::ToggleOn);
                } else {
                    show_toast(L"Stand near your spouse or click Summon to Me first", true);
                    if (audio) nax::play_ui_sound_async(nax::UiSoundKind::ToggleOff);
                }
                handle_paint();
                return;
            }
            case HitRect::Kind::ActionBtn: {
                if (hr.index >= 0 && hr.index <= static_cast<int>(HubActionId::KissSpouse)) {
                    const auto act = static_cast<HubActionId>(hr.index);
                    SpouseJobsConfig cur_cfg{};
                    bool has_spouse = false;
                    bool has_shop = false;
                    bool is_witch = false;
                    {
                        std::lock_guard<std::mutex> lock(mutex_);
                        cur_cfg = snap_.config;
                        has_spouse = snap_.has_live_spouse;
                        has_shop = snap_.spouse_has_shop;
                        is_witch = snap_.spouse_is_witch;
                        WardrobeUiCommand cmd{};
                        cmd.kind = WardrobeUiCommand::Kind::TriggerAction;
                        cmd.action = act;
                        if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
                    }
                    if (!cur_cfg.enabled && act != HubActionId::DumpStatus) {
                        show_toast(tr("toast_mod_paused", L"Mod is paused - turn on Mod Enabled in Settings"), true);
                    } else {
                        switch (act) {
                            case HubActionId::SummonSpouse: show_toast(tr("toast_summoning", L"Summoning your spouse to your location..."), false); break;
                            case HubActionId::OpenSpouseShop:
                                if (!has_spouse) show_toast(tr("toast_need_spouse", L"Stand near your spouse or click Summon to Me first"), true);
                                else if (!has_shop) show_toast(tr("toast_no_shop", L"Current spouse has no shop inventory"), true);
                                else show_toast(tr("toast_open_buy", L"Opening spouse shop (Buy)..."), false);
                                break;
                            case HubActionId::OpenSpouseSellShop:
                                if (!has_spouse) show_toast(tr("toast_need_spouse", L"Stand near your spouse or click Summon to Me first"), true);
                                else if (!has_shop) show_toast(tr("toast_no_shop", L"Current spouse has no shop inventory"), true);
                                else show_toast(tr("toast_open_sell", L"Opening spouse shop (Sell)..."), false);
                                break;
                            case HubActionId::OpenWitchSocketAdd:
                                if (!has_spouse) show_toast(tr("toast_need_spouse", L"Stand near your spouse or click Summon to Me first"), true);
                                else if (!is_witch) show_toast(tr("toast_witch_only", L"Only Witch spouses offer the Abyss Gear Workshop"), true);
                                else show_toast(tr("toast_open_socket", L"Opening Witch Workshop (Create Socket)..."), false);
                                break;
                            case HubActionId::OpenWitchSocketEquip:
                                if (!has_spouse) show_toast(tr("toast_need_spouse", L"Stand near your spouse or click Summon to Me first"), true);
                                else if (!is_witch) show_toast(tr("toast_witch_only", L"Only Witch spouses offer the Abyss Gear Workshop"), true);
                                else show_toast(tr("toast_open_embed", L"Opening Witch Workshop (Embed Abyss Gear)..."), false);
                                break;
                            case HubActionId::OpenWitchSocketUnequip:
                                if (!has_spouse) show_toast(tr("toast_need_spouse", L"Stand near your spouse or click Summon to Me first"), true);
                                else if (!is_witch) show_toast(tr("toast_witch_only", L"Only Witch spouses offer the Abyss Gear Workshop"), true);
                                else show_toast(tr("toast_open_extract", L"Opening Witch Workshop (Extract Abyss Gear)..."), false);
                                break;
                            case HubActionId::ToggleFollow: show_toast(tr("toast_follow_updated", L"Updated spouse follow state"), false); break;
                            case HubActionId::ToggleCombatMode:
                                if (!cur_cfg.enable_spouse_combat) show_toast(tr("toast_enable_combat_first", L"Enable Combat Stance Control in Settings first"), true);
                                else show_toast(tr("toast_combat_switched", L"Switched spouse combat stance"), false);
                                break;
                            case HubActionId::ToggleRide:
                                if (!cur_cfg.enable_ride_together) show_toast(tr("toast_enable_ride_first", L"Enable Ride Together in Settings first"), true);
                                else show_toast(tr("toast_ride_updated", L"Updated riding together state"), false);
                                break;
                            case HubActionId::TriggerBanter:
                                if (!cur_cfg.enable_banter) show_toast(tr("toast_enable_banter_first", L"Enable Spouse Banter in Settings first"), true);
                                else show_toast(tr("toast_playing_banter", L"Playing spouse banter"), false);
                                break;
                            case HubActionId::EquipWeapon:
                                if (!cur_cfg.enable_spouse_combat) show_toast(tr("toast_enable_combat_first", L"Enable Combat Stance Control in Settings first"), true);
                                else show_toast(tr("toast_equipping_weapon", L"Equipping spouse weapon"), false);
                                break;
                            case HubActionId::DumpStatus: show_toast(tr("toast_saved_diag", L"Saved diagnostics to NaxSpouseJobs.log"), false); break;
                            case HubActionId::KissSpouse:
                                if (!cur_cfg.enable_real_lip_kiss) show_toast(tr("toast_enable_kiss_first", L"Enable Real Lip-to-Lip Kiss in Settings first"), true);
                                else if (!has_spouse) show_toast(tr("toast_need_spouse", L"Stand near your spouse or click Summon to Me first"), true);
                                else show_toast(tr("toast_kissing", L"Kissing your spouse..."), false);
                                break;
                        }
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
                    if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
                }
                handle_paint();
                return;
            }
            case HitRect::Kind::AuraSchoolTab:
                if (hr.index >= 0 && hr.index < static_cast<int>(kAuraSchoolCount)) {
                    flush_aura_debounce_if_due(GetTickCount64(), true);
                    aura_school_idx_ = hr.index;
                    sync_aura_key_input_from_snap();
                    if (aura_preview_on_) {
                        std::lock_guard<std::mutex> lock(mutex_);
                        WardrobeUiCommand cmd{};
                        cmd.kind = WardrobeUiCommand::Kind::AuraSetPreview;
                        cmd.aura_preview_on = true;
                        cmd.aura_school_idx = static_cast<uint8_t>(aura_school_idx_);
                        cmd.aura_layer_idx = static_cast<uint8_t>(aura_layer_idx_);
                        if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
                    }
                    handle_paint();
                }
                return;
            case HitRect::Kind::AuraLayerTab:
                if (hr.index >= 0 && hr.index < static_cast<int>(kAuraLayerCount)) {
                    flush_aura_debounce_if_due(GetTickCount64(), true);
                    aura_layer_idx_ = hr.index;
                    sync_aura_key_input_from_snap();
                    if (aura_preview_on_) {
                        std::lock_guard<std::mutex> lock(mutex_);
                        WardrobeUiCommand cmd{};
                        cmd.kind = WardrobeUiCommand::Kind::AuraSetPreview;
                        cmd.aura_preview_on = true;
                        cmd.aura_school_idx = static_cast<uint8_t>(aura_school_idx_);
                        cmd.aura_layer_idx = static_cast<uint8_t>(aura_layer_idx_);
                        if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
                    }
                    handle_paint();
                }
                return;
            case HitRect::Kind::AuraCandPrev:
            case HitRect::Kind::AuraCandNext: {
                const int delta = (hr.kind == HitRect::Kind::AuraCandNext) ? 1 : -1;
                uint32_t next_k = 0u;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    const int s = std::clamp(aura_school_idx_, 0, static_cast<int>(kAuraSchoolCount) - 1);
                    const int l = std::clamp(aura_layer_idx_, 0, static_cast<int>(kAuraLayerCount) - 1);
                    auto& lc = snap_.config.aura_profiles[static_cast<size_t>(s)].layers[static_cast<size_t>(l)];
                    next_k = step_aura_candidate_key(
                        aura_index_to_witch_school(s), lc.effect_key, delta, snap_.config.aura_blacklisted_keys);
                    lc.effect_key = next_k;
                }
                aura_key_input_ = std::to_string(next_k);
                emit_aura_layer_update(false);
                handle_paint();
                return;
            }
            case HitRect::Kind::AuraValidPrev:
            case HitRect::Kind::AuraValidNext: {
                const int delta = (hr.kind == HitRect::Kind::AuraValidNext) ? 1 : -1;
                uint32_t next_k = 0u;
                bool has_valid = false;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    has_valid = !snap_.valid_effect_keys.empty();
                    if (has_valid) {
                        const int s = std::clamp(aura_school_idx_, 0, static_cast<int>(kAuraSchoolCount) - 1);
                        const int l = std::clamp(aura_layer_idx_, 0, static_cast<int>(kAuraLayerCount) - 1);
                        auto& lc = snap_.config.aura_profiles[static_cast<size_t>(s)].layers[static_cast<size_t>(l)];
                        next_k = step_valid_effect_key(
                            snap_.valid_effect_keys, lc.effect_key, delta, snap_.config.aura_blacklisted_keys);
                        lc.effect_key = next_k;
                    }
                }
                if (!has_valid) {
                    show_toast(L"Load into gameplay world first to index valid EffectInfo keys", true);
                } else {
                    aura_key_input_ = std::to_string(next_k);
                    emit_aura_layer_update(false);
                }
                handle_paint();
                return;
            }
            case HitRect::Kind::AuraKeyBox:
                aura_key_focused_ = true;
                search_focused_atomic_.store(true, std::memory_order_release);
                if (HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire))) {
                    SetForegroundWindow(h);
                    SetFocus(h);
                }
                handle_paint();
                return;
            case HitRect::Kind::AuraKeyApply: {
                aura_key_focused_ = false;
                search_focused_atomic_.store(search_focused_, std::memory_order_release);
                uint32_t parsed_k = 0u;
                if (!aura_key_input_.empty()) {
                    parsed_k = static_cast<uint32_t>(std::strtoull(aura_key_input_.c_str(), nullptr, 10));
                }
                bool blocked = false;
                bool unknown_key = false;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (parsed_k != 0u && is_aura_effect_blacklisted(parsed_k, snap_.config.aura_blacklisted_keys)) {
                        blocked = true;
                    } else if (parsed_k != 0u && !snap_.valid_effect_keys.empty() &&
                               !std::binary_search(snap_.valid_effect_keys.begin(), snap_.valid_effect_keys.end(), parsed_k)) {
                        unknown_key = true;
                    } else {
                        const int s = std::clamp(aura_school_idx_, 0, static_cast<int>(kAuraSchoolCount) - 1);
                        const int l = std::clamp(aura_layer_idx_, 0, static_cast<int>(kAuraLayerCount) - 1);
                        snap_.config.aura_profiles[static_cast<size_t>(s)].layers[static_cast<size_t>(l)].effect_key = parsed_k;
                    }
                }
                if (blocked) {
                    show_toast(L"EffectInfo key is blacklisted", true);
                    sync_aura_key_input_from_snap();
                } else if (unknown_key) {
                    show_toast(L"Key " + std::to_wstring(parsed_k) + L" not found in EffectInfo table", true);
                    sync_aura_key_input_from_snap();
                } else {
                    emit_aura_layer_update(false);
                    show_toast(parsed_k == 0u ? L"Layer disabled (key 0)" : (L"Applied EffectInfo key " + std::to_wstring(parsed_k)), false);
                }
                handle_paint();
                return;
            }
            case HitRect::Kind::AuraTestToggle: {
                flush_aura_debounce_if_due(GetTickCount64(), true);
                aura_preview_on_ = !aura_preview_on_;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    snap_.aura_tuner_preview_active = aura_preview_on_;
                    WardrobeUiCommand cmd{};
                    cmd.kind = WardrobeUiCommand::Kind::AuraSetPreview;
                    cmd.aura_preview_on = aura_preview_on_;
                    cmd.aura_school_idx = static_cast<uint8_t>(aura_school_idx_);
                    cmd.aura_layer_idx = static_cast<uint8_t>(aura_layer_idx_);
                    if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
                }
                show_toast(aura_preview_on_ ? L"Live Test ON (isolated layer preview)" : L"Live Test OFF (normal Aura Mode)", false);
                handle_paint();
                return;
            }
            case HitRect::Kind::AuraDetachAll: {
                aura_preview_on_ = false;
                aura_debounce_pending_ = false;
                aura_edit_in_progress_.store(false, std::memory_order_release);
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    snap_.aura_tuner_preview_active = false;
                    snap_.config.aura_mode = AuraMode::Off;
                    snap_.config.witch_ambient_aura_idle = false;
                    snap_.aura_live_keys = {};
                    WardrobeUiCommand cmd{};
                    cmd.kind = WardrobeUiCommand::Kind::AuraDetachAll;
                    if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
                }
                show_toast(L"Detached all live aura layers (Aura Mode = Off)", false);
                handle_paint();
                return;
            }
            case HitRect::Kind::AuraBlacklist: {
                aura_debounce_pending_ = false;
                aura_debounce_due_ms_ = 0u;
                uint32_t bad_k = 0u;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    const int s = std::clamp(aura_school_idx_, 0, static_cast<int>(kAuraSchoolCount) - 1);
                    const int l = std::clamp(aura_layer_idx_, 0, static_cast<int>(kAuraLayerCount) - 1);
                    auto& lc = snap_.config.aura_profiles[static_cast<size_t>(s)].layers[static_cast<size_t>(l)];
                    bad_k = lc.effect_key;
                    if (bad_k != 0u) {
                        add_unique_aura_blacklist_key(snap_.config.aura_blacklisted_keys, bad_k);
                        uint32_t next_k = step_valid_effect_key(
                            snap_.valid_effect_keys, bad_k, +1, snap_.config.aura_blacklisted_keys);
                        if (next_k == bad_k) {
                            next_k = step_aura_candidate_key(
                                aura_index_to_witch_school(s), bad_k, +1, snap_.config.aura_blacklisted_keys);
                        }
                        lc.effect_key = next_k;
                        WardrobeUiCommand cmd{};
                        cmd.kind = WardrobeUiCommand::Kind::AuraBlacklistKey;
                        cmd.aura_school_idx = static_cast<uint8_t>(s);
                        cmd.aura_layer_idx = static_cast<uint8_t>(l);
                        cmd.gear_item_key = bad_k;
                        if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
                    }
                    aura_edit_in_progress_.store(dragging_aura_slider_ >= 0, std::memory_order_release);
                }
                if (bad_k == 0u) {
                    show_toast(L"Layer key is 0 - nothing to blacklist", true);
                } else {
                    sync_aura_key_input_from_snap();
                    show_toast(L"Blacklisted & logged key " + std::to_wstring(bad_k), true);
                }
                handle_paint();
                return;
            }
            case HitRect::Kind::AuraAnchorPrev:
            case HitRect::Kind::AuraAnchorNext: {
                const int delta = (hr.kind == HitRect::Kind::AuraAnchorNext) ? 1 : -1;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    const int s = std::clamp(aura_school_idx_, 0, static_cast<int>(kAuraSchoolCount) - 1);
                    const int l = std::clamp(aura_layer_idx_, 0, static_cast<int>(kAuraLayerCount) - 1);
                    auto& lc = snap_.config.aura_profiles[static_cast<size_t>(s)].layers[static_cast<size_t>(l)];
                    constexpr int kAnchorCount = 6;
                    const int next_a = (static_cast<int>(lc.anchor) + delta + kAnchorCount) % kAnchorCount;
                    lc.anchor = static_cast<AuraAnchor>(next_a);
                }
                emit_aura_layer_update(false);
                handle_paint();
                return;
            }
            case HitRect::Kind::AuraTintPrev:
            case HitRect::Kind::AuraTintNext: {
                const int delta = (hr.kind == HitRect::Kind::AuraTintNext) ? 1 : -1;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    const int s = std::clamp(aura_school_idx_, 0, static_cast<int>(kAuraSchoolCount) - 1);
                    const int l = std::clamp(aura_layer_idx_, 0, static_cast<int>(kAuraLayerCount) - 1);
                    auto& lc = snap_.config.aura_profiles[static_cast<size_t>(s)].layers[static_cast<size_t>(l)];
                    lc.tint_rgb = step_aura_tint_preset(lc.tint_rgb, delta);
                }
                emit_aura_layer_update(false);
                handle_paint();
                return;
            }
            case HitRect::Kind::AuraSliderBar: {
                if (hr.index >= 0 && hr.index < 4) {
                    dragging_aura_slider_ = hr.index;
                    aura_edit_in_progress_.store(true, std::memory_order_release);
                    apply_aura_slider_at_x(hr.index, x);
                    if (HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire))) {
                        SetCapture(h);
                    }
                    handle_paint();
                }
                return;
            }
            case HitRect::Kind::AuraSliderMinus:
            case HitRect::Kind::AuraSliderPlus: {
                const int sign = (hr.kind == HitRect::Kind::AuraSliderPlus) ? 1 : -1;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    const int s = std::clamp(aura_school_idx_, 0, static_cast<int>(kAuraSchoolCount) - 1);
                    const int l = std::clamp(aura_layer_idx_, 0, static_cast<int>(kAuraLayerCount) - 1);
                    auto& lc = snap_.config.aura_profiles[static_cast<size_t>(s)].layers[static_cast<size_t>(l)];
                    if (hr.index == 0) lc.offset_x += sign * 0.02f;
                    else if (hr.index == 1) lc.offset_y += sign * 0.02f;
                    else if (hr.index == 2) lc.offset_z += sign * 0.02f;
                    else if (hr.index == 3) {
                        const int next_sc = std::clamp(static_cast<int>(lc.scale_pct) + sign * 5, 5, 200);
                        lc.scale_pct = static_cast<uint32_t>(next_sc);
                    }
                    lc = clamp_aura_layer_config(lc);
                }
                schedule_aura_debounce();
                handle_paint();
                return;
            }
            case HitRect::Kind::AuraSaveIni: {
                emit_aura_layer_update(true);
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    WardrobeUiCommand cmd{};
                    cmd.kind = WardrobeUiCommand::Kind::AuraSaveToIni;
                    if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
                }
                show_toast(L"Saved locked Aura IDs and offsets to NaxSpouseJobs.ini", false);
                handle_paint();
                return;
            }
            case HitRect::Kind::AuraResetLayer: {
                aura_debounce_pending_ = false;
                aura_debounce_due_ms_ = 0u;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    const int s = std::clamp(aura_school_idx_, 0, static_cast<int>(kAuraSchoolCount) - 1);
                    const int l = std::clamp(aura_layer_idx_, 0, static_cast<int>(kAuraLayerCount) - 1);
                    snap_.config.aura_profiles[static_cast<size_t>(s)].layers[static_cast<size_t>(l)] =
                        default_aura_layer_config(aura_index_to_witch_school(s), static_cast<size_t>(l));
                    WardrobeUiCommand cmd{};
                    cmd.kind = WardrobeUiCommand::Kind::AuraResetLayer;
                    cmd.aura_school_idx = static_cast<uint8_t>(s);
                    cmd.aura_layer_idx = static_cast<uint8_t>(l);
                    if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
                    aura_edit_in_progress_.store(dragging_aura_slider_ >= 0, std::memory_order_release);
                }
                sync_aura_key_input_from_snap();
                show_toast(L"Reset layer to low-anchored default and saved INI", false);
                handle_paint();
                return;
            }
            case HitRect::Kind::AuraResetSchool: {
                aura_debounce_pending_ = false;
                aura_debounce_due_ms_ = 0u;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    const int s = std::clamp(aura_school_idx_, 0, static_cast<int>(kAuraSchoolCount) - 1);
                    snap_.config.aura_profiles[static_cast<size_t>(s)] =
                        default_aura_school_profile(aura_index_to_witch_school(s));
                    WardrobeUiCommand cmd{};
                    cmd.kind = WardrobeUiCommand::Kind::AuraResetSchool;
                    cmd.aura_school_idx = static_cast<uint8_t>(s);
                    if (pending_cmds_.size() < 64u) pending_cmds_.push_back(std::move(cmd));
                    aura_edit_in_progress_.store(dragging_aura_slider_ >= 0, std::memory_order_release);
                }
                sync_aura_key_input_from_snap();
                show_toast(L"Reset school aura profile to defaults and saved INI", false);
                handle_paint();
                return;
            }
        }
    }
    if (search_focused_ || aura_key_focused_) {
        aura_key_focused_ = false;
        set_search_focused(false);
        handle_paint();
    }
}

void SpouseWardrobeOverlay::on_wm_paint() {
    if (visible_.load(std::memory_order_acquire)) {
        handle_paint();
    }
}

void SpouseWardrobeOverlay::paint_companion_tab(void* rt_ptr, const WardrobeUiSnapshot& snap, float body_top, float body_bot) {
    auto* rt = reinterpret_cast<ID2D1RenderTarget*>(rt_ptr);
    ID2D1SolidColorBrush* br = nullptr;
    if (FAILED(rt->CreateSolidColorBrush(kColText, &br)) || !br) return;

    auto* f_serif = reinterpret_cast<IDWriteTextFormat*>(tf_serif_sub_);
    auto* f_small = reinterpret_cast<IDWriteTextFormat*>(tf_small_);
    auto* f_tiny  = reinterpret_cast<IDWriteTextFormat*>(tf_tiny_);

    auto push_hit = [&](const D2D1_RECT_F& rc, HitRect::Kind kind, int idx = 0) {
        hit_rects_.push_back(HitRect{
            static_cast<int>(rc.left), static_cast<int>(rc.top),
            static_cast<int>(rc.right), static_cast<int>(rc.bottom), kind, idx});
    };
    auto is_hov = [&]() -> bool { return hover_hit_idx_ == static_cast<int>(hit_rects_.size()); };

    const float x0 = kPad;
    const float x1 = static_cast<float>(kWinW) - kPad;
    float y = body_top + 6.0f;

    // Companion Mind live emotional readout strip (shown when spouse is nearby and Mind is enabled).
    if (snap.has_live_spouse && snap.config.enable_companion_mind && snap.mind_valid) {
        const float mh = 44.0f;
        const D2D1_RECT_F mrc = D2D1::RectF(x0, y, x1, y + mh);
        draw_rrect(rt, br, mrc, 8.0f, kColPanel, kColBorder, 1.0f);

        D2D1_COLOR_F emo_col = kColGoldBright;
        if (snap.mind_emotion == SpouseEmotion::Affectionate || snap.mind_emotion == SpouseEmotion::Playful) {
            emo_col = kColGreen;
        } else if (snap.mind_emotion == SpouseEmotion::Worried || snap.mind_emotion == SpouseEmotion::Grumpy) {
            emo_col = kColCrimson;
        }

        const std::wstring emo_w = utf8_to_wide(spouse_emotion_name(snap.mind_emotion));
        const std::wstring pers_w = utf8_to_wide(spouse_personality_name(snap.mind_personality));
        const D2D1_RECT_F pill = D2D1::RectF(mrc.left + 10.0f, mrc.top + 9.0f, mrc.left + 112.0f, mrc.bottom - 9.0f);
        draw_rrect(rt, br, pill, 12.0f, kColCard, emo_col, 1.0f);
        draw_text_d2d(rt, br, f_tiny, pill, emo_w, emo_col, DWRITE_TEXT_ALIGNMENT_CENTER);

        wchar_t stats_buf[160]{};
        swprintf_s(
            stats_buf,
            L"%ls  |  Warmth %d%%  Mood %d%%  Tension %d%%  Battles %u",
            pers_w.c_str(),
            static_cast<int>(std::round(snap.mind_warmth * 100.0f)),
            static_cast<int>(std::round(snap.mind_mood * 100.0f)),
            static_cast<int>(std::round(snap.mind_tension * 100.0f)),
            snap.mind_battles_together);
        draw_text_d2d(rt, br, f_small, D2D1::RectF(pill.right + 10.0f, mrc.top + 4.0f, mrc.right - 12.0f, mrc.top + 23.0f),
            stats_buf, kColText);

        std::wstring sub_line = snap.mind_last_decision.empty()
            ? std::wstring(snap.config.enable_mind_autonomy
                ? tr("mind_autonomy_on", L"Autonomous mind active")
                : tr("mind_autonomy_off", L"Reactive mind active (autonomy paused)"))
            : lang_.format1("mind_last_choice", L"Last choice: {0}", utf8_to_wide(snap.mind_last_decision));
        draw_text_d2d(rt, br, f_tiny, D2D1::RectF(pill.right + 10.0f, mrc.top + 23.0f, mrc.right - 12.0f, mrc.bottom - 4.0f),
            sub_line, kColMuted);
        y += mh + 6.0f;
    }

    // Crimson Desert diegetic vertical action stack (spacious, clean, zero toggle clutter).
    const bool is_passive = (snap.config.spouse_combat_mode == SpouseCombatMode::Passive);
    struct CompanionActionRow {
        std::wstring title;
        std::wstring subtitle;
        std::wstring badge;
        D2D1_COLOR_F badge_col;
        HitRect::Kind kind;
        int idx;
        bool accent;
    };

    auto draw_standard_row = [&](const CompanionActionRow& row, float h) {
        const D2D1_RECT_F rc = D2D1::RectF(x0, y, x1, y + h);
        const bool hov = is_hov();
        const D2D1_COLOR_F fill = hov ? kColCardHover : (row.accent ? kColCardActive : kColCard);
        const D2D1_COLOR_F border = hov ? kColGoldBright : (row.accent ? kColGold : kColBorder);
        draw_rrect(rt, br, rc, 8.0f, fill, border, hov ? 1.25f : 1.0f);

        if (hov || row.accent) {
            const D2D1_RECT_F bar = D2D1::RectF(rc.left + 1.0f, rc.top + 9.0f, rc.left + 4.0f, rc.bottom - 9.0f);
            br->SetColor(hov ? kColGoldBright : kColGold);
            rt->FillRoundedRectangle(D2D1::RoundedRect(bar, 1.5f, 1.5f), br);
        }

        draw_text_d2d(rt, br, f_serif, D2D1::RectF(rc.left + 18.0f, rc.top + 5.0f, rc.right - 120.0f, rc.top + 26.0f),
            row.title, kColText);
        draw_text_d2d(rt, br, f_small, D2D1::RectF(rc.left + 18.0f, rc.top + 26.0f, rc.right - 120.0f, rc.bottom - 5.0f),
            row.subtitle, kColMuted);

        const D2D1_RECT_F badge_rc = D2D1::RectF(rc.right - 108.0f, rc.top + 11.0f, rc.right - 14.0f, rc.bottom - 11.0f);
        draw_rrect(rt, br, badge_rc, 13.0f, kColPanel, hov ? kColGold : kColBorderDim, 1.0f);
        draw_text_d2d(rt, br, f_tiny, badge_rc, row.badge, row.badge_col, DWRITE_TEXT_ALIGNMENT_CENTER);

        push_hit(rc, row.kind, row.idx);
        y += h + 6.0f;
    };

    // Row 1: Primary Summon to Me card (full width; Kiss lives in the married spouse radial menu).
    {
        const float h = 50.0f;
        const D2D1_RECT_F rc_sum = D2D1::RectF(x0, y, x1, y + h);
        const bool hov_sum = is_hov();
        draw_rrect(rt, br, rc_sum, 8.0f, hov_sum ? kColCardHover : kColCardActive, hov_sum ? kColGoldBright : kColGold, hov_sum ? 1.25f : 1.0f);
        {
            const D2D1_RECT_F bar = D2D1::RectF(rc_sum.left + 1.0f, rc_sum.top + 9.0f, rc_sum.left + 4.0f, rc_sum.bottom - 9.0f);
            br->SetColor(hov_sum ? kColGoldBright : kColGold);
            rt->FillRoundedRectangle(D2D1::RoundedRect(bar, 1.5f, 1.5f), br);
        }
        draw_text_d2d(rt, br, f_serif, D2D1::RectF(rc_sum.left + 16.0f, rc_sum.top + 5.0f, rc_sum.right - 104.0f, rc_sum.top + 26.0f),
            tr("act_summon_title", L"Summon to Me"), kColText);
        draw_text_d2d(rt, br, f_small, D2D1::RectF(rc_sum.left + 16.0f, rc_sum.top + 26.0f, rc_sum.right - 104.0f, rc_sum.bottom - 5.0f),
            tr("act_summon_sub", L"Warp your married spouse beside you anywhere"), kColMuted);
        const D2D1_RECT_F sum_badge = D2D1::RectF(rc_sum.right - 96.0f, rc_sum.top + 11.0f, rc_sum.right - 12.0f, rc_sum.bottom - 11.0f);
        draw_rrect(rt, br, sum_badge, 12.0f, kColPanel, hov_sum ? kColGold : kColBorderDim, 1.0f);
        draw_text_d2d(rt, br, f_tiny, sum_badge,
            snap.has_live_spouse ? tr("act_summon_badge_near", L"Nearby") : tr("act_summon_badge_away", L"Summon"),
            snap.has_live_spouse ? kColGreen : kColGoldBright, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(rc_sum, HitRect::Kind::ActionBtn, static_cast<int>(HubActionId::SummonSpouse));
        y += h + 6.0f;
    }

    // Row 2: Dedicated Witch Shop & Abyss Gear Workshop card (or Merchant Buy/Sell card).
    if (snap.spouse_is_witch || snap.spouse_has_shop) {
        const bool active_svc = snap.has_live_spouse && snap.config.enabled;
        const float card_h = 84.0f;
        const D2D1_RECT_F rc = D2D1::RectF(x0, y, x1, y + card_h);
        draw_rrect(rt, br, rc, 8.0f, active_svc ? kColCardActive : kColCard, active_svc ? kColGold : kColBorder, 1.0f);
        if (active_svc) {
            const D2D1_RECT_F bar = D2D1::RectF(rc.left + 1.0f, rc.top + 10.0f, rc.left + 4.0f, rc.bottom - 10.0f);
            br->SetColor(kColGold);
            rt->FillRoundedRectangle(D2D1::RoundedRect(bar, 1.5f, 1.5f), br);
        }
        draw_text_d2d(rt, br, f_serif, D2D1::RectF(rc.left + 18.0f, rc.top + 6.0f, rc.right - 18.0f, rc.top + 27.0f),
            snap.spouse_is_witch ? tr("act_witch_shop_title", L"Witch Shop & Workshop") : tr("act_merchant_shop_title", L"Spouse Merchant Shop"), kColText);
        draw_text_d2d(rt, br, f_small, D2D1::RectF(rc.left + 18.0f, rc.top + 26.0f, rc.right - 18.0f, rc.top + 44.0f),
            snap.spouse_is_witch
                ? tr("act_witch_shop_sub", L"Buy / Sell goods, embed & extract Abyss Gears")
                : tr("act_merchant_shop_sub", L"Buy or sell items directly with your married merchant spouse"),
            kColMuted);

        struct SvcPill { const wchar_t* label; HubActionId act; };
        std::vector<SvcPill> pills;
        if (snap.spouse_is_witch) {
            pills = {
                {tr("btn_buy_shop", L"Buy Shop"), HubActionId::OpenSpouseShop},
                {tr("btn_sell", L"Sell"),         HubActionId::OpenSpouseSellShop},
                {tr("btn_embed", L"Embed"),       HubActionId::OpenWitchSocketEquip},
                {tr("btn_extract", L"Extract"),   HubActionId::OpenWitchSocketUnequip},
            };
        } else {
            pills = {
                {tr("btn_buy_shop", L"Buy Shop"),     HubActionId::OpenSpouseShop},
                {tr("btn_sell_items", L"Sell Items"), HubActionId::OpenSpouseSellShop},
            };
        }
        const float px0 = rc.left + 16.0f;
        const float px1 = rc.right - 14.0f;
        const float pgap = 6.0f;
        const float pw = (px1 - px0 - pgap * static_cast<float>(pills.size() - 1u)) / static_cast<float>(pills.size());
        const float py0 = rc.bottom - 33.0f;
        const float py1 = rc.bottom - 8.0f;
        for (size_t pi = 0; pi < pills.size(); ++pi) {
            const D2D1_RECT_F prc = D2D1::RectF(px0 + pi * (pw + pgap), py0, px0 + pi * (pw + pgap) + pw, py1);
            const bool phov = is_hov();
            const D2D1_COLOR_F pfill = !active_svc ? kColPanel : (phov ? kColCardHover : kColPanel);
            const D2D1_COLOR_F pborder = !active_svc ? kColBorderDim : (phov ? kColGoldBright : kColGoldMuted);
            draw_rrect(rt, br, prc, 6.0f, pfill, pborder, phov ? 1.25f : 1.0f);
            draw_text_d2d(rt, br, f_tiny, prc, pills[pi].label,
                active_svc ? (phov ? kColGoldBright : kColText) : kColDimText, DWRITE_TEXT_ALIGNMENT_CENTER);
            push_hit(prc, HitRect::Kind::ActionBtn, static_cast<int>(pills[pi].act));
        }
        y += card_h + 6.0f;
    } else {
        draw_standard_row({tr("act_no_shop_title", L"Spouse Shop"),
            tr("act_no_shop_sub", L"Current spouse has no shop or workshop inventory"),
            snap.has_live_spouse ? tr("badge_no_shop", L"No Shop") : tr("badge_away", L"Away"), kColDimText,
            HitRect::Kind::ActionBtn, static_cast<int>(HubActionId::OpenSpouseShop), false}, 50.0f);
    }

    // Rows 3..7
    const CompanionActionRow tail_rows[5] = {
        {snap.spouse_following ? tr("act_follow_stop", L"Stop Following") : tr("act_follow_start", L"Follow Me"),
            tr("act_follow_sub", L"Travel and fight together in your party"),
            snap.spouse_following ? tr("badge_following", L"Following") : tr("badge_idle", L"Idle"),
            snap.spouse_following ? kColGreen : kColMuted,
            HitRect::Kind::ActionBtn, static_cast<int>(HubActionId::ToggleFollow), false},
        {tr("act_combat_title", L"Combat Stance"),
            is_passive
                ? tr("act_combat_sub_passive", L"Stays safely out of fights")
                : tr("act_combat_sub_fight", L"Fights beside you (Witches cast elemental magic)"),
            is_passive ? tr("badge_passive", L"Passive") : tr("badge_fight", L"Fight"),
            is_passive ? kColGold : kColGreen,
            HitRect::Kind::ActionBtn, static_cast<int>(HubActionId::ToggleCombatMode), false},
        {tr("act_ride_title", L"Ride Together"),
            tr("act_ride_sub", L"Mount or dismount your Horse or Wyvern together"),
            snap.config.auto_ride_with_player ? tr("badge_auto", L"Auto") : tr("badge_manual", L"Manual"),
            snap.config.enable_ride_together ? kColGold : kColDimText,
            HitRect::Kind::ActionBtn, static_cast<int>(HubActionId::ToggleRide), false},
        {tr("act_banter_title", L"Speak Banter"),
            tr("act_banter_sub", L"Play a voiced spouse bark or custom subtitle line"),
            tr("badge_play", L"Play"), kColMuted,
            HitRect::Kind::ActionBtn, static_cast<int>(HubActionId::TriggerBanter), false},
        {tr("act_wardrobe_title", L"Customize Outfit"),
            tr("act_wardrobe_sub", L"Browse visual outfit thumbnails and hairstyles live"),
            tr("badge_wardrobe", L"Wardrobe  >"), kColGoldBright,
            HitRect::Kind::NavTab, static_cast<int>(HubTab::Wardrobe), false},
    };
    const float tail_row_h = (snap.has_live_spouse && snap.config.enable_companion_mind && snap.mind_valid) ? 45.0f : 48.0f;
    for (int i = 0; i < 5; ++i) {
        draw_standard_row(tail_rows[i], tail_row_h);
    }

    // Bottom utility strip (Equip Weapon + Save Diagnostic Log).
    const float util_y = std::min(y + 6.0f, body_bot - 36.0f);
    const float half_w = (x1 - x0 - 10.0f) * 0.5f;
    {
        const D2D1_RECT_F b1 = D2D1::RectF(x0, util_y, x0 + half_w, util_y + 32.0f);
        const bool hov = is_hov();
        draw_rrect(rt, br, b1, 6.0f, hov ? kColCardHover : kColPanel, hov ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_small, b1, tr("btn_equip_weapon", L"Equip Saved Weapon"), hov ? kColText : kColMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(b1, HitRect::Kind::ActionBtn, static_cast<int>(HubActionId::EquipWeapon));
    }
    {
        const D2D1_RECT_F b2 = D2D1::RectF(x0 + half_w + 10.0f, util_y, x1, util_y + 32.0f);
        const bool hov = is_hov();
        draw_rrect(rt, br, b2, 6.0f, hov ? kColCardHover : kColPanel, hov ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_small, b2, tr("btn_save_diag", L"Save Diagnostic Log"), hov ? kColText : kColMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(b2, HitRect::Kind::ActionBtn, static_cast<int>(HubActionId::DumpStatus));
    }

    br->Release();
}

void SpouseWardrobeOverlay::paint_wardrobe_tab(void* rt_ptr, const WardrobeUiSnapshot& snap, float body_top, float body_bot) {
    auto* rt = reinterpret_cast<ID2D1RenderTarget*>(rt_ptr);
    ID2D1SolidColorBrush* br = nullptr;
    if (FAILED(rt->CreateSolidColorBrush(kColText, &br)) || !br) return;

    auto* f_serif = reinterpret_cast<IDWriteTextFormat*>(tf_serif_sub_);
    auto* f_norm  = reinterpret_cast<IDWriteTextFormat*>(tf_norm_);
    auto* f_small = reinterpret_cast<IDWriteTextFormat*>(tf_small_);
    auto* f_tiny  = reinterpret_cast<IDWriteTextFormat*>(tf_tiny_);

    auto push_hit = [&](const D2D1_RECT_F& rc, HitRect::Kind kind, int idx = 0) {
        hit_rects_.push_back(HitRect{
            static_cast<int>(rc.left), static_cast<int>(rc.top),
            static_cast<int>(rc.right), static_cast<int>(rc.bottom), kind, idx});
    };
    auto is_hov = [&]() -> bool { return hover_hit_idx_ == static_cast<int>(hit_rects_.size()); };

    const float side_w = 66.0f;
    const float side_x0 = kPad;
    const float side_x1 = side_x0 + side_w;

    // 1. Left circular/rounded category icon column (inspired by Crimson Desert Barber Shop).
    std::vector<size_t> visible_slots;
    for (size_t i = 0; i < kWardrobeSlotCount; ++i) {
        if (!snap.items_by_slot[i].empty() || snap.active_preset.slots[i].mode != WardrobeSlotMode::Vanilla) {
            visible_slots.push_back(i);
        }
    }
    if (visible_slots.empty()) {
        for (size_t i = 0; i < 8; ++i) visible_slots.push_back(i);
    } else if (std::find(visible_slots.begin(), visible_slots.end(), static_cast<size_t>(selected_slot_)) == visible_slots.end()) {
        selected_slot_ = static_cast<WardrobeSlot>(visible_slots.front());
        scroll_offset_ = 0;
    }

    const float slot_h = std::min(58.0f, (body_bot - body_top - 8.0f) / std::max(1.0f, static_cast<float>(visible_slots.size())));
    for (size_t vi = 0; vi < visible_slots.size(); ++vi) {
        const size_t i = visible_slots[vi];
        const auto s = static_cast<WardrobeSlot>(i);
        const bool sel = (s == selected_slot_);
        const auto mode = snap.active_preset.slots[i].mode;
        const D2D1_RECT_F tr = D2D1::RectF(side_x0, body_top + 4.0f + vi * slot_h, side_x1, body_top + (vi + 1) * slot_h - 2.0f);
        const bool hov = is_hov();

        draw_rrect(rt, br, tr, 8.0f, sel ? kColCardActive : (hov ? kColCardHover : kColPanel),
            sel ? kColGoldBright : (hov ? kColGold : kColBorderDim), sel ? 1.5f : 1.0f);

        std::string cat_key;
        if (icon_archive_.resolve_slot_category_icon(s, cat_key)) {
            if (auto* bmp = reinterpret_cast<ID2D1Bitmap*>(get_or_load_d2d_icon(cat_key, 32))) {
                const float isz = std::min(28.0f, (tr.bottom - tr.top) - 18.0f);
                const float ix = (tr.left + tr.right - isz) * 0.5f;
                const float iy = tr.top + 4.0f;
                rt->DrawBitmap(bmp, D2D1::RectF(ix, iy, ix + isz, iy + isz), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            }
        }
        draw_text_d2d(rt, br, f_tiny, D2D1::RectF(tr.left + 2.0f, tr.bottom - 16.0f, tr.right - 2.0f, tr.bottom - 2.0f),
            translated_slot_label(s), sel ? kColGoldBright : kColMuted, DWRITE_TEXT_ALIGNMENT_CENTER);

        if (mode != WardrobeSlotMode::Vanilla) {
            br->SetColor(mode == WardrobeSlotMode::Custom ? kColGreen : kColGold);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(tr.right - 8.0f, tr.top + 8.0f), 3.5f, 3.5f), br);
        }
        push_hit(tr, HitRect::Kind::SlotTab, static_cast<int>(i));
    }

    // 2. Right pane: header + search + toolbar + 4x4 visual DDS icon grid.
    const float rx0 = side_x1 + 12.0f;
    const float rx1 = static_cast<float>(kWinW) - kPad;
    const size_t sidx = static_cast<size_t>(selected_slot_);
    const auto& slot_items = snap.items_by_slot[sidx];
    const auto& active_choice = snap.active_preset.slots[sidx];
    const bool can_edit = can_edit_wardrobe_locked(snap);

    // Top title + inline Summon button if spouse is away.
    float y = body_top + 4.0f;
    draw_text_d2d(rt, br, f_serif, D2D1::RectF(rx0, y, rx1 - 120.0f, y + 24.0f),
        utf8_to_wide(wardrobe_slot_display_name(selected_slot_)), kColText);

    if (!snap.has_live_spouse && snap.config.enabled) {
        const D2D1_RECT_F sum_rc = D2D1::RectF(rx1 - 116.0f, y, rx1, y + 24.0f);
        const bool hov = is_hov();
        draw_rrect(rt, br, sum_rc, 5.0f, hov ? kColCardHover : kColCardActive, hov ? kColGoldBright : kColGold, 1.0f);
        draw_text_d2d(rt, br, f_tiny, sum_rc, tr("wardrobe_summon_btn", L"Summon Spouse"), kColGoldBright, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(sum_rc, HitRect::Kind::ActionBtn, static_cast<int>(HubActionId::SummonSpouse));
    } else {
        wchar_t cnt_buf[32]{};
        swprintf_s(cnt_buf, L"%zu items", slot_items.size());
        draw_text_d2d(rt, br, f_small, D2D1::RectF(rx1 - 90.0f, y, rx1, y + 24.0f), cnt_buf, kColMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    y += 28.0f;

    // Search bar + compact toolbar row.
    const auto filtered = build_filtered_indices(slot_items);
    last_filtered_count_ = static_cast<int>(filtered.size());

    const D2D1_RECT_F search_rc = D2D1::RectF(rx0, y, rx1, y + 28.0f);
    draw_rrect(rt, br, search_rc, 6.0f, kColPanel, search_focused_ ? kColGoldBright : kColBorder, search_focused_ ? 1.25f : 1.0f);
    const float clr_w = search_query_.empty() ? 0.0f : 24.0f;
    if (search_query_.empty() && !search_focused_) {
        draw_text_d2d(rt, br, f_small, D2D1::RectF(search_rc.left + 10.0f, search_rc.top, search_rc.right - 76.0f, search_rc.bottom),
            tr("wardrobe_search_hint", L"Search by name or style (e.g. Black, Witch, Hood)..."), kColDimText);
    } else {
        std::wstring q = utf8_to_wide(search_query_);
        if (search_focused_) q += L"|";
        draw_text_d2d(rt, br, f_norm, D2D1::RectF(search_rc.left + 10.0f, search_rc.top, search_rc.right - 76.0f - clr_w, search_rc.bottom),
            q, kColText);
    }
    wchar_t mbuf[32]{};
    swprintf_s(mbuf, L"%zu / %zu", filtered.size(), slot_items.size());
    draw_text_d2d(rt, br, f_tiny, D2D1::RectF(search_rc.right - 74.0f - clr_w, search_rc.top, search_rc.right - 8.0f - clr_w, search_rc.bottom),
        mbuf, kColMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);
    if (!search_query_.empty()) {
        const D2D1_RECT_F clr_rc = D2D1::RectF(search_rc.right - 24.0f, search_rc.top + 4.0f, search_rc.right - 4.0f, search_rc.bottom - 4.0f);
        draw_rrect(rt, br, clr_rc, 4.0f, kColCard, kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_tiny, clr_rc, L"x", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(clr_rc, HitRect::Kind::SearchClear);
    }
    push_hit(D2D1::RectF(search_rc.left, search_rc.top, search_rc.right - clr_w, search_rc.bottom), HitRect::Kind::SearchBox);
    y += 34.0f;

    // 5 compact action pills: Previews | Random | Hide | Reset | Reset All.
    struct MiniBtn { const wchar_t* label; HitRect::Kind kind; bool warn; bool toggle_on; bool always_enabled; };
    const MiniBtn mbtns[5] = {
        {previews_only_ ? tr("wardrobe_previews_only", L"Previews Only") : tr("wardrobe_all_npc", L"All (+NPC)"), HitRect::Kind::BtnPreviewsOnly, false, previews_only_, true},
        {tr("wardrobe_random", L"Random"), HitRect::Kind::BtnRandom, false, false, false},
        {tr("wardrobe_hide_slot", L"Hide Slot"), HitRect::Kind::BtnHide, false, false, false},
        {tr("wardrobe_reset_slot", L"Reset Slot"), HitRect::Kind::BtnResetSlot, false, false, false},
        {tr("wardrobe_reset_all", L"Reset All"), HitRect::Kind::BtnResetAll, true, false, false},
    };
    const float mgap = 5.0f;
    const float mw = (rx1 - rx0 - 4.0f * mgap) / 5.0f;
    for (int i = 0; i < 5; ++i) {
        const D2D1_RECT_F brc = D2D1::RectF(rx0 + i * (mw + mgap), y, rx0 + i * (mw + mgap) + mw, y + 26.0f);
        const bool hov = is_hov();
        const bool en = mbtns[i].always_enabled || can_edit;
        const D2D1_COLOR_F fill = !en ? kColPanel
            : (mbtns[i].toggle_on ? kColCardActive
            : (hov ? (mbtns[i].warn ? kColCrimsonBg : kColCardHover) : (mbtns[i].warn ? rgba(42, 22, 24) : kColCard)));
        const D2D1_COLOR_F border = !en ? kColBorderDim
            : (mbtns[i].toggle_on ? kColGoldBright
            : (hov ? (mbtns[i].warn ? kColCrimson : kColGold) : kColBorder));
        const D2D1_COLOR_F tcol = !en ? kColDimText
            : (mbtns[i].toggle_on ? kColGoldBright
            : (mbtns[i].warn ? rgba(242, 148, 142) : kColText));
        draw_rrect(rt, br, brc, 5.0f, fill, border, 1.0f);
        draw_text_d2d(rt, br, f_tiny, brc, mbtns[i].label, tcol, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(brc, mbtns[i].kind);
    }
    y += 34.0f;

    // 3. Visual 4x4 Thumbnail Icon Grid with sleek thin scrollbar.
    const float grid_bot = body_bot - 30.0f;
    const float sb_w = 10.0f;
    const float grid_x1 = rx1 - sb_w - 8.0f;
    const int total_rows = (static_cast<int>(filtered.size()) + kGridCols - 1) / kGridCols;
    const int max_scroll = std::max(0, total_rows - kGridRows);
    scroll_offset_ = std::clamp(scroll_offset_, 0, max_scroll);

    scroll_track_top_ = static_cast<int>(y);
    scroll_track_bot_ = static_cast<int>(grid_bot);
    const D2D1_RECT_F track_rc = D2D1::RectF(rx1 - sb_w, y, rx1, grid_bot);
    draw_rrect(rt, br, track_rc, 5.0f, kColPanel, kColBorderDim, 1.0f);
    const float track_h = std::max(1.0f, grid_bot - y);
    if (max_scroll > 0) {
        const float thumb_h = std::clamp((track_h * kGridRows) / static_cast<float>(total_rows), 28.0f, track_h);
        scroll_thumb_h_ = static_cast<int>(thumb_h);
        const float travel = std::max(0.0f, track_h - thumb_h);
        const float thumb_y = y + (travel > 0.0f ? (scroll_offset_ * travel) / static_cast<float>(max_scroll) : 0.0f);
        const D2D1_RECT_F thumb_rc = D2D1::RectF(track_rc.left + 1.0f, thumb_y, track_rc.right - 1.0f, thumb_y + thumb_h);
        draw_rrect(rt, br, thumb_rc, 4.0f, dragging_scroll_ ? kColGoldBright : kColGoldMuted, kColGold, 0.5f);
        push_hit(thumb_rc, HitRect::Kind::ScrollThumb);
        push_hit(track_rc, HitRect::Kind::ScrollTrack);
    } else {
        scroll_thumb_h_ = static_cast<int>(track_h);
    }

    std::wstring detail_label;
    if (filtered.empty()) {
        const wchar_t* empty_msg = tr("wardrobe_empty_slot", L"No outfits loaded for this slot.");
        if (!search_query_.empty()) {
            empty_msg = previews_only_
                ? tr("wardrobe_empty_preview_search", L"No preview outfits match - click 'Previews Only' to search NPC outfits too.")
                : tr("wardrobe_empty_search", L"No outfits match your search.");
        } else if (previews_only_) {
            empty_msg = tr("wardrobe_empty_preview", L"No 2D preview icons match - click 'Previews Only' to include NPC-only outfits.");
        }
        draw_text_d2d(rt, br, f_small, D2D1::RectF(rx0 + 10.0f, y + 20.0f, grid_x1, y + 54.0f), empty_msg, kColMuted);
    } else {
        const float tgap = 8.0f;
        const float tile_w = (grid_x1 - rx0 - (kGridCols - 1) * tgap) / static_cast<float>(kGridCols);
        const float tile_h = (grid_bot - y - (kGridRows - 1) * tgap) / static_cast<float>(kGridRows);
        for (int r = 0; r < kGridRows; ++r) {
            for (int c = 0; c < kGridCols; ++c) {
                const int fidx = (scroll_offset_ + r) * kGridCols + c;
                if (fidx >= static_cast<int>(filtered.size())) break;
                const int idx = filtered[static_cast<size_t>(fidx)];
                const auto& item = slot_items[static_cast<size_t>(idx)];
                const bool sel = (active_choice.mode == WardrobeSlotMode::Custom && active_choice.part_name == item.name);
                const float tx = rx0 + c * (tile_w + tgap);
                const float ty = y + r * (tile_h + tgap);
                const D2D1_RECT_F tile_rc = D2D1::RectF(tx, ty, tx + tile_w, ty + tile_h);
                const bool hov = is_hov();

                if (hov) detail_label = utf8_to_wide(item.label + "  [" + item.name + "]");

                draw_rrect(rt, br, tile_rc, 8.0f,
                    sel ? kColCardActive : (hov ? kColCardHover : kColCard),
                    sel ? kColGoldBright : (hov ? kColGold : kColBorderDim),
                    sel ? 1.75f : 1.0f);

                // Crisp Direct2D DDS thumbnail centered inside each tile.
                // Dedicated per-piece preview icons render at full brightness; iconless NPC-only meshes render muted with an NPC tag.
                std::string icon_key;
                bool exact = false;
                if (resolve_item_icon(item, selected_slot_, icon_key, exact)) {
                    if (auto* bmp = reinterpret_cast<ID2D1Bitmap*>(get_or_load_d2d_icon(icon_key, 64))) {
                        const float isz = std::min(tile_w - 18.0f, tile_h - 26.0f);
                        const float ix = (tile_rc.left + tile_rc.right - isz) * 0.5f;
                        const float iy = tile_rc.top + 6.0f;
                        const float alpha = exact ? (can_edit ? 1.0f : 0.55f) : (can_edit ? 0.34f : 0.22f);
                        rt->DrawBitmap(bmp, D2D1::RectF(ix, iy, ix + isz, iy + isz),
                            alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                    }
                }
                if (!exact) {
                    const D2D1_RECT_F npc_tag = D2D1::RectF(tile_rc.right - 30.0f, tile_rc.top + 4.0f, tile_rc.right - 4.0f, tile_rc.top + 17.0f);
                    draw_rrect(rt, br, npc_tag, 3.0f, kColPanel, kColBorderDim, 0.75f);
                    draw_text_d2d(rt, br, f_tiny, npc_tag, L"NPC", kColDimText, DWRITE_TEXT_ALIGNMENT_CENTER);
                }
                draw_text_d2d(rt, br, f_tiny, D2D1::RectF(tile_rc.left + 4.0f, tile_rc.bottom - 19.0f, tile_rc.right - 4.0f, tile_rc.bottom - 3.0f),
                    utf8_to_wide(compact_tile_label(item.label, selected_slot_)),
                    sel ? kColGoldBright : (can_edit ? kColText : kColDimText), DWRITE_TEXT_ALIGNMENT_CENTER);

                push_hit(tile_rc, HitRect::Kind::PartRow, idx);
            }
        }
    }

    // Bottom readout bar showing hovered or currently equipped item full name.
    const D2D1_RECT_F info_bar = D2D1::RectF(rx0, grid_bot + 6.0f, rx1, body_bot);
    draw_rrect(rt, br, info_bar, 5.0f, kColPanel, kColBorderDim, 1.0f);
    if (detail_label.empty()) {
        auto lookup_slot_label = [&](const std::string& part_nm) -> std::string {
            for (const auto& it : slot_items) {
                if (it.name == part_nm) return it.label;
            }
            return format_part_prefab_label(part_nm, selected_slot_);
        };
        if (active_choice.mode == WardrobeSlotMode::Custom) {
            detail_label = lang_.format1("wardrobe_wearing", L"Wearing: {0}", utf8_to_wide(lookup_slot_label(active_choice.part_name)));
        } else if (active_choice.mode == WardrobeSlotMode::Hidden) {
            detail_label = tr("wardrobe_slot_hidden", L"Slot Hidden");
        } else if (!snap.live_attached_part[sidx].empty()) {
            detail_label = lang_.format1("wardrobe_default", L"Default: {0}", utf8_to_wide(lookup_slot_label(snap.live_attached_part[sidx])));
        } else {
            detail_label = can_edit
                ? tr("wardrobe_hint_live", L"Click any tile to equip live")
                : tr("wardrobe_hint_away", L"Approach or summon your spouse to customize");
        }
    }
    draw_text_d2d(rt, br, f_small, D2D1::RectF(info_bar.left + 10.0f, info_bar.top, info_bar.right - 10.0f, info_bar.bottom),
        detail_label, kColMuted);

    br->Release();
}

void SpouseWardrobeOverlay::paint_settings_tab(void* rt_ptr, const WardrobeUiSnapshot& snap, float body_top, float body_bot) {
    auto* rt = reinterpret_cast<ID2D1RenderTarget*>(rt_ptr);
    ID2D1SolidColorBrush* br = nullptr;
    if (FAILED(rt->CreateSolidColorBrush(kColText, &br)) || !br) return;

    auto* f_bold  = reinterpret_cast<IDWriteTextFormat*>(tf_bold_);
    auto* f_norm  = reinterpret_cast<IDWriteTextFormat*>(tf_norm_);
    auto* f_small = reinterpret_cast<IDWriteTextFormat*>(tf_small_);

    auto push_hit = [&](const D2D1_RECT_F& rc, HitRect::Kind kind, int idx = 0) {
        hit_rects_.push_back(HitRect{
            static_cast<int>(rc.left), static_cast<int>(rc.top),
            static_cast<int>(rc.right), static_cast<int>(rc.bottom), kind, idx});
    };
    auto is_hov = [&]() -> bool { return hover_hit_idx_ == static_cast<int>(hit_rects_.size()); };

    const auto& c = snap.config;
    struct SettingItem {
        bool is_stepper;
        int id;
        const wchar_t* label;
        bool on;
        uint32_t value;
        const wchar_t* unit;
        const wchar_t* value_text;
    };
    std::wstring ui_scale_str;
    if (c.ui_scale_percent == 0u) {
        const int eff_pct = static_cast<int>(std::lround(ui_scale_ * 100.0f));
        ui_scale_str = lang_.format1("set_auto_pct", L"Auto ({0}%)", std::to_wstring(eff_pct));
    } else {
        ui_scale_str = std::to_wstring(c.ui_scale_percent) + L"%";
    }
    const std::wstring lang_label_str = current_language_display_label(c.language_code);
    const SettingItem items[kSettingsItemCount] = {
        {false, 0,  tr("set_enabled", L"Mod Enabled (Master Switch)"), c.enabled, 0, L"", nullptr},
        {true,  15, tr("set_language", L"Hub Language"), false, 0, L"", lang_label_str.c_str()},
        {true,  14, tr("set_ui_scale", L"UI & Subtitle Scale (DLDSR / 4K)"), false, 0, L"", ui_scale_str.c_str()},
        {false, 1,  tr("set_preserve_witches", L"Keep Witch Shops After Marriage"), c.preserve_witches, 0, L"", nullptr},
        {false, 2,  tr("set_preserve_all_jobs", L"Keep All Job NPC Services"), c.preserve_all_job_npcs, 0, L"", nullptr},
        {false, 3,  tr("set_live_guard", L"Live Married Interaction Guard"), c.live_dynamic_guard, 0, L"", nullptr},
        {false, 4,  tr("set_romance", L"Spouse Romance (Hug & Kiss)"), c.enable_romance_interactions, 0, L"", nullptr},
        {false, 22, tr("set_real_lip_kiss", L"Real Lip-to-Lip Kiss (Replaces Cheek Kiss)"), c.enable_real_lip_kiss, 0, L"", nullptr},
        {false, 23, tr("set_relabel_kiss", L"Relabel 'Cheek Kiss' Prompt to 'Kiss'"), c.relabel_cheek_kiss_prompt, 0, L"", nullptr},
        {false, 5,  tr("set_companion_orders", L"Companion Follow Radial Orders"), c.enable_companion_orders, 0, L"", nullptr},
        {false, 6,  tr("set_auto_follow", L"Auto-Follow When Summoned"), c.auto_follow_on_summon, 0, L"", nullptr},
        {false, 7,  tr("set_affection_buff", L"Affection Buff on Hug / Kiss"), c.enable_affection_buff, 0, L"", nullptr},
        {false, 8,  tr("set_fix_pronouns", L"Fix NPC Chat Pronouns (he / she)"), c.fix_npc_pronouns, 0, L"", nullptr},
        {false, 9,  tr("set_banter", L"Spouse Banter & Greetings"), c.enable_banter, 0, L"", nullptr},
        {false, 10, tr("set_native_barks", L"Voiced Vanilla Spouse Barks"), c.enable_native_voice_barks, 0, L"", nullptr},
        {false, 11, tr("set_subtitle_bar", L"Subtitle Banter Bar"), c.enable_custom_banter, 0, L"", nullptr},
        {false, 24, tr("set_custom_voices", L"Custom Voiced Banter Packs (.wav)"), c.enable_custom_voice_packs, 0, L"", nullptr},
        {true,  10, tr("set_witch_voice_profile", L"Witch Banter & Voice Pack"), false, 0, L"", witch_voice_profile_label(c.witch_voice_profile)},
        {false, 12, tr("set_spouse_combat", L"Spouse Combat Stance Control"), c.enable_spouse_combat, 0, L"", nullptr},
        {false, 13, tr("set_sync_aggro", L"Assist Player Targets in Combat"), c.sync_player_aggro_in_fight_mode, 0, L"", nullptr},
        {false, 20, tr("set_witch_magic", L"Witch Elemental Combat Magic"), c.enable_witch_combat_magic, 0, L"", nullptr},
        {true,  9,  tr("set_witch_school_override", L"Witch Elemental School (Non-Witch)"), false, 0, L"", witch_school_override_label(c.witch_school_override)},
        {false, 21, tr("set_witch_blessing", L"Witch Elemental Player Blessing"), c.witch_magic_blessing_player, 0, L"", nullptr},
        {true,  11, tr("set_aura_mode", L"Witch Elemental Aura Mode"), false, 0, L"", aura_mode_label(c.aura_mode)},
        {true,  12, tr("set_aura_scale", L"Witch Elemental Aura Scale"), false, c.aura_scale_percent, L"%", nullptr},
        {true,  13, tr("set_aura_pulse", L"Aura Hand Accent Pulse Interval"), false, c.aura_hand_pulse_ms, L"ms", nullptr},
        {false, 14, tr("set_auto_equip_weapon", L"Auto-Equip Saved Spouse Weapon"), c.auto_equip_weapon, 0, L"", nullptr},
        {false, 15, tr("set_ride_together", L"Ride Together (Horse & Wyvern)"), c.enable_ride_together, 0, L"", nullptr},
        {false, 16, tr("set_auto_mount", L"Auto-Mount With Player"), c.auto_ride_with_player, 0, L"", nullptr},
        {false, 17, tr("set_wardrobe", L"Spouse Wardrobe Customization"), c.enable_spouse_wardrobe, 0, L"", nullptr},
        {false, 18, tr("set_remember_outfit", L"Remember Outfit Across Loads"), c.auto_apply_saved_outfit, 0, L"", nullptr},
        {false, 25, tr("set_mind", L"Companion Mind (Emotions & Memory)"), c.enable_companion_mind, 0, L"", nullptr},
        {false, 26, tr("set_mind_expressions", L"Continuous Procedural Facial Expressions"), c.enable_mind_expressions, 0, L"", nullptr},
        {false, 27, tr("set_mind_reactions", L"World, Combat, HP & Weather Reactions"), c.enable_mind_reactions, 0, L"", nullptr},
        {false, 28, tr("set_mind_autonomy", L"Autonomous Utility AI Decisions"), c.enable_mind_autonomy, 0, L"", nullptr},
        {false, 29, tr("set_mind_auto_combat", L"Autonomous Combat & Blessing Choices"), c.mind_allow_autonomous_combat, 0, L"", nullptr},
        {false, 30, tr("set_mind_auto_affection", L"Autonomous Spontaneous Affection"), c.mind_allow_autonomous_affection, 0, L"", nullptr},
        {false, 19, tr("set_audio_feedback", L"Menu Click Sound Effects"), c.audio_feedback, 0, L"", nullptr},
        {true,  4,  tr("set_kiss_duration", L"Direct Kiss Duration"), false, c.kiss_duration_seconds, L"s", nullptr},
        {true,  5,  tr("set_kiss_tilt", L"Kiss Head Tilt Angle"), false, c.kiss_head_tilt_degrees, L"\x00B0", nullptr},
        {true,  6,  tr("set_voice_volume", L"Custom Voice Volume"), false, c.custom_voice_volume_percent, L"%", nullptr},
        {true,  7,  tr("set_autonomy_cd", L"Autonomy Decision Cooldown"), false, c.mind_autonomy_cooldown_seconds, L"s", nullptr},
        {true,  8,  tr("set_expr_strength", L"Facial Expression Strength"), false, c.mind_expression_intensity_percent, L"%", nullptr},
        {true,  0,  tr("set_banter_cd", L"Banter Cooldown"), false, c.banter_cooldown_seconds, L"s", nullptr},
        {true,  1,  tr("set_idle_banter", L"Idle Banter Interval"), false, c.idle_banter_interval_seconds, L"s", nullptr},
        {true,  2,  tr("set_affection_cd", L"Affection Buff Cooldown"), false, c.affection_buff_cooldown_seconds, L"s", nullptr},
        {true,  3,  tr("set_witch_magic_cd", L"Witch Magic Cooldown"), false, c.witch_magic_cooldown_seconds, L"s", nullptr},
    };

    const int max_scroll = std::max(0, kSettingsItemCount - kSettingsVisibleRows);
    settings_scroll_ = std::clamp(settings_scroll_, 0, max_scroll);

    const float x0 = kPad;
    const float sb_w = 10.0f;
    const float x1 = static_cast<float>(kWinW) - kPad - sb_w - 10.0f;
    const float y0 = body_top + 6.0f;
    const float row_h = (body_bot - y0 - 4.0f) / static_cast<float>(kSettingsVisibleRows);

    // Scrollbar
    scroll_track_top_ = static_cast<int>(y0);
    scroll_track_bot_ = static_cast<int>(body_bot - 4.0f);
    const D2D1_RECT_F track_rc = D2D1::RectF(static_cast<float>(kWinW) - kPad - sb_w, y0, static_cast<float>(kWinW) - kPad, body_bot - 4.0f);
    draw_rrect(rt, br, track_rc, 5.0f, kColPanel, kColBorderDim, 1.0f);
    const float track_h = std::max(1.0f, track_rc.bottom - track_rc.top);
    const float thumb_h = std::clamp((track_h * kSettingsVisibleRows) / static_cast<float>(kSettingsItemCount), 32.0f, track_h);
    scroll_thumb_h_ = static_cast<int>(thumb_h);
    const float travel = std::max(0.0f, track_h - thumb_h);
    const float thumb_y = track_rc.top + (max_scroll > 0 ? (settings_scroll_ * travel) / static_cast<float>(max_scroll) : 0.0f);
    const D2D1_RECT_F thumb_rc = D2D1::RectF(track_rc.left + 1.0f, thumb_y, track_rc.right - 1.0f, thumb_y + thumb_h);
    draw_rrect(rt, br, thumb_rc, 4.0f, dragging_scroll_ ? kColGoldBright : kColGoldMuted, kColGold, 0.5f);
    push_hit(thumb_rc, HitRect::Kind::ScrollThumb);
    push_hit(track_rc, HitRect::Kind::ScrollTrack);

    for (int r = 0; r < kSettingsVisibleRows; ++r) {
        const int idx = settings_scroll_ + r;
        if (idx >= kSettingsItemCount) break;
        const auto& it = items[idx];
        const D2D1_RECT_F rc = D2D1::RectF(x0, y0 + r * row_h, x1, y0 + (r + 1) * row_h - 5.0f);

        if (!it.is_stepper) {
            const bool hov = is_hov();
            draw_rrect(rt, br, rc, 7.0f, hov ? kColCardHover : kColCard, hov ? kColGold : kColBorderDim, 1.0f);
            draw_text_d2d(rt, br, f_norm, D2D1::RectF(rc.left + 14.0f, rc.top, rc.right - 56.0f, rc.bottom),
                it.label, it.on ? kColText : kColMuted);
            const float cy = (rc.top + rc.bottom) * 0.5f;
            draw_pill_switch_d2d(rt, br, D2D1::RectF(rc.right - 46.0f, cy - 9.0f, rc.right - 12.0f, cy + 9.0f), it.on, hov);
            push_hit(rc, HitRect::Kind::ToggleChip, it.id);
        } else {
            const bool is_text_stepper = (it.value_text != nullptr && it.value_text[0] != L'\0');
            const float minus_l = is_text_stepper ? (rc.right - 178.0f) : (rc.right - 104.0f);
            const float minus_r = minus_l + 24.0f;
            const float val_l = minus_r + 2.0f;
            const float val_r = rc.right - 38.0f;
            draw_rrect(rt, br, rc, 7.0f, kColCard, kColBorderDim, 1.0f);
            draw_text_d2d(rt, br, f_norm, D2D1::RectF(rc.left + 14.0f, rc.top, minus_l - 8.0f, rc.bottom),
                it.label, kColText);
            const float cy = (rc.top + rc.bottom) * 0.5f;
            const D2D1_RECT_F mrc = D2D1::RectF(minus_l, cy - 11.0f, minus_r, cy + 11.0f);
            const bool mhov = is_hov();
            draw_rrect(rt, br, mrc, 5.0f, mhov ? kColCardHover : kColPanel, mhov ? kColGold : kColBorder, 1.0f);
            draw_text_d2d(rt, br, f_bold, mrc, L"-", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
            push_hit(mrc, HitRect::Kind::StepperMinus, it.id);

            if (is_text_stepper) {
                draw_text_d2d(rt, br, f_bold, D2D1::RectF(val_l, rc.top, val_r, rc.bottom),
                    it.value_text, kColGoldBright, DWRITE_TEXT_ALIGNMENT_CENTER);
            } else {
                wchar_t vbuf[24]{};
                swprintf_s(vbuf, L"%u%ls", it.value, it.unit);
                draw_text_d2d(rt, br, f_bold, D2D1::RectF(val_l, rc.top, val_r, rc.bottom),
                    vbuf, kColGoldBright, DWRITE_TEXT_ALIGNMENT_CENTER);
            }

            const D2D1_RECT_F prc = D2D1::RectF(rc.right - 36.0f, cy - 11.0f, rc.right - 12.0f, cy + 11.0f);
            const bool phov = is_hov();
            draw_rrect(rt, br, prc, 5.0f, phov ? kColCardHover : kColPanel, phov ? kColGold : kColBorder, 1.0f);
            draw_text_d2d(rt, br, f_bold, prc, L"+", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
            push_hit(prc, HitRect::Kind::StepperPlus, it.id);
        }
    }

    (void)f_small;
    br->Release();
}

void SpouseWardrobeOverlay::paint_aura_tab(void* rt_ptr, const WardrobeUiSnapshot& snap, float body_top, float body_bot) {
    auto* rt = reinterpret_cast<ID2D1RenderTarget*>(rt_ptr);
    ID2D1SolidColorBrush* br = nullptr;
    if (FAILED(rt->CreateSolidColorBrush(kColText, &br)) || !br) return;

    auto* f_bold  = reinterpret_cast<IDWriteTextFormat*>(tf_bold_);
    auto* f_norm  = reinterpret_cast<IDWriteTextFormat*>(tf_norm_);
    auto* f_small = reinterpret_cast<IDWriteTextFormat*>(tf_small_);
    auto* f_tiny  = reinterpret_cast<IDWriteTextFormat*>(tf_tiny_);

    auto push_hit = [&](const D2D1_RECT_F& rc, HitRect::Kind kind, int idx = 0) {
        hit_rects_.push_back(HitRect{
            static_cast<int>(rc.left), static_cast<int>(rc.top),
            static_cast<int>(rc.right), static_cast<int>(rc.bottom), kind, idx});
    };
    auto is_hov = [&]() -> bool { return hover_hit_idx_ == static_cast<int>(hit_rects_.size()); };

    const float x0 = kPad;
    const float x1 = static_cast<float>(kWinW) - kPad;
    const float w = x1 - x0;
    float y = body_top + 4.0f;

    const int sidx = std::clamp(aura_school_idx_, 0, static_cast<int>(kAuraSchoolCount) - 1);
    const int lidx = std::clamp(aura_layer_idx_, 0, static_cast<int>(kAuraLayerCount) - 1);
    const WitchSchool sel_school = aura_index_to_witch_school(sidx);
    const AuraLayerConfig lc = clamp_aura_layer_config(
        snap.config.aura_profiles[static_cast<size_t>(sidx)].layers[static_cast<size_t>(lidx)]);

    // 1. Top status + global Aura Mode & Scale controls card.
    {
        const float ch = 60.0f;
        const D2D1_RECT_F card = D2D1::RectF(x0, y, x1, y + ch);
        draw_rrect(rt, br, card, 8.0f, kColPanel, kColBorder, 1.0f);

        const std::wstring eff_school_w = (snap.spouse_native_school != WitchSchool::None)
            ? utf8_to_wide(witch_school_name(snap.spouse_native_school))
            : L"None (Set School in Settings)";
        wchar_t top_line[180]{};
        swprintf_s(top_line, L"Active School: %ls   |   Live: L1=%u  L2=%u  L3=%u",
            eff_school_w.c_str(),
            snap.aura_live_keys[0], snap.aura_live_keys[1], snap.aura_live_keys[2]);
        draw_text_d2d(rt, br, f_small, D2D1::RectF(x0 + 10.0f, y + 4.0f, x1 - 10.0f, y + 23.0f),
            top_line, kColGoldBright);

        const float row_y0 = y + 27.0f;
        const float row_y1 = y + 53.0f;
        // Left half: Aura Mode stepper (stepper_id = 11)
        draw_text_d2d(rt, br, f_tiny, D2D1::RectF(x0 + 10.0f, row_y0, x0 + 82.0f, row_y1), L"AURA MODE:", kColMuted);
        const D2D1_RECT_F m_min = D2D1::RectF(x0 + 84.0f, row_y0 + 2.0f, x0 + 106.0f, row_y1 - 2.0f);
        const bool h_mm = is_hov();
        draw_rrect(rt, br, m_min, 4.0f, h_mm ? kColCardHover : kColCard, h_mm ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_bold, m_min, L"-", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(m_min, HitRect::Kind::StepperMinus, 11);

        draw_text_d2d(rt, br, f_bold, D2D1::RectF(x0 + 108.0f, row_y0, x0 + 216.0f, row_y1),
            aura_mode_label(snap.config.aura_mode),
            snap.config.aura_mode == AuraMode::Off ? kColMuted : kColGreen, DWRITE_TEXT_ALIGNMENT_CENTER);

        const D2D1_RECT_F m_pls = D2D1::RectF(x0 + 218.0f, row_y0 + 2.0f, x0 + 240.0f, row_y1 - 2.0f);
        const bool h_mp = is_hov();
        draw_rrect(rt, br, m_pls, 4.0f, h_mp ? kColCardHover : kColCard, h_mp ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_bold, m_pls, L"+", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(m_pls, HitRect::Kind::StepperPlus, 11);

        // Right half: Global Scale stepper (stepper_id = 12)
        const float sx0 = x0 + 266.0f;
        draw_text_d2d(rt, br, f_tiny, D2D1::RectF(sx0, row_y0, sx0 + 90.0f, row_y1), L"GLOBAL SCALE:", kColMuted);
        const D2D1_RECT_F s_min = D2D1::RectF(sx0 + 94.0f, row_y0 + 2.0f, sx0 + 116.0f, row_y1 - 2.0f);
        const bool h_sm = is_hov();
        draw_rrect(rt, br, s_min, 4.0f, h_sm ? kColCardHover : kColCard, h_sm ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_bold, s_min, L"-", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(s_min, HitRect::Kind::StepperMinus, 12);

        wchar_t sc_buf[24]{};
        swprintf_s(sc_buf, L"%u%%", snap.config.aura_scale_percent);
        draw_text_d2d(rt, br, f_bold, D2D1::RectF(sx0 + 118.0f, row_y0, x1 - 34.0f, row_y1),
            sc_buf, kColGoldBright, DWRITE_TEXT_ALIGNMENT_CENTER);

        const D2D1_RECT_F s_pls = D2D1::RectF(x1 - 32.0f, row_y0 + 2.0f, x1 - 10.0f, row_y1 - 2.0f);
        const bool h_sp = is_hov();
        draw_rrect(rt, br, s_pls, 4.0f, h_sp ? kColCardHover : kColCard, h_sp ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_bold, s_pls, L"+", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(s_pls, HitRect::Kind::StepperPlus, 12);

        y += ch + 6.0f;
    }

    // 2. School selector pills (Power | Wisdom | Goodness | Modesty).
    {
        const float ph = 28.0f;
        const float gap = 6.0f;
        const float pw = (w - gap * 3.0f) / 4.0f;
        for (int i = 0; i < static_cast<int>(kAuraSchoolCount); ++i) {
            const D2D1_RECT_F rc = D2D1::RectF(x0 + i * (pw + gap), y, x0 + i * (pw + gap) + pw, y + ph);
            const bool sel = (i == sidx);
            const bool hov = is_hov();
            draw_rrect(rt, br, rc, 6.0f, sel ? kColCardActive : (hov ? kColCardHover : kColCard),
                sel ? kColGoldBright : (hov ? kColGold : kColBorderDim), sel ? 1.25f : 1.0f);
            draw_text_d2d(rt, br, sel ? f_bold : f_small, rc, aura_school_short_label(i),
                sel ? kColGoldBright : kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
            push_hit(rc, HitRect::Kind::AuraSchoolTab, i);
        }
        y += ph + 6.0f;
    }

    // 3. Layer selector pills (L1 | L2 | L3).
    {
        const float ph = 26.0f;
        const float gap = 6.0f;
        const float pw = (w - gap * 2.0f) / 3.0f;
        for (int i = 0; i < static_cast<int>(kAuraLayerCount); ++i) {
            const D2D1_RECT_F rc = D2D1::RectF(x0 + i * (pw + gap), y, x0 + i * (pw + gap) + pw, y + ph);
            const bool sel = (i == lidx);
            const bool hov = is_hov();
            draw_rrect(rt, br, rc, 6.0f, sel ? kColCardActive : (hov ? kColCardHover : kColCard),
                sel ? kColGold : (hov ? kColGoldMuted : kColBorderDim), sel ? 1.25f : 1.0f);
            draw_text_d2d(rt, br, sel ? f_bold : f_small, rc, aura_layer_short_label(i),
                sel ? kColGoldBright : kColMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
            push_hit(rc, HitRect::Kind::AuraLayerTab, i);
        }
        y += ph + 6.0f;
    }

    // 4. EffectInfo Key Picker Card (Curated cycler + Engine Asset Name + Direct Numeric ID + Prev/Next Valid + Test/Detach/Blacklist).
    {
        const float ch = 136.0f;
        const D2D1_RECT_F card = D2D1::RectF(x0, y, x1, y + ch);
        draw_rrect(rt, br, card, 8.0f, kColPanel, kColBorder, 1.0f);

        // Row A: Curated Candidate Cycler
        const float r1y0 = y + 6.0f;
        const float r1y1 = r1y0 + 26.0f;
        draw_text_d2d(rt, br, f_tiny, D2D1::RectF(x0 + 10.0f, r1y0, x0 + 82.0f, r1y1), L"CURATED ID:", kColMuted);
        const D2D1_RECT_F c_prev = D2D1::RectF(x0 + 84.0f, r1y0 + 2.0f, x0 + 112.0f, r1y1 - 2.0f);
        const bool h_cp = is_hov();
        draw_rrect(rt, br, c_prev, 5.0f, h_cp ? kColCardHover : kColCard, h_cp ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_bold, c_prev, L"<", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(c_prev, HitRect::Kind::AuraCandPrev);

        const std::wstring cand_lbl = utf8_to_wide(find_aura_candidate_label(sel_school, lc.effect_key));
        wchar_t cand_txt[160]{};
        swprintf_s(cand_txt, L"%ls  (%u)", cand_lbl.c_str(), lc.effect_key);
        const D2D1_RECT_F c_mid = D2D1::RectF(x0 + 116.0f, r1y0 + 2.0f, x1 - 42.0f, r1y1 - 2.0f);
        draw_rrect(rt, br, c_mid, 5.0f, kColCard, kColBorderDim, 1.0f);
        draw_text_d2d(rt, br, f_small, c_mid, cand_txt,
            lc.effect_key == 0u ? kColMuted : kColGoldBright, DWRITE_TEXT_ALIGNMENT_CENTER);

        const D2D1_RECT_F c_next = D2D1::RectF(x1 - 38.0f, r1y0 + 2.0f, x1 - 10.0f, r1y1 - 2.0f);
        const bool h_cn = is_hov();
        draw_rrect(rt, br, c_next, 5.0f, h_cn ? kColCardHover : kColCard, h_cn ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_bold, c_next, L">", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(c_next, HitRect::Kind::AuraCandNext);

        // Row A2: Verified native EffectInfo engine asset name readout
        const float r1b_y0 = r1y1 + 2.0f;
        const float r1b_y1 = r1b_y0 + 15.0f;
        const char* eng_nm = find_aura_engine_name(lc.effect_key);
        const std::wstring eng_line = (eng_nm && eng_nm[0] != '\0')
            ? (L"Asset: " + utf8_to_wide(eng_nm))
            : (lc.effect_key == 0u ? L"Asset: (layer disabled)" : L"Asset: Custom engine EffectInfo key");
        draw_text_d2d(rt, br, f_tiny, D2D1::RectF(x0 + 84.0f, r1b_y0, x1 - 10.0f, r1b_y1), eng_line, kColMuted);

        // Row B: Direct Numeric Input + Prev/Next Valid EffectInfo Key Stepper
        const float r2y0 = r1b_y1 + 5.0f;
        const float r2y1 = r2y0 + 28.0f;
        draw_text_d2d(rt, br, f_tiny, D2D1::RectF(x0 + 10.0f, r2y0, x0 + 82.0f, r2y1), L"DIRECT KEY:", kColMuted);
        const D2D1_RECT_F kbox = D2D1::RectF(x0 + 84.0f, r2y0 + 2.0f, x0 + 186.0f, r2y1 - 2.0f);
        const bool h_kb = is_hov();
        draw_rrect(rt, br, kbox, 5.0f, kColBg, aura_key_focused_ ? kColGoldBright : (h_kb ? kColGold : kColBorder), 1.0f);
        const std::wstring key_disp = aura_key_focused_
            ? (utf8_to_wide(aura_key_input_) + L"|")
            : utf8_to_wide(aura_key_input_.empty() ? std::to_string(lc.effect_key) : aura_key_input_);
        draw_text_d2d(rt, br, f_norm, D2D1::RectF(kbox.left + 8.0f, kbox.top, kbox.right - 6.0f, kbox.bottom),
            key_disp, kColText);
        push_hit(kbox, HitRect::Kind::AuraKeyBox);

        const D2D1_RECT_F kapp = D2D1::RectF(x0 + 190.0f, r2y0 + 2.0f, x0 + 244.0f, r2y1 - 2.0f);
        const bool h_ka = is_hov();
        draw_rrect(rt, br, kapp, 5.0f, h_ka ? kColCardHover : kColCard, h_ka ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_tiny, kapp, L"APPLY", kColGoldBright, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(kapp, HitRect::Kind::AuraKeyApply);

        const D2D1_RECT_F v_prev = D2D1::RectF(x0 + 256.0f, r2y0 + 2.0f, x0 + 332.0f, r2y1 - 2.0f);
        const bool h_vp = is_hov();
        draw_rrect(rt, br, v_prev, 5.0f, h_vp ? kColCardHover : kColCard, h_vp ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_tiny, v_prev, L"< PREV VALID", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(v_prev, HitRect::Kind::AuraValidPrev);

        wchar_t valid_pos[40]{};
        if (snap.valid_effect_keys.empty()) {
            swprintf_s(valid_pos, L"0 keys");
        } else {
            auto it = std::lower_bound(snap.valid_effect_keys.begin(), snap.valid_effect_keys.end(), lc.effect_key);
            if (it != snap.valid_effect_keys.end() && *it == lc.effect_key) {
                swprintf_s(valid_pos, L"#%zu/%zu", static_cast<size_t>(it - snap.valid_effect_keys.begin()) + 1u, snap.valid_effect_keys.size());
            } else {
                swprintf_s(valid_pos, L"%zu valid", snap.valid_effect_keys.size());
            }
        }
        draw_text_d2d(rt, br, f_tiny, D2D1::RectF(x0 + 334.0f, r2y0, x1 - 88.0f, r2y1),
            valid_pos, kColMuted, DWRITE_TEXT_ALIGNMENT_CENTER);

        const D2D1_RECT_F v_next = D2D1::RectF(x1 - 86.0f, r2y0 + 2.0f, x1 - 10.0f, r2y1 - 2.0f);
        const bool h_vn = is_hov();
        draw_rrect(rt, br, v_next, 5.0f, h_vn ? kColCardHover : kColCard, h_vn ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_tiny, v_next, L"NEXT VALID >", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(v_next, HitRect::Kind::AuraValidNext);

        // Row C: Test ON/OFF, Detach All, Blacklist Key
        const float r3y0 = r2y1 + 10.0f;
        const float r3y1 = r3y0 + 32.0f;
        const float bw = (w - 20.0f - 16.0f) / 3.0f;

        const D2D1_RECT_F b_test = D2D1::RectF(x0 + 10.0f, r3y0, x0 + 10.0f + bw, r3y1);
        const bool h_bt = is_hov();
        const bool prev_on = aura_preview_on_;
        draw_rrect(rt, br, b_test, 6.0f, prev_on ? kColGreenBg : (h_bt ? kColCardHover : kColCard),
            prev_on ? kColGreen : (h_bt ? kColGold : kColBorder), 1.15f);
        draw_text_d2d(rt, br, f_bold, b_test, prev_on ? L"Test ON (Isolate)" : L"Test OFF",
            prev_on ? kColGreen : kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(b_test, HitRect::Kind::AuraTestToggle);

        const D2D1_RECT_F b_det = D2D1::RectF(b_test.right + 8.0f, r3y0, b_test.right + 8.0f + bw, r3y1);
        const bool h_bd = is_hov();
        draw_rrect(rt, br, b_det, 6.0f, h_bd ? kColCardHover : kColCard, h_bd ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_bold, b_det, L"Detach All", kColGoldBright, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(b_det, HitRect::Kind::AuraDetachAll);

        const D2D1_RECT_F b_blk = D2D1::RectF(b_det.right + 8.0f, r3y0, x1 - 10.0f, r3y1);
        const bool h_bb = is_hov();
        draw_rrect(rt, br, b_blk, 6.0f, h_bb ? kColCrimsonBg : kColCard, h_bb ? kColCrimson : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_bold, b_blk, L"Blacklist Key", kColCrimson, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(b_blk, HitRect::Kind::AuraBlacklist);

        y += ch + 6.0f;
    }

    // 5. Anchor, Color Tint & Transform Sliders Card (applied on release or 200ms debounce, never per-frame).
    {
        const float ch = 194.0f;
        const D2D1_RECT_F card = D2D1::RectF(x0, y, x1, y + ch);
        draw_rrect(rt, br, card, 8.0f, kColPanel, kColBorder, 1.0f);

        // Row 1: Anchor selector
        const float ay0 = y + 6.0f;
        const float ay1 = ay0 + 26.0f;
        draw_text_d2d(rt, br, f_tiny, D2D1::RectF(x0 + 10.0f, ay0, x0 + 96.0f, ay1), L"ANCHOR / BONE:", kColMuted);
        const D2D1_RECT_F a_prev = D2D1::RectF(x0 + 100.0f, ay0 + 1.0f, x0 + 128.0f, ay1 - 1.0f);
        const bool h_ap = is_hov();
        draw_rrect(rt, br, a_prev, 5.0f, h_ap ? kColCardHover : kColCard, h_ap ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_bold, a_prev, L"<", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(a_prev, HitRect::Kind::AuraAnchorPrev);

        const D2D1_RECT_F a_mid = D2D1::RectF(x0 + 132.0f, ay0 + 1.0f, x1 - 42.0f, ay1 - 1.0f);
        draw_rrect(rt, br, a_mid, 5.0f, kColCard, kColBorderDim, 1.0f);
        draw_text_d2d(rt, br, f_small, a_mid, aura_anchor_label(lc.anchor),
            is_hand_aura_anchor(lc.anchor) ? kColGold : kColText, DWRITE_TEXT_ALIGNMENT_CENTER);

        const D2D1_RECT_F a_next = D2D1::RectF(x1 - 38.0f, ay0 + 1.0f, x1 - 10.0f, ay1 - 1.0f);
        const bool h_an = is_hov();
        draw_rrect(rt, br, a_next, 5.0f, h_an ? kColCardHover : kColCard, h_an ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_bold, a_next, L">", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(a_next, HitRect::Kind::AuraAnchorNext);

        // Row 2: Native RGB Color Tint preset cycler with live color swatch
        const float ty0 = ay1 + 5.0f;
        const float ty1 = ty0 + 26.0f;
        draw_text_d2d(rt, br, f_tiny, D2D1::RectF(x0 + 10.0f, ty0, x0 + 96.0f, ty1), L"COLOR TINT:", kColMuted);
        const D2D1_RECT_F t_prev = D2D1::RectF(x0 + 100.0f, ty0 + 1.0f, x0 + 128.0f, ty1 - 1.0f);
        const bool h_tp = is_hov();
        draw_rrect(rt, br, t_prev, 5.0f, h_tp ? kColCardHover : kColCard, h_tp ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_bold, t_prev, L"<", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(t_prev, HitRect::Kind::AuraTintPrev);

        const D2D1_RECT_F t_mid = D2D1::RectF(x0 + 132.0f, ty0 + 1.0f, x1 - 42.0f, ty1 - 1.0f);
        draw_rrect(rt, br, t_mid, 5.0f, kColCard, kColBorderDim, 1.0f);
        if (lc.tint_rgb != kAuraTintNative) {
            const float sr = static_cast<float>((lc.tint_rgb >> 16u) & 0xFFu) / 255.0f;
            const float sg = static_cast<float>((lc.tint_rgb >> 8u) & 0xFFu) / 255.0f;
            const float sb = static_cast<float>(lc.tint_rgb & 0xFFu) / 255.0f;
            const D2D1_RECT_F sw_rc = D2D1::RectF(t_mid.left + 8.0f, ty0 + 5.0f, t_mid.left + 24.0f, ty1 - 5.0f);
            draw_rrect(rt, br, sw_rc, 4.0f, D2D1::ColorF(sr, sg, sb, 1.0f), kColBorder, 1.0f);
        }
        const std::wstring tint_lbl = utf8_to_wide(find_aura_tint_label(lc.tint_rgb));
        const std::wstring tint_hex = utf8_to_wide(format_aura_tint_hex(lc.tint_rgb));
        const std::wstring tint_txt = (lc.tint_rgb == kAuraTintNative)
            ? tint_lbl
            : (tint_lbl + L"  (#" + tint_hex + L")");
        draw_text_d2d(rt, br, f_small, D2D1::RectF(t_mid.left + 26.0f, ty0 + 1.0f, t_mid.right - 6.0f, ty1 - 1.0f),
            tint_txt, lc.tint_rgb == kAuraTintNative ? kColMuted : kColGoldBright, DWRITE_TEXT_ALIGNMENT_CENTER);

        const D2D1_RECT_F t_next = D2D1::RectF(x1 - 38.0f, ty0 + 1.0f, x1 - 10.0f, ty1 - 1.0f);
        const bool h_tn = is_hov();
        draw_rrect(rt, br, t_next, 5.0f, h_tn ? kColCardHover : kColCard, h_tn ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_bold, t_next, L">", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(t_next, HitRect::Kind::AuraTintNext);

        // 4 Draggable Sliders: Side X, Height Y, Depth Z, Layer Scale
        struct SliderDef {
            const wchar_t* label;
            float norm;
            std::wstring val_str;
        };
        wchar_t bx[32]{}, by[48]{}, bz[32]{}, bs[32]{};
        swprintf_s(bx, L"%+.2fm", static_cast<double>(lc.offset_x));
        const float eff_y = aura_anchor_base_y(lc.anchor) + lc.offset_y;
        swprintf_s(by, L"%+.2fm (%.2fm)", static_cast<double>(lc.offset_y), static_cast<double>(eff_y));
        swprintf_s(bz, L"%+.2fm", static_cast<double>(lc.offset_z));
        swprintf_s(bs, L"%u%%", lc.scale_pct);

        const SliderDef sliders[4] = {
            {L"Side X",      std::clamp((lc.offset_x + 1.00f) / 2.00f, 0.0f, 1.0f), bx},
            {L"Height Y",    std::clamp((lc.offset_y + 0.50f) / 2.00f, 0.0f, 1.0f), by},
            {L"Depth Z",     std::clamp((lc.offset_z + 1.00f) / 2.00f, 0.0f, 1.0f), bz},
            {L"Layer Scale", std::clamp((static_cast<float>(lc.scale_pct) - 5.0f) / 195.0f, 0.0f, 1.0f), bs},
        };

        const float sy_start = ty1 + 6.0f;
        const float srow_h = 29.0f;
        for (int i = 0; i < 4; ++i) {
            const float sy0 = sy_start + i * srow_h;
            const float sy1 = sy0 + 26.0f;
            const float cy = (sy0 + sy1) * 0.5f;

            draw_text_d2d(rt, br, f_small, D2D1::RectF(x0 + 10.0f, sy0, x0 + 94.0f, sy1), sliders[i].label, kColText);

            const D2D1_RECT_F s_min = D2D1::RectF(x0 + 96.0f, cy - 11.0f, x0 + 120.0f, cy + 11.0f);
            const bool h_m = is_hov();
            draw_rrect(rt, br, s_min, 4.0f, h_m ? kColCardHover : kColCard, h_m ? kColGold : kColBorder, 1.0f);
            draw_text_d2d(rt, br, f_bold, s_min, L"-", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
            push_hit(s_min, HitRect::Kind::AuraSliderMinus, i);

            const float bar_l = x0 + 128.0f;
            const float bar_r = x1 - 144.0f;
            aura_slider_left_[i] = static_cast<int>(bar_l);
            aura_slider_right_[i] = static_cast<int>(bar_r);
            const D2D1_RECT_F bar_hit = D2D1::RectF(bar_l - 4.0f, sy0, bar_r + 4.0f, sy1);
            const bool h_bar = is_hov() || (dragging_aura_slider_ == i);
            const D2D1_RECT_F track = D2D1::RectF(bar_l, cy - 3.0f, bar_r, cy + 3.0f);
            draw_rrect(rt, br, track, 3.0f, kColSwitchOff, kColBorderDim, 0.75f);
            const float kx = bar_l + (bar_r - bar_l) * sliders[i].norm;
            const D2D1_RECT_F fill = D2D1::RectF(bar_l, cy - 3.0f, kx, cy + 3.0f);
            br->SetColor(h_bar ? kColGoldBright : kColGold);
            rt->FillRoundedRectangle(D2D1::RoundedRect(fill, 3.0f, 3.0f), br);
            br->SetColor(h_bar ? kColKnob : kColGoldBright);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx, cy), 6.5f, 6.5f), br);
            push_hit(bar_hit, HitRect::Kind::AuraSliderBar, i);

            const D2D1_RECT_F s_pls = D2D1::RectF(bar_r + 8.0f, cy - 11.0f, bar_r + 32.0f, cy + 11.0f);
            const bool h_p = is_hov();
            draw_rrect(rt, br, s_pls, 4.0f, h_p ? kColCardHover : kColCard, h_p ? kColGold : kColBorder, 1.0f);
            draw_text_d2d(rt, br, f_bold, s_pls, L"+", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
            push_hit(s_pls, HitRect::Kind::AuraSliderPlus, i);

            draw_text_d2d(rt, br, f_tiny, D2D1::RectF(bar_r + 36.0f, sy0, x1 - 8.0f, sy1),
                sliders[i].val_str, kColGoldBright, DWRITE_TEXT_ALIGNMENT_TRAILING);
        }

        y += ch + 8.0f;
    }

    // 6. Footer Action Row: Save to INI | Reset Layer | Reset School
    {
        const float fh = 32.0f;
        const float f_y0 = std::min(y, body_bot - fh - 2.0f);
        const float f_y1 = f_y0 + fh;
        const float save_w = 240.0f;
        const float rest_w = (w - save_w - 16.0f) * 0.5f;

        const D2D1_RECT_F b_save = D2D1::RectF(x0, f_y0, x0 + save_w, f_y1);
        const bool h_sv = is_hov();
        draw_rrect(rt, br, b_save, 6.0f, h_sv ? kColCardHover : kColCardActive,
            h_sv ? kColGoldBright : kColGold, 1.25f);
        draw_text_d2d(rt, br, f_bold, b_save, L"Save Locked IDs to INI", kColGoldBright, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(b_save, HitRect::Kind::AuraSaveIni);

        const D2D1_RECT_F b_rl = D2D1::RectF(b_save.right + 8.0f, f_y0, b_save.right + 8.0f + rest_w, f_y1);
        const bool h_rl = is_hov();
        draw_rrect(rt, br, b_rl, 6.0f, h_rl ? kColCardHover : kColCard, h_rl ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_small, b_rl, L"Reset Layer", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(b_rl, HitRect::Kind::AuraResetLayer);

        const D2D1_RECT_F b_rs = D2D1::RectF(b_rl.right + 8.0f, f_y0, x1, f_y1);
        const bool h_rs = is_hov();
        draw_rrect(rt, br, b_rs, 6.0f, h_rs ? kColCardHover : kColCard, h_rs ? kColGold : kColBorder, 1.0f);
        draw_text_d2d(rt, br, f_small, b_rs, L"Reset School", kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(b_rs, HitRect::Kind::AuraResetSchool);
    }

    br->Release();
}

void SpouseWardrobeOverlay::paint_hotkeys_tab(void* rt_ptr, const WardrobeUiSnapshot& snap, float body_top, float body_bot) {
    auto* rt = reinterpret_cast<ID2D1RenderTarget*>(rt_ptr);
    ID2D1SolidColorBrush* br = nullptr;
    if (FAILED(rt->CreateSolidColorBrush(kColText, &br)) || !br) return;

    auto* f_bold  = reinterpret_cast<IDWriteTextFormat*>(tf_bold_);
    auto* f_small = reinterpret_cast<IDWriteTextFormat*>(tf_small_);
    auto* f_tiny  = reinterpret_cast<IDWriteTextFormat*>(tf_tiny_);

    auto push_hit = [&](const D2D1_RECT_F& rc, HitRect::Kind kind, int idx = 0) {
        hit_rects_.push_back(HitRect{
            static_cast<int>(rc.left), static_cast<int>(rc.top),
            static_cast<int>(rc.right), static_cast<int>(rc.bottom), kind, idx});
    };
    auto is_hov = [&]() -> bool { return hover_hit_idx_ == static_cast<int>(hit_rects_.size()); };

    const float x0 = kPad;
    const float x1 = static_cast<float>(kWinW) - kPad;
    draw_text_d2d(rt, br, f_tiny, D2D1::RectF(x0 + 2.0f, body_top + 4.0f, x1, body_top + 22.0f),
        tr("hk_hint", L"CLICK ANY ROW TO REBIND  |  ESC = CANCEL  |  BACKSPACE = CLEAR"), kColGoldMuted);

    struct HkRowDef { int slot; const wchar_t* title; bool required; };
    const HkRowDef rows[kHubHotkeySlotCount] = {
        {0,  tr("hk_open_hub", L"Open Spouse Hub"), true},
        {1,  tr("hk_open_wardrobe", L"Open Wardrobe Directly"), false},
        {2,  tr("hk_summon", L"Summon Spouse to Me"), false},
        {3,  tr("hk_kiss", L"Kiss Spouse (Lip-to-Lip)"), false},
        {4,  tr("hk_open_shop", L"Open Spouse Workshop / Shop"), false},
        {5,  tr("hk_toggle_follow", L"Toggle Spouse Follow"), false},
        {6,  tr("hk_toggle_combat", L"Toggle Combat Stance"), false},
        {7,  tr("hk_toggle_ride", L"Toggle Ride Together"), false},
        {8,  tr("hk_banter", L"Speak Spouse Banter"), false},
        {9,  tr("hk_equip_weapon", L"Equip Spouse Weapon"), false},
        {10, tr("hk_toggle_mod", L"Toggle Mod Enabled"), false},
        {11, tr("hk_save_diag", L"Save Diagnostic Log"), false},
    };

    const int cap_slot = capture_hotkey_slot_.load(std::memory_order_acquire);
    const uint32_t live_mods = live_capture_mods_.load(std::memory_order_acquire);
    const float start_y = body_top + 26.0f;
    const float rh = (body_bot - start_y - 4.0f) / static_cast<float>(kHubHotkeySlotCount);

    for (int i = 0; i < kHubHotkeySlotCount; ++i) {
        const float ry = start_y + i * rh;
        const bool is_cap = (cap_slot == rows[i].slot);
        const D2D1_RECT_F row_rc = D2D1::RectF(x0, ry, x1 - 66.0f, ry + rh - 6.0f);
        const bool hov = is_hov();
        draw_rrect(rt, br, row_rc, 7.0f, is_cap ? kColCardActive : (hov ? kColCardHover : kColCard),
            is_cap ? kColGoldBright : (hov ? kColGold : kColBorderDim), 1.0f);

        draw_text_d2d(rt, br, f_bold, D2D1::RectF(row_rc.left + 12.0f, row_rc.top, row_rc.right - 140.0f, row_rc.bottom),
            rows[i].title, kColText);

        const uint32_t hk = get_hotkey_by_slot(snap.config, rows[i].slot);
        const std::wstring key_label = is_cap ? nax::hk::format_capture_prompt_w(live_mods) : utf8_to_wide(hotkey_name(hk));
        const D2D1_RECT_F pill = D2D1::RectF(row_rc.right - 134.0f, row_rc.top + 6.0f, row_rc.right - 8.0f, row_rc.bottom - 6.0f);
        draw_rrect(rt, br, pill, 5.0f, kColPanel, is_cap ? kColGoldBright : (hk != 0u ? kColGold : kColBorderDim), 1.0f);
        draw_text_d2d(rt, br, f_tiny, pill, key_label, is_cap ? kColGoldBright : (hk != 0u ? kColGoldBright : kColMuted), DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(row_rc, HitRect::Kind::HotkeyRow, rows[i].slot);

        const D2D1_RECT_F clr_rc = D2D1::RectF(x1 - 58.0f, ry + 2.0f, x1, ry + rh - 8.0f);
        const bool chov = is_hov();
        draw_rrect(rt, br, clr_rc, 6.0f, chov ? kColCardHover : kColPanel, chov ? kColGold : kColBorderDim, 1.0f);
        draw_text_d2d(rt, br, f_small, clr_rc,
            rows[i].required ? tr("hk_btn_reset", L"Reset") : tr("hk_btn_clear", L"Clear"),
            chov ? kColText : kColMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(clr_rc, HitRect::Kind::HotkeyClear, rows[i].slot);
    }

    br->Release();
}

void SpouseWardrobeOverlay::paint_gear_tab(void* rt_ptr, const WardrobeUiSnapshot& snap, float body_top, float body_bot) {
    auto* rt = reinterpret_cast<ID2D1DCRenderTarget*>(rt_ptr);
    ID2D1SolidColorBrush* br = nullptr;
    if (FAILED(rt->CreateSolidColorBrush(kColText, &br)) || !br) return;

    auto* f_bold  = reinterpret_cast<IDWriteTextFormat*>(tf_bold_);
    auto* f_small = reinterpret_cast<IDWriteTextFormat*>(tf_small_);
    auto* f_tiny  = reinterpret_cast<IDWriteTextFormat*>(tf_tiny_);

    auto push_hit = [&](const D2D1_RECT_F& r, HitRect::Kind k, int idx = 0) {
        hit_rects_.push_back({static_cast<int>(r.left), static_cast<int>(r.top),
                              static_cast<int>(r.right), static_cast<int>(r.bottom), k, idx});
    };
    auto is_hov = [&]() -> bool { return hover_hit_idx_ == static_cast<int>(hit_rects_.size()); };

    const float x0 = kPad;
    const float x1 = static_cast<float>(kWinW) - kPad;
    float y = body_top + 4.0f;

    // 1. Live Companion RPG Stats Summary Card
    const auto& ls = snap.loadout_stats;
    const float stat_h = 54.0f;
    const D2D1_RECT_F stat_rc = D2D1::RectF(x0, y, x1, y + stat_h);
    draw_rrect(rt, br, stat_rc, 7.0f, kColPanel, kColBorder, 1.0f);
    const std::wstring school_w = (ls.native_school != WitchSchool::None)
        ? utf8_to_wide(witch_school_name(ls.native_school))
        : std::wstring(tr("loadout_native", L"Native"));
    wchar_t line1[220]{};
    swprintf_s(line1, L"Spellset: %ls   |   Power: %u%% (+%u pulse)   |   Haste: %u%% (%.1fs CD)   |   AoE: %u",
        school_w.c_str(),
        static_cast<unsigned>(ls.spell_power_pct),
        static_cast<unsigned>(ls.bonus_elemental_pulses),
        static_cast<unsigned>(ls.cast_speed_pct),
        static_cast<double>(ls.effective_cooldown_ms) / 1000.0,
        static_cast<unsigned>(ls.max_aoe_targets));
    draw_text_d2d(rt, br, f_small, D2D1::RectF(x0 + 10.0f, y + 6.0f, x1 - 10.0f, y + 26.0f),
        line1, kColGoldBright);

    std::wstring aura_str = tr("loadout_none", L"None");
    if (ls.has_party_rush_aura && ls.has_regen_aura) aura_str = tr("loadout_aura_both", L"Party Rush + Regen");
    else if (ls.has_party_rush_aura) aura_str = tr("loadout_aura_rush", L"Party Rush");
    else if (ls.has_regen_aura) aura_str = tr("loadout_aura_regen", L"Regen");
    wchar_t line2[220]{};
    swprintf_s(line2, L"Ward: %ls   |   Aura: %ls   |   Defense: %u%%   |   Support: %u%% (Heal <%u%%)",
        utf8_to_wide(loadout_ward_name(ls.active_ward)).c_str(),
        aura_str.c_str(),
        static_cast<unsigned>(ls.defense_pct),
        static_cast<unsigned>(ls.support_power_pct),
        static_cast<unsigned>(ls.heal_threshold_pct));
    draw_text_d2d(rt, br, f_tiny, D2D1::RectF(x0 + 10.0f, y + 28.0f, x1 - 10.0f, y + 48.0f),
        line2, kColMuted);
    y += stat_h + 8.0f;

    // 2. Slot pills: Focus | Relic | Vestment | Talisman
    const wchar_t* kCatLabels[4] = {
        tr("loadout_cat_focus", L"Focus"),
        tr("loadout_cat_relic", L"Relic"),
        tr("loadout_cat_vestment", L"Vestment"),
        tr("loadout_cat_talisman", L"Talisman"),
    };
    const float pill_gap = 6.0f;
    const float pill_w = (x1 - x0 - 3.0f * pill_gap) / 4.0f;
    const float pill_h = 26.0f;
    for (int c = 0; c < 4; ++c) {
        const D2D1_RECT_F pr = D2D1::RectF(x0 + c * (pill_w + pill_gap), y, x0 + c * (pill_w + pill_gap) + pill_w, y + pill_h);
        const bool sel = (static_cast<int>(selected_gear_cat_) == c);
        const bool hov = is_hov();
        draw_rrect(rt, br, pr, 6.0f, sel ? kColCardActive : (hov ? kColCardHover : kColPanel),
            sel ? kColGoldBright : (hov ? kColGold : kColBorderDim), sel ? 1.25f : 1.0f);
        wchar_t cbuf[64]{};
        swprintf_s(cbuf, L"%ls (%zu)", kCatLabels[c], snap.gear_by_cat[static_cast<size_t>(c)].size());
        draw_text_d2d(rt, br, f_tiny, pr, cbuf, sel ? kColGoldBright : (hov ? kColText : kColMuted), DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(pr, HitRect::Kind::GearCatTab, c);
    }
    y += pill_h + 8.0f;

    // 3. Search box + Clear Slot button + Active equipped line
    const float search_h = 26.0f;
    const float clear_btn_w = 104.0f;
    const D2D1_RECT_F sb = D2D1::RectF(x0, y, x1 - clear_btn_w - 8.0f, y + search_h);
    draw_rrect(rt, br, sb, 6.0f, kColPanel, search_focused_ ? kColGoldBright : kColBorder, search_focused_ ? 1.25f : 1.0f);
    const std::wstring q_disp = gear_search_query_.empty()
        ? (search_focused_ ? L"|" : tr("loadout_search_hint", L"Filter loadout items by name or stat..."))
        : (utf8_to_wide(gear_search_query_) + (search_focused_ ? L"|" : L""));
    draw_text_d2d(rt, br, f_small, D2D1::RectF(sb.left + 10.0f, sb.top, sb.right - 26.0f, sb.bottom),
        q_disp, gear_search_query_.empty() ? kColDimText : kColText);
    push_hit(sb, HitRect::Kind::SearchBox);
    if (!gear_search_query_.empty()) {
        const D2D1_RECT_F sc = D2D1::RectF(sb.right - 22.0f, sb.top + 2.0f, sb.right - 4.0f, sb.bottom - 2.0f);
        const bool hov = is_hov();
        draw_text_d2d(rt, br, f_tiny, sc, L"x", hov ? kColGoldBright : kColMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
        push_hit(sc, HitRect::Kind::SearchClear);
    }
    const D2D1_RECT_F clr_rc = D2D1::RectF(x1 - clear_btn_w, y, x1, y + search_h);
    const bool clr_hov = is_hov();
    draw_rrect(rt, br, clr_rc, 6.0f, clr_hov ? kColCrimsonBg : kColPanel, clr_hov ? kColCrimson : kColBorderDim, 1.0f);
    draw_text_d2d(rt, br, f_tiny, clr_rc, tr("loadout_clear_slot", L"Clear Slot"), clr_hov ? kColText : kColMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    push_hit(clr_rc, HitRect::Kind::BtnClearGearSlot);
    y += search_h + 6.0f;

    uint32_t active_key = 0u;
    switch (selected_gear_cat_) {
        case GearCategory::Weapon: active_key = snap.config.spouse_weapon_item_key; break;
        case GearCategory::Offhand: active_key = snap.config.spouse_offhand_item_key; break;
        case GearCategory::Armor: active_key = snap.config.spouse_armor_item_key; break;
        case GearCategory::Accessory: active_key = snap.config.spouse_accessory_item_key; break;
    }
    const auto& items = snap.gear_by_cat[static_cast<size_t>(selected_gear_cat_)];
    std::string active_label = "None (Native Defaults)";
    if (active_key != 0u) {
        for (const auto& it : items) {
            if (it.item_key == active_key) {
                active_label = it.label;
                break;
            }
        }
    }
    wchar_t cur_buf[192]{};
    swprintf_s(cur_buf, L"Equipped %ls: %ls",
        kCatLabels[static_cast<size_t>(selected_gear_cat_)], utf8_to_wide(active_label).c_str());
    draw_text_d2d(rt, br, f_tiny, D2D1::RectF(x0 + 2.0f, y, x1, y + 16.0f),
        cur_buf, active_key != 0u ? kColGold : kColMuted);
    y += 20.0f;

    // 4. Filter alphabetically sorted items by search query (matches name or stats)
    std::string qlow = gear_search_query_;
    for (char& ch : qlow) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    std::vector<int> filtered;
    filtered.reserve(items.size());
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        const auto& it = items[static_cast<size_t>(i)];
        if (!qlow.empty()) {
            std::string hay = it.label + " " + it.subtitle;
            for (char& ch : hay) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (hay.find(qlow) == std::string::npos) {
                continue;
            }
        }
        filtered.push_back(i);
    }

    // 5. Rich RPG Item Cards with Scrollbar (1 column, 60px tall cards with 46x46 verified 0012/0.pamt DDS icons)
    const float footer_note_h = 20.0f;
    const float list_y1 = body_bot - footer_note_h - 4.0f;
    const float card_h = 58.0f;
    const float card_gap = 5.0f;
    const float sb_w = 10.0f;
    const float card_x1 = x1 - sb_w - 6.0f;
    const int visible_cards = std::max(1, static_cast<int>((list_y1 - y + card_gap) / (card_h + card_gap)));
    last_filtered_count_ = static_cast<int>(filtered.size());
    const int max_scroll = std::max(0, last_filtered_count_ - visible_cards);
    gear_scroll_offset_ = std::clamp(gear_scroll_offset_, 0, max_scroll);

    for (int row = 0; row < visible_cards; ++row) {
        const int fidx = gear_scroll_offset_ + row;
        if (fidx >= static_cast<int>(filtered.size())) break;
        const int orig_idx = filtered[static_cast<size_t>(fidx)];
        const float cy0 = y + static_cast<float>(row) * (card_h + card_gap);
        if (cy0 + card_h > list_y1) break;
        const auto& it = items[static_cast<size_t>(orig_idx)];
        const bool sel = (active_key != 0u && it.item_key == active_key);
        const bool hov = is_hov();

        const D2D1_RECT_F card = D2D1::RectF(x0, cy0, card_x1, cy0 + card_h);
        draw_rrect(rt, br, card, 7.0f, sel ? kColCardActive : (hov ? kColCardHover : kColCard),
            sel ? kColGoldBright : (hov ? kColGold : kColBorderDim), (sel || hov) ? 1.35f : 1.0f);

        const float icon_sz = 44.0f;
        const float ix = x0 + 8.0f;
        const float iy = cy0 + (card_h - icon_sz) * 0.5f;
        const D2D1_RECT_F icon_box = D2D1::RectF(ix - 1.0f, iy - 1.0f, ix + icon_sz + 1.0f, iy + icon_sz + 1.0f);
        draw_rrect(rt, br, icon_box, 5.0f, kColPanel, sel ? kColGold : kColBorderDim, 1.0f);
        if (!it.icon_key.empty() && icon_archive_.has_icon_key(it.icon_key)) {
            if (auto* bmp = reinterpret_cast<ID2D1Bitmap*>(get_or_load_d2d_icon(it.icon_key, static_cast<int>(icon_sz)))) {
                rt->DrawBitmap(bmp, D2D1::RectF(ix, iy, ix + icon_sz, iy + icon_sz));
            }
        }

        const float tx0 = ix + icon_sz + 12.0f;
        const float tx1 = card_x1 - (sel ? 86.0f : 12.0f);
        draw_text_d2d(rt, br, f_bold, D2D1::RectF(tx0, cy0 + 6.0f, tx1, cy0 + 27.0f),
            utf8_to_wide(it.label), sel ? kColGoldBright : kColText);
        draw_text_d2d(rt, br, f_small, D2D1::RectF(tx0, cy0 + 28.0f, tx1, cy0 + 50.0f),
            utf8_to_wide(it.subtitle), sel ? kColGreen : kColMuted);

        if (sel) {
            const D2D1_RECT_F badge = D2D1::RectF(card_x1 - 78.0f, cy0 + 17.0f, card_x1 - 10.0f, cy0 + 41.0f);
            draw_rrect(rt, br, badge, 5.0f, kColGreenBg, kColGreen, 1.0f);
            draw_text_d2d(rt, br, f_tiny, badge, tr("loadout_equipped_badge", L"EQUIPPED"), kColGreen, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        push_hit(card, HitRect::Kind::GearRow, orig_idx);
    }

    // Scrollbar
    scroll_track_top_ = static_cast<int>(y);
    scroll_track_bot_ = static_cast<int>(list_y1);
    const D2D1_RECT_F track = D2D1::RectF(x1 - sb_w, y, x1, list_y1);
    draw_rrect(rt, br, track, 4.0f, kColPanel, kColBorderDim, 0.75f);
    push_hit(track, HitRect::Kind::ScrollTrack);
    if (max_scroll > 0) {
        const float track_h = list_y1 - y;
        const float thumb_h = std::max(28.0f, track_h * (static_cast<float>(visible_cards) / static_cast<float>(last_filtered_count_)));
        scroll_thumb_h_ = static_cast<int>(thumb_h);
        const float thumb_y = y + (track_h - thumb_h) * (static_cast<float>(gear_scroll_offset_) / static_cast<float>(max_scroll));
        const D2D1_RECT_F thumb = D2D1::RectF(x1 - sb_w + 1.0f, thumb_y, x1 - 1.0f, thumb_y + thumb_h);
        draw_rrect(rt, br, thumb, 4.0f, dragging_scroll_ ? kColGoldBright : kColGoldMuted, kColGold, 0.75f);
        push_hit(thumb, HitRect::Kind::ScrollThumb);
    }

    draw_text_d2d(rt, br, f_tiny, D2D1::RectF(x0, body_bot - footer_note_h, x1, body_bot),
        tr("loadout_footer", L"Wardrobe owns visuals; Loadout boosts her native spellset with power, haste, wards & auras."),
        kColDimText, DWRITE_TEXT_ALIGNMENT_CENTER);

    br->Release();
}

void SpouseWardrobeOverlay::handle_paint() {
    HWND h = reinterpret_cast<HWND>(hwnd_.load(std::memory_order_acquire));
    if (!h || !IsWindow(h)) return;
    if (!ensure_d2d_resources(h)) return;

    WardrobeUiSnapshot snap{};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        snap = snap_;
    }

    sync_window_scale(snap.config.ui_scale_percent);
    sync_language_and_fonts(snap.config.language_code);

    auto* rt = reinterpret_cast<ID2D1DCRenderTarget*>(d2d_rt_);
    HDC screen_dc = GetDC(h);
    if (!screen_dc) return;
    HDC mem_dc = CreateCompatibleDC(screen_dc);
    HBITMAP mem_bmp = CreateCompatibleBitmap(screen_dc, phys_win_w_, phys_win_h_);
    if (!mem_dc || !mem_bmp) {
        if (mem_bmp) DeleteObject(mem_bmp);
        if (mem_dc) DeleteDC(mem_dc);
        ReleaseDC(h, screen_dc);
        return;
    }
    HGDIOBJ old_bmp = SelectObject(mem_dc, mem_bmp);
    RECT bind_rc{0, 0, phys_win_w_, phys_win_h_};
    if (FAILED(rt->BindDC(mem_dc, &bind_rc))) {
        SelectObject(mem_dc, old_bmp);
        DeleteObject(mem_bmp);
        DeleteDC(mem_dc);
        ReleaseDC(h, screen_dc);
        return;
    }

    ID2D1SolidColorBrush* br = nullptr;
    if (FAILED(rt->CreateSolidColorBrush(kColText, &br)) || !br) {
        SelectObject(mem_dc, old_bmp);
        DeleteObject(mem_bmp);
        DeleteDC(mem_dc);
        ReleaseDC(h, screen_dc);
        return;
    }

    hit_rects_.clear();
    auto push_hit = [&](const D2D1_RECT_F& rc, HitRect::Kind kind, int idx = 0) {
        hit_rects_.push_back(HitRect{
            static_cast<int>(rc.left), static_cast<int>(rc.top),
            static_cast<int>(rc.right), static_cast<int>(rc.bottom), kind, idx});
    };
    auto is_hov = [&]() -> bool { return hover_hit_idx_ == static_cast<int>(hit_rects_.size()); };

    auto* f_title = reinterpret_cast<IDWriteTextFormat*>(tf_serif_title_);
    auto* f_bold  = reinterpret_cast<IDWriteTextFormat*>(tf_bold_);
    auto* f_small = reinterpret_cast<IDWriteTextFormat*>(tf_small_);
    auto* f_tiny  = reinterpret_cast<IDWriteTextFormat*>(tf_tiny_);

    rt->BeginDraw();
    rt->SetTransform(D2D1::Matrix3x2F::Scale(ui_scale_, ui_scale_));
    rt->Clear(kColBg);

    // Outer 1px warm-gold-tinted obsidian frame.
    const D2D1_RECT_F frame_rc = D2D1::RectF(0.5f, 0.5f, static_cast<float>(kWinW) - 0.5f, static_cast<float>(kWinH) - 0.5f);
    br->SetColor(kColBorder);
    rt->DrawRectangle(frame_rc, br, 1.0f);

    // Top Header (draggable).
    br->SetColor(kColHeader);
    rt->FillRectangle(D2D1::RectF(1.0f, 1.0f, static_cast<float>(kWinW) - 1.0f, kHeaderH), br);
    br->SetColor(kColGoldMuted);
    rt->DrawLine(D2D1::Point2F(kPad, kHeaderH), D2D1::Point2F(static_cast<float>(kWinW) - kPad, kHeaderH), br, 0.75f);

    const std::wstring title_str = snap.has_live_spouse
        ? (L"Nax-SpouseJobs  |  " + utf8_to_wide(snap.spouse_name))
        : L"Nax-SpouseJobs";
    draw_text_d2d(rt, br, f_title, D2D1::RectF(kPad, 6.0f, static_cast<float>(kWinW) - 160.0f, kHeaderH - 4.0f), title_str, kColText);

    // Live status pill on right of header.
    std::wstring status_txt;
    D2D1_COLOR_F status_col = kColMuted;
    if (!snap.config.enabled) {
        status_txt = tr("status_paused", L"Paused");
        status_col = kColCrimson;
    } else if (!snap.has_live_spouse) {
        status_txt = tr("status_away", L"Spouse Away");
        status_col = kColGold;
    } else {
        status_txt = snap.spouse_following ? tr("status_following", L"Following") : tr("status_nearby", L"Nearby");
        status_col = kColGreen;
    }
    const D2D1_RECT_F sp_pill = D2D1::RectF(static_cast<float>(kWinW) - 152.0f, 15.0f, static_cast<float>(kWinW) - 52.0f, 39.0f);
    draw_rrect(rt, br, sp_pill, 12.0f, kColPanel, kColBorderDim, 1.0f);
    br->SetColor(status_col);
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(sp_pill.left + 12.0f, 27.0f), 3.5f, 3.5f), br);
    draw_text_d2d(rt, br, f_tiny, D2D1::RectF(sp_pill.left + 20.0f, sp_pill.top, sp_pill.right - 8.0f, sp_pill.bottom),
        status_txt, status_col, DWRITE_TEXT_ALIGNMENT_CENTER);

    const D2D1_RECT_F close_rc = D2D1::RectF(static_cast<float>(kWinW) - 40.0f, 13.0f, static_cast<float>(kWinW) - 14.0f, 41.0f);
    const bool close_hov = is_hov();
    draw_rrect(rt, br, close_rc, 6.0f, close_hov ? kColCrimsonBg : kColPanel, close_hov ? kColCrimson : kColBorderDim, 1.0f);
    draw_text_d2d(rt, br, f_bold, close_rc, L"x", close_hov ? kColText : kColMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    push_hit(close_rc, HitRect::Kind::CloseBtn);
    push_hit(D2D1::RectF(1.0f, 1.0f, static_cast<float>(kWinW) - 46.0f, kHeaderH), HitRect::Kind::TitleBar);

    // Clean Crimson Desert underline tabs: Companion | Wardrobe | Loadout | Settings | Hotkeys.
    const int cur_tab = active_tab_.load(std::memory_order_acquire);
    struct NavDef { int id; const wchar_t* label; };
    const NavDef navs[5] = {
        {static_cast<int>(HubTab::Companion), tr("tab_companion", L"Companion")},
        {static_cast<int>(HubTab::Wardrobe),  tr("tab_wardrobe", L"Wardrobe")},
        {static_cast<int>(HubTab::Gear),      tr("tab_loadout", L"Loadout")},
        {static_cast<int>(HubTab::Settings),  tr("tab_settings", L"Settings")},
        {static_cast<int>(HubTab::Hotkeys),   tr("tab_hotkeys", L"Hotkeys")},
    };
    const float tab_y0 = kHeaderH + 4.0f;
    const float tab_y1 = tab_y0 + kTabBarH;
    const float tw = (static_cast<float>(kWinW) - 2.0f * kPad) / 5.0f;
    br->SetColor(kColBorderDim);
    rt->DrawLine(D2D1::Point2F(kPad, tab_y1), D2D1::Point2F(static_cast<float>(kWinW) - kPad, tab_y1), br, 1.0f);
    for (int i = 0; i < 5; ++i) {
        const D2D1_RECT_F tr = D2D1::RectF(kPad + i * tw, tab_y0, kPad + (i + 1) * tw, tab_y1);
        const bool sel = (cur_tab == navs[i].id);
        const bool hov = is_hov();
        draw_text_d2d(rt, br, sel ? f_bold : f_small, tr, navs[i].label,
            sel ? kColGoldBright : (hov ? kColText : kColMuted), DWRITE_TEXT_ALIGNMENT_CENTER);
        if (sel) {
            br->SetColor(kColGoldBright);
            rt->DrawLine(D2D1::Point2F(tr.left + 8.0f, tab_y1 - 1.0f), D2D1::Point2F(tr.right - 8.0f, tab_y1 - 1.0f), br, 2.0f);
        }
        push_hit(tr, HitRect::Kind::NavTab, navs[i].id);
    }

    const float body_top = tab_y1 + 6.0f;
    const float body_bot = static_cast<float>(kWinH) - 38.0f;

    if (cur_tab == static_cast<int>(HubTab::Wardrobe)) {
        paint_wardrobe_tab(rt, snap, body_top, body_bot);
    } else if (cur_tab == static_cast<int>(HubTab::Gear)) {
        paint_gear_tab(rt, snap, body_top, body_bot);
    } else if (cur_tab == static_cast<int>(HubTab::Settings)) {
        paint_settings_tab(rt, snap, body_top, body_bot);
    } else if (cur_tab == static_cast<int>(HubTab::Hotkeys)) {
        paint_hotkeys_tab(rt, snap, body_top, body_bot);
    } else {
        paint_companion_tab(rt, snap, body_top, body_bot);
    }

    // Bottom toast pill or Crimson Desert keycap legend.
    const bool show_toast_now = (!toast_text_.empty() && GetTickCount64() < toast_until_ms_);
    if (show_toast_now) {
        const D2D1_RECT_F trc = D2D1::RectF(kPad, body_bot + 6.0f, static_cast<float>(kWinW) - kPad, static_cast<float>(kWinH) - 8.0f);
        draw_rrect(rt, br, trc, 6.0f, toast_is_warn_ ? kColCrimsonBg : kColGreenBg,
            toast_is_warn_ ? kColGold : kColGreen, 1.0f);
        draw_text_d2d(rt, br, f_tiny, trc, toast_text_, toast_is_warn_ ? kColGoldBright : kColGreen, DWRITE_TEXT_ALIGNMENT_CENTER);
    } else {
        const std::wstring menu_hk = utf8_to_wide(hotkey_name(snap.config.hotkey_menu));
        const std::wstring footer_str = lang_.format1(
            "footer_legend",
            L"[{0}] Toggle   |   [ESC] Close   |   Drag header to move   |   Nax-SpouseJobs v2.4.4",
            menu_hk);
        draw_text_d2d(rt, br, f_tiny, D2D1::RectF(kPad, body_bot + 8.0f, static_cast<float>(kWinW) - kPad, static_cast<float>(kWinH) - 6.0f),
            footer_str, kColDimText, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    br->Release();
    rt->SetTransform(D2D1::Matrix3x2F::Identity());
    const HRESULT hr = rt->EndDraw();
    if (SUCCEEDED(hr)) {
        BitBlt(screen_dc, 0, 0, phys_win_w_, phys_win_h_, mem_dc, 0, 0, SRCCOPY);
    }
    SelectObject(mem_dc, old_bmp);
    DeleteObject(mem_bmp);
    DeleteDC(mem_dc);
    ReleaseDC(h, screen_dc);
    if (hr == D2DERR_RECREATE_TARGET) {
        release_d2d_target_resources();
        static uint64_t s_last_recreate_ms = 0;
        const uint64_t now_ms = GetTickCount64();
        if (now_ms >= s_last_recreate_ms + 250u) {
            s_last_recreate_ms = now_ms;
            PostMessageW(h, kMsgRepaint, 0, 0);
        }
    }
}

} // namespace nax::sj
