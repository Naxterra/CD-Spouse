#include "sj_banter.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace nax::sj {

namespace {

constexpr uint64_t kInteractiveMinCooldownMs = 4000;

std::string trim_copy(std::string_view sv) {
    size_t b = 0;
    while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) {
        ++b;
    }
    size_t e = sv.size();
    while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) {
        --e;
    }
    return std::string(sv.substr(b, e - b));
}

std::string to_lower_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

std::string strip_utf8_bom(std::string s) {
    if (s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB &&
        static_cast<unsigned char>(s[2]) == 0xBF) {
        s.erase(0, 3);
    }
    return s;
}

bool contains_icase(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty() || needle.size() > hay.size()) {
        return false;
    }
    for (size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        bool match = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            const unsigned char a = static_cast<unsigned char>(hay[i + j]);
            const unsigned char b = static_cast<unsigned char>(needle[j]);
            if (std::tolower(a) != std::tolower(b)) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

bool read_file_text(const std::wstring& path, std::string& out_text) {
    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in.is_open()) {
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    if (in.bad()) {
        return false;
    }
    out_text = ss.str();
    return true;
}

void append_pipe_separated(std::vector<std::string>& dest, std::string_view value) {
    size_t pos = 0;
    while (pos <= value.size()) {
        const size_t bar = value.find('|', pos);
        const std::string_view part = (bar == std::string_view::npos)
            ? value.substr(pos)
            : value.substr(pos, bar - pos);
        std::string cleaned = trim_copy(part);
        if (!cleaned.empty()) {
            dest.push_back(std::move(cleaned));
        }
        if (bar == std::string_view::npos) {
            break;
        }
        pos = bar + 1;
    }
}

} // namespace

const char* banter_event_key(BanterEvent ev) noexcept {
    switch (ev) {
        case BanterEvent::Summon: return "Summon";
        case BanterEvent::FollowStart: return "FollowStart";
        case BanterEvent::FollowStop: return "FollowStop";
        case BanterEvent::AffectionHug: return "AffectionHug";
        case BanterEvent::AffectionKiss: return "AffectionKiss";
        case BanterEvent::Greeting: return "Greeting";
        case BanterEvent::IdleFollow: return "IdleFollow";
        case BanterEvent::IdleHome: return "IdleHome";
        case BanterEvent::ManualBanter: return "ManualBanter";
        default: return "Unknown";
    }
}

bool parse_banter_event_key(std::string_view key, BanterEvent& out_ev) noexcept {
    const std::string k = to_lower_ascii(trim_copy(key));
    if (k == "summon") { out_ev = BanterEvent::Summon; return true; }
    if (k == "followstart" || k == "follow_start") { out_ev = BanterEvent::FollowStart; return true; }
    if (k == "followstop" || k == "follow_stop") { out_ev = BanterEvent::FollowStop; return true; }
    if (k == "affectionhug" || k == "affection_hug" || k == "hug") { out_ev = BanterEvent::AffectionHug; return true; }
    if (k == "affectionkiss" || k == "affection_kiss" || k == "kiss" || k == "cheekkiss") { out_ev = BanterEvent::AffectionKiss; return true; }
    if (k == "greeting" || k == "reunion") { out_ev = BanterEvent::Greeting; return true; }
    if (k == "idlefollow" || k == "idle_follow" || k == "travel") { out_ev = BanterEvent::IdleFollow; return true; }
    if (k == "idlehome" || k == "idle_home" || k == "home") { out_ev = BanterEvent::IdleHome; return true; }
    if (k == "manualbanter" || k == "manual_banter" || k == "manual") { out_ev = BanterEvent::ManualBanter; return true; }
    return false;
}

bool is_interactive_banter_event(BanterEvent ev) noexcept {
    switch (ev) {
        case BanterEvent::Summon:
        case BanterEvent::FollowStart:
        case BanterEvent::FollowStop:
        case BanterEvent::AffectionHug:
        case BanterEvent::AffectionKiss:
        case BanterEvent::ManualBanter:
            return true;
        default:
            return false;
    }
}

