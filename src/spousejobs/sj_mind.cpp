#include "sj_mind.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <vector>

namespace nax::sj {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr uint64_t kAutoSaveIntervalMs = 30000;
constexpr uint64_t kWeatherReactCooldownMs = 240000;
constexpr uint64_t kNightReactCooldownMs = 300000;
constexpr uint64_t kLowHpReactCooldownMs = 35000;
constexpr uint64_t kAutonomousAffectionCooldownMs = 240000;
constexpr float kLongAbsenceSeconds = 300.0f;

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

float parse_float_clamped(std::string_view sv, float fallback, float lo, float hi) noexcept {
    const std::string s = trim_copy(sv);
    if (s.empty()) {
        return fallback;
    }
    char* end = nullptr;
    const float v = std::strtof(s.c_str(), &end);
    if (end == s.c_str() || !std::isfinite(v)) {
        return fallback;
    }
    return std::clamp(v, lo, hi);
}

uint32_t parse_u32_safe(std::string_view sv, uint32_t fallback) noexcept {
    const std::string s = trim_copy(sv);
    if (s.empty() || !std::isdigit(static_cast<unsigned char>(s.front()))) {
        return fallback;
    }
    char* end = nullptr;
    const unsigned long long v = std::strtoull(s.c_str(), &end, 10);
    if (end == s.c_str() || v > 0xFFFFFFFFull) {
        return fallback;
    }
    return static_cast<uint32_t>(v);
}

bool write_file_atomic(const std::wstring& path, const std::string& content) {
    const std::wstring tmp_path = path + L".tmp";
    {
        std::ofstream out(tmp_path.c_str(), std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return false;
        }
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
        if (!out.good()) {
            out.close();
            DeleteFileW(tmp_path.c_str());
            return false;
        }
    }
    if (!MoveFileExW(tmp_path.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp_path.c_str());
        return false;
    }
    return true;
}

struct PersonalityWeights {
    float warmth_gain = 1.0f;
    float mood_volatility = 1.0f;
    float combat_enjoyment = 0.0f;   // positive = enjoys fights, negative = prefers peace
    float passive_penalty = 0.04f;   // mood drop when benched in Passive mode
    float hp_worry_mult = 1.0f;      // tension/worry multiplier when player is hurt
    float affection_init_bias = 0.0f;
    float aggro_press_bias = 0.0f;
    float bless_bias = 0.0f;
};

PersonalityWeights weights_for(SpousePersonality p) noexcept {
    switch (p) {
        case SpousePersonality::Fierce:
            return PersonalityWeights{0.95f, 1.15f, +0.10f, 0.09f, 0.85f, +0.05f, +0.18f, -0.04f};
        case SpousePersonality::Analytical:
            return PersonalityWeights{0.85f, 0.80f, +0.03f, 0.03f, 0.90f, -0.04f, +0.06f, +0.10f};
        case SpousePersonality::Nurturing:
            return PersonalityWeights{1.20f, 1.00f, -0.02f, 0.01f, 1.35f, +0.12f, -0.05f, +0.20f};
        case SpousePersonality::Guarded:
            return PersonalityWeights{0.75f, 0.85f, +0.04f, 0.05f, 1.05f, -0.06f, +0.08f, +0.12f};
        case SpousePersonality::Daemoness:
            return PersonalityWeights{0.92f, 1.05f, +0.14f, 0.14f, 0.70f, +0.08f, +0.26f, +0.06f};
        case SpousePersonality::Balanced:
        default:
            return PersonalityWeights{1.00f, 1.00f, +0.02f, 0.04f, 1.00f, 0.00f, +0.04f, +0.05f};
    }
}

bool is_night_hour(int hour) noexcept {
    return hour >= 0 && (hour >= 21 || hour < 5);
}

} // namespace

const char* spouse_emotion_name(SpouseEmotion emo) noexcept {
    switch (emo) {
        case SpouseEmotion::Calm: return "Calm";
        case SpouseEmotion::Affectionate: return "Affectionate";
        case SpouseEmotion::Playful: return "Playful";
        case SpouseEmotion::FiredUp: return "FiredUp";
        case SpouseEmotion::Worried: return "Worried";
        case SpouseEmotion::Grumpy: return "Grumpy";
        default: return "Calm";
    }
}

bool parse_spouse_emotion_name(std::string_view name, SpouseEmotion& out_emo) noexcept {
    const std::string k = to_lower_ascii(trim_copy(name));
    if (k == "calm" || k == "neutral") { out_emo = SpouseEmotion::Calm; return true; }
    if (k == "affectionate" || k == "warm" || k == "loving") { out_emo = SpouseEmotion::Affectionate; return true; }
    if (k == "playful" || k == "happy" || k == "teasing") { out_emo = SpouseEmotion::Playful; return true; }
    if (k == "firedup" || k == "fired_up" || k == "fierce" || k == "battle" || k == "proud") { out_emo = SpouseEmotion::FiredUp; return true; }
    if (k == "worried" || k == "concerned" || k == "anxious") { out_emo = SpouseEmotion::Worried; return true; }
    if (k == "grumpy" || k == "annoyed" || k == "cold" || k == "neglected") { out_emo = SpouseEmotion::Grumpy; return true; }
    return false;
}

const char* spouse_personality_name(SpousePersonality p) noexcept {
    switch (p) {
        case SpousePersonality::Balanced: return "Balanced";
        case SpousePersonality::Fierce: return "Fierce";
        case SpousePersonality::Analytical: return "Analytical";
        case SpousePersonality::Nurturing: return "Nurturing";
        case SpousePersonality::Guarded: return "Guarded";
        case SpousePersonality::Daemoness: return "Daemoness";
        default: return "Balanced";
    }
}