BanterEvent classify_native_dialog_type_name(std::string_view type_name) noexcept {
    if (contains_icase(type_name, "hug") || contains_icase(type_name, "embrace")) {
        return BanterEvent::AffectionHug;
    }
    if (contains_icase(type_name, "kiss") || contains_icase(type_name, "love") ||
        contains_icase(type_name, "affection") || contains_icase(type_name, "marriage") ||
        contains_icase(type_name, "spouse")) {
        return BanterEvent::AffectionKiss;
    }
    if (contains_icase(type_name, "follow") || contains_icase(type_name, "party") ||
        contains_icase(type_name, "order") || contains_icase(type_name, "move")) {
        return BanterEvent::FollowStart;
    }
    if (contains_icase(type_name, "greet") || contains_icase(type_name, "hello") ||
        contains_icase(type_name, "welcome") || contains_icase(type_name, "approach") ||
        contains_icase(type_name, "interact") || contains_icase(type_name, "talk")) {
        return BanterEvent::Greeting;
    }
    if (contains_icase(type_name, "idle") || contains_icase(type_name, "ambient") ||
        contains_icase(type_name, "wait") || contains_icase(type_name, "rest") ||
        contains_icase(type_name, "home")) {
        return BanterEvent::IdleHome;
    }
    if (contains_icase(type_name, "battle") || contains_icase(type_name, "combat") ||
        contains_icase(type_name, "attack") || contains_icase(type_name, "alert")) {
        return BanterEvent::IdleFollow;
    }
    return BanterEvent::Count;
}

std::string default_banter_ini_text() {
    return
        "; Nax-SpouseJobs Custom Situational Banter Pack\n"
        "; Hot-reloaded automatically when saved. Add multiple lines per event using repeated keys or '|' separators.\n"
        "; Lookup priority: [CharIdx_<index>] -> [Character_<Name>] -> [Witch] (for Witch spouses) -> [Default]\n"
        "; Events: Summon, FollowStart, FollowStop, AffectionHug, AffectionKiss, Greeting, IdleFollow, IdleHome, ManualBanter\n"
        "\n"
        "[Default]\n"
        "Summon=You called? Tell me we are not walking straight into another ambush.\n"
        "Summon=Right here, love. What trouble did you find this time?\n"
        "Summon=Finally. I was starting to wonder if you forgot where home is.\n"
        "Summon=I am here. Catch your breath, then tell me where we are headed.\n"
        "\n"
        "FollowStart=Lead the way. I have your back.\n"
        "FollowStart=Good, I was tired of waiting around anyway. Move out.\n"
        "FollowStart=Stay sharp out there. I will keep pace with you.\n"
        "FollowStart=Right behind you. Do not run off ahead without me.\n"
        "\n"
        "FollowStop=Alright, I will hold here. Do not stay away too long.\n"
        "FollowStop=Fine, I will catch my breath here. Call me if you need me.\n"
        "FollowStop=I will keep an eye on things here. Come back in one piece.\n"
        "\n"
        "AffectionHug=Mmm... I needed that more than I thought.\n"
        "AffectionHug=Hold on for a second longer. The road can wait.\n"
        "AffectionHug=You still smell like campfire smoke and steel. I like it.\n"
        "AffectionHug=Every time you do that, the whole day gets lighter.\n"
        "\n"
        "AffectionKiss=Trying to distract me again? Because it is working.\n"
        "AffectionKiss=Save one of those for when we make camp tonight.\n"
        "AffectionKiss=Careful, keep doing that and I will never let you leave.\n"
        "AffectionKiss=That is a much better way to say hello.\n"
        "\n"
        "Greeting=There you are. Everything quiet out on the road?\n"
        "Greeting=Back already? Good. The place feels empty without you.\n"
        "Greeting=Look who finally wandered back. Need anything before you head out?\n"
        "Greeting=Glad to see you still standing, love.\n"
        "\n"
        "IdleFollow=Pywel never runs short of long roads or bad company, does it?\n"
        "IdleFollow=If we find a quiet ridge before dark, let us stop and watch the sky.\n"
        "IdleFollow=You know, traveling with you beats staring at four walls all day.\n"
        "IdleFollow=Keep an eye on the treeline. It is too quiet out here.\n"
        "IdleFollow=Do not forget to eat something later. You always forget when you are focused.\n"
        "IdleFollow=Whatever is waiting over the next hill, we handle it together.\n"
        "\n"
        "IdleHome=It is nice having a quiet moment with you for once.\n"
        "IdleHome=If you need supplies or a breather, stay as long as you want.\n"
        "IdleHome=I sorted through my stock earlier. Always ready when you are.\n"
        "IdleHome=Do not rush off just yet. Stay a minute.\n"
        "\n"
        "[Witch]\n"
        "Summon=Summoning a witch at your beck and call? Bold move, husband.\n"
        "Summon=Here I am. My cauldron can simmer without me for a while.\n"
        "Summon=You rang, love? Tell me there is something rare worth brewing out here.\n"
        "Summon=Right on cue. I packed extra tonics just in case you get reckless.\n"
        "\n"
        "FollowStart=Let us go. Try not to get hit before I can patch you up.\n"
        "FollowStart=A walk through Pywel sounds better than sorting herbs all afternoon. Lead on.\n"
        "FollowStart=I am right behind you. Keep an eye out for unusual ingredients too.\n"
        "\n"
        "FollowStop=I will stay here and tend my satchel. Call me when the road gets rough.\n"
        "FollowStop=Alright, I will wait here. Bring me back something interesting.\n"
        "\n"
        "AffectionHug=Careful, you will crush the vials in my coat... actually, never mind. Stay right there.\n"
        "AffectionHug=Warm as a hearth fire. No potion beats this.\n"
        "AffectionHug=You always know when to pull me away from my work.\n"
        "\n"
        "AffectionKiss=Now that is the kind of charm I never get tired of.\n"
        "AffectionKiss=Keep kissing me like that and I might forget my own recipes.\n"
        "AffectionKiss=Smooth as ever. Save the rest for tonight.\n"
        "\n"
        "Greeting=Back from the wilds? Come here and let me check if you are scraped up.\n"
        "Greeting=My favorite customer returns. Need tonics, or just company?\n"
        "Greeting=I had a feeling you were about to walk up. Good timing.\n"
        "\n"
        "IdleFollow=Feel that breeze? Good weather for gathering, terrible weather for an ambush.\n"
        "IdleFollow=If you spot rare herbs on the path, do not trample them this time.\n"
        "IdleFollow=Most folk keep their distance from a witch. You married one. Still makes me smile.\n"
        "IdleFollow=Stay close when we hit rough ground. My remedies work faster when you are in reach.\n"
        "IdleFollow=There is something about open road and your company that clears the head.\n"
        "\n"
        "IdleHome=Fresh brews are ready whenever you need them, love.\n"
        "IdleHome=The shop is quiet today. Much nicer with you standing here.\n"
        "IdleHome=Rest your shoulders for a bit. You carry half of Pywel on them.\n";
}