bool parse_spouse_personality_name(std::string_view name, SpousePersonality& out_p) noexcept {
    const std::string k = to_lower_ascii(trim_copy(name));
    if (k == "balanced" || k == "default") { out_p = SpousePersonality::Balanced; return true; }
    if (k == "fierce" || k == "bold" || k == "power") { out_p = SpousePersonality::Fierce; return true; }
    if (k == "analytical" || k == "wise" || k == "wisdom") { out_p = SpousePersonality::Analytical; return true; }
    if (k == "nurturing" || k == "warm" || k == "goodness") { out_p = SpousePersonality::Nurturing; return true; }
    if (k == "guarded" || k == "stoic" || k == "modesty") { out_p = SpousePersonality::Guarded; return true; }
    if (k == "daemoness" || k == "morgana" || k == "eldritch" || k == "empress") { out_p = SpousePersonality::Daemoness; return true; }
    return false;
}

SpousePersonality default_personality_for_school(WitchSchool school) noexcept {
    switch (school) {
        case WitchSchool::Power:
        case WitchSchool::Wisdom:
        case WitchSchool::Goodness:
        case WitchSchool::Modesty:
            return SpousePersonality::Daemoness;
        case WitchSchool::None:
        default:
            return SpousePersonality::Balanced;
    }
}

SpouseEmotion classify_spouse_emotion(const SpouseMindState& st) noexcept {
    if (st.tension >= 0.56f && st.mood < 0.48f) {
        return SpouseEmotion::Worried;
    }
    if (st.tension >= 0.48f) {
        return SpouseEmotion::FiredUp;
    }
    if (st.mood <= 0.34f) {
        return SpouseEmotion::Grumpy;
    }
    if (st.mood >= 0.78f && st.tension <= 0.22f && st.social_need <= 0.35f) {
        return SpouseEmotion::Playful;
    }
    if (st.warmth >= 0.66f && st.mood >= 0.60f) {
        return SpouseEmotion::Affectionate;
    }
    if (st.mood >= 0.72f && st.tension <= 0.28f) {
        return SpouseEmotion::Playful;
    }
    return SpouseEmotion::Calm;
}

SpouseExpressionPose compute_expression_pose(
    const SpouseMindState& st,
    float elapsed_sec,
    float dist_to_player_m,
    bool in_combat,
    float expression_intensity) noexcept {
    SpouseExpressionPose out{};
    out.emotion = classify_spouse_emotion(st);

    const float scale = std::isfinite(expression_intensity)
        ? std::clamp(expression_intensity, 0.0f, 1.5f)
        : 1.0f;
    if (scale <= 0.001f) {
        return out;
    }

    const float t = std::isfinite(elapsed_sec) ? elapsed_sec : 0.0f;
    const float breathe = 0.5f + 0.5f * std::sin(t * 1.15f);
    const float micro_sway = std::sin(t * 0.55f);

    const bool player_close = std::isfinite(dist_to_player_m) && dist_to_player_m < 5.5f;
    const float proximity_w = player_close
        ? std::clamp((5.5f - dist_to_player_m) / 3.5f, 0.0f, 1.0f)
        : 0.0f;

    switch (out.emotion) {
        case SpouseEmotion::Affectionate:
            out.smile = 0.68f + 0.14f * breathe;
            out.brow_raise = 0.22f + 0.06f * breathe;
            out.eye_squint = 0.28f + 0.08f * breathe;
            out.eye_soft = 0.22f;
            out.head_tilt_rad = (4.5f + 1.5f * micro_sway) * kDegToRad * proximity_w;
            out.gaze_weight = 0.45f * proximity_w;
            break;
        case SpouseEmotion::Playful:
            out.smile = 0.82f + 0.12f * breathe;
            out.brow_raise = 0.42f + 0.08f * micro_sway;
            out.eye_squint = 0.34f;
            out.head_tilt_rad = (6.0f * micro_sway) * kDegToRad * proximity_w;
            out.gaze_weight = 0.40f * proximity_w;
            break;
        case SpouseEmotion::FiredUp:
            out.smile = (st.personality == SpousePersonality::Fierce) ? 0.25f : -0.10f;
            out.brow_raise = -0.68f - 0.10f * breathe;
            out.eye_squint = 0.46f;
            out.gaze_weight = in_combat ? 0.0f : (0.20f * proximity_w);
            break;
        case SpouseEmotion::Worried:
            out.smile = -0.35f;
            out.brow_raise = -0.18f;
            out.brow_worry = 0.78f + 0.10f * breathe;
            out.eye_soft = 0.10f;
            out.head_tilt_rad = -3.0f * kDegToRad * proximity_w;
            out.gaze_weight = in_combat ? 0.0f : (0.48f * proximity_w);
            break;
        case SpouseEmotion::Grumpy:
            out.smile = -0.58f;
            out.brow_raise = -0.52f;
            out.eye_squint = 0.24f;
            out.gaze_weight = 0.0f;
            out.gaze_avert_rad = 11.0f * kDegToRad * proximity_w;
            break;
        case SpouseEmotion::Calm:
        default: {
            const float warm_bias = std::clamp((st.warmth - 0.45f) * 0.75f, -0.10f, 0.35f);
            out.smile = warm_bias + 0.08f * breathe;
            out.brow_raise = 0.05f * breathe;
            out.eye_soft = 0.08f;
            out.gaze_weight = 0.25f * proximity_w;
            break;
        }
    }

    if (st.jealousy >= 0.40f && !in_combat) {
        const float jw = std::clamp((st.jealousy - 0.35f) / 0.45f, 0.0f, 1.0f);
        out.smile = out.smile * (1.0f - jw) + (-0.32f) * jw;
        out.brow_raise = out.brow_raise * (1.0f - jw) + (-0.64f) * jw;
        out.eye_squint = std::max(out.eye_squint, 0.44f * jw);
        out.gaze_weight = std::max(out.gaze_weight, 0.55f * proximity_w * jw);
        out.gaze_avert_rad *= (1.0f - jw);
    }

    out.smile = std::clamp(out.smile * scale, -1.0f, 1.0f);
    out.brow_raise = std::clamp(out.brow_raise * scale, -1.0f, 1.0f);
    out.brow_worry = std::clamp(out.brow_worry * scale, 0.0f, 1.0f);
    out.eye_squint = std::clamp(out.eye_squint * scale, 0.0f, 1.0f);
    out.eye_soft = std::clamp(out.eye_soft * scale, 0.0f, 1.0f);
    out.head_tilt_rad = std::clamp(out.head_tilt_rad * scale, -12.0f * kDegToRad, 12.0f * kDegToRad);
    out.gaze_weight = std::clamp(out.gaze_weight * scale, 0.0f, 0.65f);
    out.gaze_avert_rad = std::clamp(out.gaze_avert_rad * scale, -16.0f * kDegToRad, 16.0f * kDegToRad);
    return out;
}

float SpouseMindEngine::clamp01(float v) noexcept {
    if (!std::isfinite(v)) {
        return 0.5f;
    }
    return std::clamp(v, 0.0f, 1.0f);
}

void SpouseMindEngine::reset_runtime_session() noexcept {
    for (auto& kv : states_) {
        auto& st = kv.second;
        st.last_update_ms = 0;
        st.last_decision_ms = 0;
        st.last_low_hp_react_ms = 0;
        st.last_weather_react_ms = 0;
        st.last_night_react_ms = 0;
        st.last_near_player_ms = 0;
        st.last_jealousy_react_ms = 0;
        st.other_female_linger_sec = 0.0f;
        st.peak_combat_enemies = 0;
        st.was_in_combat = false;
        st.has_env_baseline = false;
        st.kisses_recent = 0;
    }
}

void SpouseMindEngine::clear_all() noexcept {
    states_.clear();
    dirty_ = false;
    last_save_ms_ = 0;
}

SpouseMindState& SpouseMindEngine::get_or_create(uint16_t char_idx, WitchSchool school) {
    auto it = states_.find(char_idx);
    if (it != states_.end()) {
        if (!it->second.personality_overridden && school != WitchSchool::None) {
            it->second.personality = default_personality_for_school(school);
        }
        return it->second;
    }
    SpouseMindState st{};
    st.personality = default_personality_for_school(school);
    if (st.personality == SpousePersonality::Nurturing) {
        st.warmth = 0.64f;
        st.mood = 0.66f;
    } else if (st.personality == SpousePersonality::Guarded) {
        st.warmth = 0.48f;
        st.mood = 0.54f;
    } else if (st.personality == SpousePersonality::Fierce) {
        st.warmth = 0.56f;
        st.mood = 0.60f;
    }
    auto [ins, _] = states_.emplace(char_idx, st);
    return ins->second;
}

const SpouseMindState* SpouseMindEngine::find(uint16_t char_idx) const noexcept {
    const auto it = states_.find(char_idx);
    return (it != states_.end()) ? &it->second : nullptr;
}

bool SpouseMindEngine::load_from_ini_text(const std::string& text) {
    std::istringstream iss(text);
    std::string line;
    uint16_t current_char = kInvalidIndex16;
    bool loaded_any = false;

    while (std::getline(iss, line)) {
        const std::string t = trim_copy(line);
        if (t.empty() || t[0] == ';' || t[0] == '#') {
            continue;
        }
        if (t.front() == '[' && t.back() == ']') {
            const std::string sec = to_lower_ascii(trim_copy(t.substr(1, t.size() - 2)));
            current_char = kInvalidIndex16;
            if (sec.rfind("spouse_", 0) == 0) {
                const uint32_t idx = parse_u32_safe(sec.substr(7), 0xFFFFu);
                if (idx < 0xFFFFu) {
                    current_char = static_cast<uint16_t>(idx);
                    states_.try_emplace(current_char, SpouseMindState{});
                    loaded_any = true;
                }
            }
            continue;
        }
        if (current_char == kInvalidIndex16) {
            continue;
        }
        const size_t eq = t.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = to_lower_ascii(trim_copy(t.substr(0, eq)));
        const std::string val = trim_copy(t.substr(eq + 1));
        auto& st = states_[current_char];
        if (key == "warmth") {
            st.warmth = parse_float_clamped(val, st.warmth, 0.0f, 1.0f);
        } else if (key == "mood") {
            st.mood = parse_float_clamped(val, st.mood, 0.0f, 1.0f);
        } else if (key == "tension") {
            st.tension = parse_float_clamped(val, st.tension, 0.0f, 1.0f);
        } else if (key == "socialneed") {
            st.social_need = parse_float_clamped(val, st.social_need, 0.0f, 1.0f);
        } else if (key == "jealousy") {
            st.jealousy = parse_float_clamped(val, st.jealousy, 0.0f, 1.0f);
        } else if (key == "battlestogether") {
            st.battles_fought_together = parse_u32_safe(val, st.battles_fought_together);
        } else if (key == "shopvisitswithoutaffection") {
            st.shop_visits_without_affection = parse_u32_safe(val, st.shop_visits_without_affection);
        } else if (key == "personality") {
            SpousePersonality p = st.personality;
            if (parse_spouse_personality_name(val, p)) {
                st.personality = p;
                st.personality_overridden = true;
            }
        }
    }
    dirty_ = false;
    return loaded_any;
}