BanterPack parse_banter_ini(const std::string& text) {
    BanterPack pack{};
    std::istringstream in(strip_utf8_bom(text));
    std::string line;
    std::string current_section = "default";

    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::string trimmed = trim_copy(line);
        if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#') {
            continue;
        }
        if (trimmed.front() == '[' && trimmed.back() == ']' && trimmed.size() >= 3) {
            current_section = to_lower_ascii(trim_copy(trimmed.substr(1, trimmed.size() - 2)));
            continue;
        }
        const size_t eq = trimmed.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        BanterEvent ev = BanterEvent::Count;
        if (!parse_banter_event_key(trimmed.substr(0, eq), ev)) {
            continue;
        }
        auto& sec = pack.sections[current_section];
        append_pipe_separated(sec.lines[static_cast<size_t>(ev)], std::string_view(trimmed).substr(eq + 1));
    }
    return pack;
}

BanterPack build_default_banter_pack() {
    return parse_banter_ini(default_banter_ini_text());
}

bool load_or_create_banter_pack(const std::wstring& path, BanterPack& out_pack, bool& out_created) {
    out_created = false;
    std::string text;
    if (read_file_text(path, text)) {
        out_pack = parse_banter_ini(text);
        return true;
    }
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND) {
        out_pack = build_default_banter_pack();
        return false;
    }
    const std::string def_text = default_banter_ini_text();
    out_pack = parse_banter_ini(def_text);
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD written = 0;
    const BOOL ok = WriteFile(h, def_text.data(), static_cast<DWORD>(def_text.size()), &written, nullptr);
    CloseHandle(h);
    if (!ok || written != static_cast<DWORD>(def_text.size())) {
        DeleteFileW(path.c_str());
        return false;
    }
    out_created = true;
    return true;
}

bool reload_banter_pack(const std::wstring& path, BanterPack& out_pack) {
    std::string text;
    if (!read_file_text(path, text)) {
        return false;
    }
    BanterPack parsed = parse_banter_ini(text);
    if (parsed.sections.empty()) {
        return false;
    }
    out_pack = std::move(parsed);
    return true;
}

void BanterScheduler::reset() noexcept {
    last_any_banter_ms_ = 0;
    last_idle_banter_ms_ = 0;
    for (size_t& idx : last_index_by_event_) {
        idx = SIZE_MAX;
    }
}

void BanterScheduler::set_pack(BanterPack pack) {
    pack_ = std::move(pack);
    for (size_t& idx : last_index_by_event_) {
        idx = SIZE_MAX;
    }
}