std::string SpouseMindEngine::serialize_ini_text() const {
    std::ostringstream oss;
    oss << "; Nax-SpouseJobs Persistent Companion Mind State\n"
        << "; Stores per-spouse emotional axes (0.00 to 1.00), personality, and shared battle memory.\n"
        << "; Optional Personality values: Daemoness, Balanced, Fierce, Analytical, Nurturing, Guarded\n\n";

    std::vector<uint16_t> keys;
    keys.reserve(states_.size());
    for (const auto& kv : states_) {
        keys.push_back(kv.first);
    }
    std::sort(keys.begin(), keys.end());

    char num[64]{};
    for (uint16_t char_idx : keys) {
        const auto& st = states_.at(char_idx);
        oss << "[Spouse_" << char_idx << "]\n";
        std::snprintf(num, sizeof(num), "%.3f", clamp01(st.warmth));
        oss << "Warmth=" << num << "\n";
        std::snprintf(num, sizeof(num), "%.3f", clamp01(st.mood));
        oss << "Mood=" << num << "\n";
        std::snprintf(num, sizeof(num), "%.3f", clamp01(st.tension));
        oss << "Tension=" << num << "\n";
        std::snprintf(num, sizeof(num), "%.3f", clamp01(st.social_need));
        oss << "SocialNeed=" << num << "\n";
        std::snprintf(num, sizeof(num), "%.3f", clamp01(st.jealousy));
        oss << "Jealousy=" << num << "\n";
        oss << "BattlesTogether=" << st.battles_fought_together << "\n";
        oss << "ShopVisitsWithoutAffection=" << st.shop_visits_without_affection << "\n";
        if (st.personality_overridden) {
            oss << "Personality=" << spouse_personality_name(st.personality) << "\n";
        }
        oss << "\n";
    }
    return oss.str();
}

bool SpouseMindEngine::load_file(const std::wstring& path) {
    if (path.empty()) {
        return false;
    }
    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in.is_open()) {
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    if (in.bad()) {
        return false;
    }
    return load_from_ini_text(ss.str());
}

bool SpouseMindEngine::save_file_if_dirty(const std::wstring& path, uint64_t now_ms, bool force) {
    if (path.empty() || states_.empty()) {
        return false;
    }
    if (!dirty_ && !force) {
        return false;
    }
    if (!force && last_save_ms_ != 0 && now_ms >= last_save_ms_ && (now_ms - last_save_ms_) < kAutoSaveIntervalMs) {
        return false;
    }
    if (write_file_atomic(path, serialize_ini_text())) {
        dirty_ = false;
        last_save_ms_ = now_ms;
        return true;
    }
    return false;
}

SpouseEmotion SpouseMindEngine::record_event(
    uint16_t char_idx,
    WitchSchool school,
    MindEvent ev,
    uint64_t now_ms) noexcept {
    if (char_idx == kInvalidIndex16) {
        return SpouseEmotion::Calm;
    }
    auto& st = get_or_create(char_idx, school);
    const auto w = weights_for(st.personality);

    switch (ev) {
        case MindEvent::Kiss: {
            const bool rapid_repeat = (st.last_kiss_ms != 0 && now_ms >= st.last_kiss_ms && (now_ms - st.last_kiss_ms) < 45000);
            st.kisses_recent = rapid_repeat ? std::min<uint32_t>(st.kisses_recent + 1u, 10u) : 1u;
            const float diminish = (st.kisses_recent >= 3u) ? 0.45f : 1.0f;
            st.warmth = clamp01(st.warmth + 0.055f * w.warmth_gain * diminish);
            st.mood = clamp01(st.mood + 0.12f * w.mood_volatility * diminish);
            st.tension = clamp01(st.tension - 0.18f);
            st.social_need = clamp01(st.social_need - 0.35f);
            st.jealousy = clamp01(st.jealousy - 0.45f);
            st.shop_visits_without_affection = 0u;
            st.last_kiss_ms = now_ms;
            break;
        }
        case MindEvent::Hug:
            st.warmth = clamp01(st.warmth + 0.04f * w.warmth_gain);
            st.mood = clamp01(st.mood + 0.09f * w.mood_volatility);
            st.tension = clamp01(st.tension - 0.16f);
            st.social_need = clamp01(st.social_need - 0.30f);
            st.jealousy = clamp01(st.jealousy - 0.25f);
            st.shop_visits_without_affection = 0u;
            st.last_hug_ms = now_ms;
            break;
        case MindEvent::Summon:
            st.mood = clamp01(st.mood + (st.social_need > 0.65f ? 0.06f : 0.03f));
            st.social_need = clamp01(st.social_need - 0.15f);
            break;
        case MindEvent::FollowStart:
            st.mood = clamp01(st.mood + 0.05f);
            st.social_need = clamp01(st.social_need - 0.18f);
            break;
        case MindEvent::FollowStop:
            st.mood = clamp01(st.mood - 0.03f * w.mood_volatility);
            st.social_need = clamp01(st.social_need + 0.06f);
            break;
        case MindEvent::CombatStart:
            st.tension = clamp01(std::max(st.tension, 0.52f));
            st.mood = clamp01(st.mood + w.combat_enjoyment * 0.5f);
            st.last_combat_ms = now_ms;
            break;
        case MindEvent::CombatOutnumbered:
            st.tension = clamp01(st.tension + 0.22f);
            if (st.personality == SpousePersonality::Nurturing) {
                st.mood = clamp01(st.mood - 0.08f);
            }
            break;
        case MindEvent::CombatVictory:
            ++st.battles_fought_together;
            st.warmth = clamp01(st.warmth + 0.025f * w.warmth_gain);
            st.mood = clamp01(st.mood + (0.09f + w.combat_enjoyment));
            st.tension = clamp01(st.tension * 0.45f);
            st.social_need = clamp01(st.social_need - 0.10f);
            st.last_victory_ms = now_ms;
            break;
        case MindEvent::PlayerLowHp:
            st.tension = clamp01(st.tension + 0.28f * w.hp_worry_mult);
            st.mood = clamp01(st.mood - 0.16f * w.hp_worry_mult);
            st.last_low_hp_react_ms = now_ms;
            break;
        case MindEvent::SpouseLowHp:
            st.tension = clamp01(st.tension + 0.24f);
            st.mood = clamp01(st.mood - 0.12f);
            st.last_low_hp_react_ms = now_ms;
            break;
        case MindEvent::CombatModeFight:
            st.mood = clamp01(st.mood + (w.combat_enjoyment > 0.0f ? 0.07f : 0.02f));
            break;
        case MindEvent::CombatModePassive:
            st.mood = clamp01(st.mood - w.passive_penalty);
            break;
        case MindEvent::WardrobeChange:
            st.mood = clamp01(st.mood + 0.05f);
            st.warmth = clamp01(st.warmth + 0.015f * w.warmth_gain);
            st.social_need = clamp01(st.social_need - 0.12f);
            st.last_wardrobe_ms = now_ms;
            break;
        case MindEvent::WardrobeHideSlot:
            st.mood = clamp01(st.mood + (st.warmth >= 0.65f ? 0.04f : -0.04f));
            st.last_wardrobe_ms = now_ms;
            break;
        case MindEvent::ShopVisit:
            ++st.shop_visits_without_affection;
            if (st.shop_visits_without_affection >= 3u) {
                st.mood = clamp01(st.mood - 0.07f * w.mood_volatility);
                st.social_need = clamp01(st.social_need + 0.10f);
            } else {
                st.mood = clamp01(st.mood + 0.01f);
            }
            st.last_shop_ms = now_ms;
            break;
        case MindEvent::RideStart:
            st.mood = clamp01(st.mood + 0.04f);
            st.warmth = clamp01(st.warmth + 0.01f * w.warmth_gain);
            st.social_need = clamp01(st.social_need - 0.10f);
            break;
        case MindEvent::RideStop:
            break;
        case MindEvent::WeatherHarsh:
            st.mood = clamp01(st.mood - 0.04f);
            st.tension = clamp01(st.tension + 0.08f);
            st.last_weather_react_ms = now_ms;
            break;
        case MindEvent::Nightfall:
            st.tension = clamp01(st.tension + 0.05f);
            st.social_need = clamp01(st.social_need + 0.08f);
            st.last_night_react_ms = now_ms;
            break;
        case MindEvent::ReunionLong:
            st.mood = clamp01(st.mood + 0.08f);
            st.warmth = clamp01(st.warmth + 0.02f * w.warmth_gain);
            st.social_need = clamp01(st.social_need - 0.25f);
            st.away_seconds_accum = 0.0f;
            break;
        case MindEvent::WitchMagicCast:
            st.tension = clamp01(st.tension + 0.06f);
            st.mood = clamp01(st.mood + 0.02f);
            break;
        case MindEvent::ManualBanter:
            st.social_need = clamp01(st.social_need - 0.10f);
            st.mood = clamp01(st.mood + 0.02f);
            break;
        case MindEvent::Jealousy:
            st.jealousy = clamp01(st.jealousy + 0.38f);
            st.mood = clamp01(st.mood - 0.12f);
            st.tension = clamp01(st.tension + 0.14f);
            st.last_jealousy_react_ms = now_ms;
            break;
    }

    dirty_ = true;
    return classify_spouse_emotion(st);
}

void SpouseMindEngine::apply_decay(
    SpouseMindState& st,
    float dt_sec,
    bool spouse_near,
    bool in_combat,
    bool is_following) noexcept {
    if (dt_sec <= 0.0f || dt_sec > 30.0f) {
        return;
    }
    // Tension relaxes smoothly out of combat, stays elevated while enemies are engaged.
    if (!in_combat) {
        st.tension = clamp01(st.tension - dt_sec * 0.018f);
    } else {
        st.tension = clamp01(std::max(st.tension, 0.45f) + dt_sec * 0.008f);
    }

    // Mood drifts gently toward a baseline anchored by warmth (warm spouses recover faster).
    const float mood_baseline = 0.44f + 0.22f * st.warmth;
    const float mood_drift = (mood_baseline - st.mood) * std::min(1.0f, dt_sec * 0.0018f);
    st.mood = clamp01(st.mood + mood_drift);

    // Social need grows slowly over time; much faster if neglected and far away.
    if (spouse_near && is_following) {
        st.social_need = clamp01(st.social_need + dt_sec * 0.00055f);
    } else if (!spouse_near) {
        st.social_need = clamp01(st.social_need + dt_sec * 0.0012f);
        st.away_seconds_accum = std::min(3600.0f, st.away_seconds_accum + dt_sec);
    } else {
        st.social_need = clamp01(st.social_need + dt_sec * 0.0008f);
    }

    // Jealousy cools slowly over time when no other woman is lingering near the player.
    if (st.jealousy > 0.0f) {
        st.jealousy = clamp01(st.jealousy - dt_sec * 0.0028f);
    }

    // High social need slowly nudges mood downward until acknowledged.
    if (st.social_need > 0.78f && !in_combat) {
        st.mood = clamp01(st.mood - dt_sec * 0.0009f);
    }
}