bool BanterScheduler::can_trigger(BanterEvent ev, uint64_t now_ms, uint32_t cooldown_sec) const noexcept {
    if (last_any_banter_ms_ == 0 || now_ms < last_any_banter_ms_) {
        return true;
    }
    const uint64_t elapsed = now_ms - last_any_banter_ms_;
    if (is_interactive_banter_event(ev)) {
        const uint64_t cap = std::min<uint64_t>(kInteractiveMinCooldownMs, static_cast<uint64_t>(cooldown_sec) * 1000ull);
        return elapsed >= cap;
    }
    return elapsed >= static_cast<uint64_t>(cooldown_sec) * 1000ull;
}

bool BanterScheduler::is_idle_due(uint64_t now_ms, uint32_t idle_interval_sec) const noexcept {
    if (last_idle_banter_ms_ == 0) {
        return true;
    }
    if (now_ms < last_idle_banter_ms_) {
        return true;
    }
    return (now_ms - last_idle_banter_ms_) >= static_cast<uint64_t>(idle_interval_sec) * 1000ull;
}

const std::vector<std::string>* BanterScheduler::resolve_pool(
    BanterEvent ev,
    uint16_t char_idx,
    std::string_view spouse_name,
    bool is_witch_spouse) const noexcept {
    const size_t ev_i = static_cast<size_t>(ev);
    if (ev_i >= static_cast<size_t>(BanterEvent::Count)) {
        return nullptr;
    }

    auto try_section = [&](const std::string& sec_key) -> const std::vector<std::string>* {
        auto it = pack_.sections.find(sec_key);
        if (it != pack_.sections.end() && !it->second.lines[ev_i].empty()) {
            return &it->second.lines[ev_i];
        }
        return nullptr;
    };

    if (char_idx != 0xFFFFu) {
        if (auto* p = try_section("charidx_" + std::to_string(char_idx))) {
            return p;
        }
    }
    if (!spouse_name.empty()) {
        if (auto* p = try_section("character_" + to_lower_ascii(spouse_name))) {
            return p;
        }
    }
    if (is_witch_spouse) {
        if (auto* p = try_section("witch")) {
            return p;
        }
    }
    return try_section("default");
}

BanterSelection BanterScheduler::pick_line(
    BanterEvent ev,
    uint16_t char_idx,
    std::string_view spouse_name,
    bool is_witch_spouse,
    bool is_following,
    uint64_t seed) noexcept {
    BanterSelection out{};
    const std::vector<std::string>* pool = resolve_pool(ev, char_idx, spouse_name, is_witch_spouse);
    BanterEvent effective_ev = ev;
    if (!pool && ev == BanterEvent::ManualBanter) {
        effective_ev = is_following ? BanterEvent::IdleFollow : BanterEvent::IdleHome;
        pool = resolve_pool(effective_ev, char_idx, spouse_name, is_witch_spouse);
        if (!pool) {
            effective_ev = BanterEvent::Greeting;
            pool = resolve_pool(effective_ev, char_idx, spouse_name, is_witch_spouse);
        }
    }
    if (!pool || pool->empty()) {
        return out;
    }

    const size_t ev_i = static_cast<size_t>(effective_ev);
    const size_t n = pool->size();
    size_t chosen = static_cast<size_t>(seed % n);
    if (n > 1 && chosen == last_index_by_event_[ev_i]) {
        chosen = (chosen + 1) % n;
    }
    last_index_by_event_[ev_i] = chosen;
    out.text = (*pool)[chosen];
    out.line_index = chosen;
    out.valid = true;
    return out;
}

void BanterScheduler::mark_triggered(BanterEvent ev, uint64_t now_ms) noexcept {
    last_any_banter_ms_ = now_ms;
    if (ev == BanterEvent::IdleFollow || ev == BanterEvent::IdleHome) {
        last_idle_banter_ms_ = now_ms;
    }
}

uint32_t BanterScheduler::compute_display_duration_ms(std::string_view text, uint32_t base_seconds) noexcept {
    const uint32_t clamped_base = std::clamp<uint32_t>(base_seconds, 2u, 15u);
    const uint32_t base_ms = clamped_base * 1000u;
    const uint32_t extra_chars = text.size() > 50 ? static_cast<uint32_t>(text.size() - 50) : 0u;
    const uint32_t extra_ms = std::min<uint32_t>(extra_chars * 45u, 4500u);
    return std::clamp<uint32_t>(base_ms + extra_ms, 2500u, 15000u);
}

} // namespace nax::sj