AutonomousDecision SpouseMindEngine::evaluate_utility_ai(
    const SpouseMindState& st,
    SpouseEmotion emo,
    const MindSensorInput& in) noexcept {
    AutonomousDecision best{};
    if (!in.enable_autonomy || !in.spouse_present || in.kiss_active || in.shop_open) {
        return best;
    }

    const uint64_t cd_ms = static_cast<uint64_t>(std::max<uint32_t>(5u, in.autonomy_cooldown_sec)) * 1000ull;
    if (st.last_decision_ms != 0 && in.now_ms >= st.last_decision_ms && (in.now_ms - st.last_decision_ms) < cd_ms) {
        return best;
    }

    const auto w = weights_for(st.personality);
    const bool in_combat = (in.enemy_count > 0);
    const bool player_hurt = (in.player_hp_ratio >= 0.0f && in.player_hp_ratio < 0.55f);
    const bool player_critical = (in.player_hp_ratio >= 0.0f && in.player_hp_ratio < 0.35f);
    const bool spouse_critical = (in.spouse_hp_ratio >= 0.0f && in.spouse_hp_ratio < 0.32f);

    auto consider = [&](AutonomousDecisionKind kind, float score, const char* reason) {
        if (score > best.score && score >= 0.55f) {
            best.kind = kind;
            best.emotion = emo;
            best.score = score;
            best.reason = reason;
        }
    };

    // 1. Protective Witch blessing when player is hurt or outnumbered in combat.
    if (in.allow_autonomous_combat && in.witch_school != WitchSchool::None && in_combat) {
        float s = 0.0f;
        if (player_critical) {
            s = 0.92f + w.bless_bias;
        } else if (player_hurt) {
            s = 0.70f + w.bless_bias + 0.10f * st.warmth;
        } else if (in.enemy_count >= 3u) {
            s = 0.58f + w.bless_bias;
        }
        consider(AutonomousDecisionKind::CastProtectiveBlessing, s, "protecting injured or outnumbered partner");
    }

    // 2. Auto-equip weapon on sudden combat threat.
    if (in.allow_autonomous_combat && in_combat && !in.combat_passive &&
        in.has_configured_weapon && !in.weapon_already_equipped) {
        consider(AutonomousDecisionKind::EquipCombatWeapon, 0.84f, "drawing weapon for combat");
    }

    // 3. Tactical retreat/hold-back when spouse HP is critical (Daemoness never retreats or falters).
    if (in.allow_autonomous_combat && in_combat && !in.combat_passive && spouse_critical &&
        st.personality != SpousePersonality::Daemoness) {
        float s = 0.74f - (st.personality == SpousePersonality::Fierce ? 0.22f : 0.0f);
        consider(AutonomousDecisionKind::HoldBackCombat, s, "low spouse HP tactical pullback");
    }

    // 4. Press combat aggro when following in Fight mode and enemies threaten Kliff.
    if (in.allow_autonomous_combat && in_combat && in.is_following && !in.combat_passive &&
        (!spouse_critical || st.personality == SpousePersonality::Daemoness)) {
        float s = 0.50f + w.aggro_press_bias + (in.enemy_count >= 2u ? 0.14f : 0.0f) + (player_hurt ? 0.14f : 0.0f);
        consider(AutonomousDecisionKind::PressCombatAggro, s, "moving to peel enemies off partner");
    }

    // 5. Spouse-initiated affection: calm, out of combat, close, warm, after victory or reunion, off long cooldown.
    if (in.allow_autonomous_affection && !in_combat && !in.is_mounted &&
        in.dist_to_player_m <= 1.35f && st.warmth >= 0.68f && st.mood >= 0.62f &&
        emo != SpouseEmotion::Grumpy && emo != SpouseEmotion::Worried) {
        const bool affection_off_cd = (st.last_autonomous_affection_ms == 0 ||
            (in.now_ms >= st.last_autonomous_affection_ms &&
             (in.now_ms - st.last_autonomous_affection_ms) >= kAutonomousAffectionCooldownMs));
        const bool kiss_not_just_now = (st.last_kiss_ms == 0 ||
            (in.now_ms >= st.last_kiss_ms && (in.now_ms - st.last_kiss_ms) >= 90000));
        if (affection_off_cd && kiss_not_just_now) {
            const bool post_victory = (st.last_victory_ms != 0 && in.now_ms >= st.last_victory_ms &&
                                       (in.now_ms - st.last_victory_ms) <= 35000);
            float s = 0.36f + 0.22f * st.warmth + 0.14f * st.social_need + w.affection_init_bias;
            if (post_victory) {
                s += 0.20f;
            }
            consider(AutonomousDecisionKind::InitiateAffection, s, post_victory ? "post-battle relief embrace" : "warm spontaneous affection");
        }
    }

    return best;
}

MindTickResult SpouseMindEngine::tick(const MindSensorInput& in) noexcept {
    MindTickResult res{};
    if (!in.enable_mind || in.spouse_char_idx == kInvalidIndex16) {
        return res;
    }

    auto& st = get_or_create(in.spouse_char_idx, in.witch_school);
    const bool in_combat = (in.enemy_count > 0);
    const bool spouse_near = in.spouse_present && in.dist_to_player_m <= 12.0f;

    float dt_sec = 0.0f;
    if (st.last_update_ms != 0 && in.now_ms > st.last_update_ms) {
        dt_sec = static_cast<float>(in.now_ms - st.last_update_ms) * 0.001f;
    }
    st.last_update_ms = in.now_ms;

    apply_decay(st, dt_sec, spouse_near, in_combat, in.is_following);

    auto emit_reaction = [&](MindEvent ev, bool high_prio) {
        const SpouseEmotion emo = record_event(in.spouse_char_idx, in.witch_school, ev, in.now_ms);
        if (!res.reaction.triggered || (high_prio && !res.reaction.high_priority)) {
            res.reaction.triggered = true;
            res.reaction.event = ev;
            res.reaction.emotion = emo;
            res.reaction.high_priority = high_prio;
        }
    };

    if (spouse_near) {
        // Detect long reunion when spouse becomes nearby after prolonged separation.
        if (st.away_seconds_accum >= kLongAbsenceSeconds && !in_combat) {
            emit_reaction(MindEvent::ReunionLong, false);
        }
        st.away_seconds_accum = 0.0f;
        st.last_near_player_ms = in.now_ms;
    }

    // Combat start / outnumbered / victory edge detection.
    if (in.spouse_present) {
        if (in_combat) {
            if (!st.was_in_combat) {
                st.was_in_combat = true;
                st.peak_combat_enemies = in.enemy_count;
                emit_reaction(MindEvent::CombatStart, true);
            } else {
                if (in.enemy_count > st.peak_combat_enemies) {
                    const bool just_outnumbered = (st.peak_combat_enemies < 3u && in.enemy_count >= 3u);
                    st.peak_combat_enemies = in.enemy_count;
                    if (just_outnumbered) {
                        emit_reaction(MindEvent::CombatOutnumbered, true);
                    }
                }
            }
        } else if (st.was_in_combat) {
            st.was_in_combat = false;
            const uint32_t peak = st.peak_combat_enemies;
            st.peak_combat_enemies = 0;
            if (peak > 0 && in.now_ms >= st.last_combat_ms && (in.now_ms - st.last_combat_ms) >= 3500) {
                emit_reaction(MindEvent::CombatVictory, true);
            }
        }
    } else {
        st.was_in_combat = false;
        st.peak_combat_enemies = 0;
    }

    // Live HP worry reactions (player or spouse dropping below threshold).
    if (in.spouse_present && !in.kiss_active) {
        const bool hp_off_cd = (st.last_low_hp_react_ms == 0 ||
            (in.now_ms >= st.last_low_hp_react_ms && (in.now_ms - st.last_low_hp_react_ms) >= kLowHpReactCooldownMs));
        if (hp_off_cd) {
            if (in.player_hp_ratio >= 0.0f && in.player_hp_ratio < 0.40f) {
                emit_reaction(MindEvent::PlayerLowHp, true);
            } else if (in.spouse_hp_ratio >= 0.0f && in.spouse_hp_ratio < 0.35f) {
                emit_reaction(MindEvent::SpouseLowHp, true);
            }
        }
    }

    // Live weather and nightfall edge transitions (requires baseline first so world load does not spam).
    if (in.spouse_present && !in_combat && !in.kiss_active && !in.shop_open) {
        const bool harsh_now = in.weather_valid && ((in.weather_mask & weather_flag::kHarshMask) != 0u);
        const bool night_now = is_night_hour(in.ingame_hour);
        if (!st.has_env_baseline) {
            if (in.weather_valid || in.ingame_hour >= 0) {
                st.last_weather_harsh = harsh_now;
                st.last_was_night = night_now;
                st.has_env_baseline = true;
            }
        } else {
            if (in.weather_valid && harsh_now && !st.last_weather_harsh) {
                const bool w_cd = (st.last_weather_react_ms == 0 ||
                    (in.now_ms >= st.last_weather_react_ms && (in.now_ms - st.last_weather_react_ms) >= kWeatherReactCooldownMs));
                if (w_cd) {
                    emit_reaction(MindEvent::WeatherHarsh, false);
                }
            }
            if (in.ingame_hour >= 0 && night_now && !st.last_was_night) {
                const bool n_cd = (st.last_night_react_ms == 0 ||
                    (in.now_ms >= st.last_night_react_ms && (in.now_ms - st.last_night_react_ms) >= kNightReactCooldownMs));
                if (n_cd) {
                    emit_reaction(MindEvent::Nightfall, false);
                }
            }
            if (in.weather_valid) {
                st.last_weather_harsh = harsh_now;
            }
            if (in.ingame_hour >= 0) {
                st.last_was_night = night_now;
            }
        }
    }

    // Active jealousy sensor: if the player lingers near another female NPC out of combat, Witch reacts.
    if (in.enable_jealousy && in.spouse_present && spouse_near && !in_combat && !in.kiss_active && !in.shop_open) {
        if (in.other_female_near_player) {
            st.other_female_linger_sec = std::min(60.0f, st.other_female_linger_sec + dt_sec);
            const uint64_t j_cd_ms = static_cast<uint64_t>(std::max<uint32_t>(10u, in.jealousy_cooldown_sec)) * 1000ull;
            const bool j_off_cd = (st.last_jealousy_react_ms == 0 ||
                (in.now_ms >= st.last_jealousy_react_ms && (in.now_ms - st.last_jealousy_react_ms) >= j_cd_ms));
            if (st.other_female_linger_sec >= 3.5f && j_off_cd) {
                st.other_female_linger_sec = 0.0f;
                emit_reaction(MindEvent::Jealousy, true);
            }
        } else {
            st.other_female_linger_sec = std::max(0.0f, st.other_female_linger_sec - dt_sec * 1.5f);
        }
    } else {
        st.other_female_linger_sec = 0.0f;
    }

    const SpouseEmotion emo = classify_spouse_emotion(st);
    res.emotion = emo;
    res.state_valid = true;

    const float elapsed_sec = static_cast<float>(in.now_ms % 3600000ull) * 0.001f;
    res.expression = compute_expression_pose(st, elapsed_sec, in.dist_to_player_m, in_combat, 1.0f);

    res.decision = evaluate_utility_ai(st, emo, in);
    return res;
}

void SpouseMindEngine::commit_decision(uint16_t char_idx, AutonomousDecisionKind kind, uint64_t now_ms) noexcept {
    if (char_idx == kInvalidIndex16 || kind == AutonomousDecisionKind::None) {
        return;
    }
    auto it = states_.find(char_idx);
    if (it == states_.end()) {
        return;
    }
    it->second.last_decision_ms = now_ms;
    if (kind == AutonomousDecisionKind::InitiateAffection) {
        it->second.last_autonomous_affection_ms = now_ms;
    }
}

WitchSpellChoice select_witch_combat_spell(const WitchSpellContext& ctx) noexcept {
    WitchSpellChoice out{};

    const bool player_hp_valid = (ctx.player_hp_ratio >= 0.0f && ctx.player_hp_ratio <= 1.0f);
    const bool spouse_hp_valid = (ctx.spouse_hp_ratio >= 0.0f && ctx.spouse_hp_ratio <= 1.0f);

    float heal_thresh = 0.62f;
    if (ctx.personality == SpousePersonality::Nurturing ||
        ctx.emotion == SpouseEmotion::Worried ||
        ctx.emotion == SpouseEmotion::Affectionate) {
        heal_thresh = 0.75f;
    } else if (ctx.personality == SpousePersonality::Fierce || ctx.emotion == SpouseEmotion::FiredUp) {
        heal_thresh = 0.48f;
    }
    constexpr float kSupportHealThresh = 0.85f;

    const bool player_needs_heal = player_hp_valid &&
        ((ctx.player_hp_ratio < heal_thresh) || (ctx.prefer_support && ctx.player_hp_ratio < kSupportHealThresh));
    const bool spouse_needs_heal = spouse_hp_valid && (ctx.spouse_hp_ratio < heal_thresh);

    // 1. Heal when partner or spouse needs healing and heal is ready.
    if (ctx.has_heal && ctx.heal_ready && (player_needs_heal || spouse_needs_heal)) {
        out.kind = WitchSpellKind::Heal;
        out.reason = player_needs_heal ? "healing injured partner" : "mending own wounds";
        const float spouse_also_thresh = std::min(heal_thresh + 0.10f, 0.90f);
        out.also_heal_spouse = spouse_hp_valid && (ctx.spouse_hp_ratio < spouse_also_thresh);
        return out;
    }

    // 2. Combat buff when enemies are engaged and blessing is enabled & needed.
    if (ctx.enemy_count > 0u && ctx.has_buff && ctx.allow_player_blessing && ctx.buff_needed) {
        const bool wants_defensive_buff =
            ctx.prefer_support ||
            ctx.personality == SpousePersonality::Analytical ||
            ctx.personality == SpousePersonality::Nurturing ||
            ctx.personality == SpousePersonality::Guarded ||
            ctx.emotion == SpouseEmotion::Worried ||
            ctx.enemy_count >= 2u ||
            (player_hp_valid && ctx.player_hp_ratio < kSupportHealThresh);
        if (wants_defensive_buff) {
            out.kind = WitchSpellKind::Buff;
            out.reason = ctx.prefer_support ? "casting protective combat blessing" : "refreshing combat blessing";
            return out;
        }
    }

    // 3. Offensive spells (AoE for 2+ enemies, SingleTarget for 1 enemy, with AoE fallback).
    if (ctx.allow_offense) {
        if (ctx.enemy_count >= 2u && ctx.has_aoe) {
            out.kind = WitchSpellKind::AoE;
            out.reason = "blasting enemy pack with area magic";
            return out;
        }
        if (ctx.enemy_count > 0u && ctx.has_single_target) {
            out.kind = WitchSpellKind::SingleTarget;
            out.reason = "striking target with focused magic";
            return out;
        }
        if (ctx.enemy_count > 0u && ctx.has_aoe) {
            out.kind = WitchSpellKind::AoE;
            out.reason = "casting area magic fallback";
            return out;
        }
    }

    // 4. Support-only heal fallback when prefer_support is requested.
    if (ctx.prefer_support && ctx.has_heal && ctx.heal_ready) {
        out.kind = WitchSpellKind::Heal;
        out.also_heal_spouse = spouse_hp_valid && (ctx.spouse_hp_ratio < 0.90f);
        out.reason = "protective healing fallback";
        return out;
    }

    return out;
}

} // namespace nax::sj
