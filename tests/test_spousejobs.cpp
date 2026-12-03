#include "sj_config.h"
#include "sj_model.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

struct TestCase {
    const char* name;
    std::function<void()> fn;
};

std::vector<TestCase>& registry() {
    static std::vector<TestCase> cases;
    return cases;
}

struct TestRegistrar {
    TestRegistrar(const char* name, std::function<void()> fn) {
        registry().push_back({name, std::move(fn)});
    }
};

#define TEST_CASE(name) \
    void test_##name(); \
    static TestRegistrar reg_##name(#name, test_##name); \
    void test_##name()

#define REQUIRE(cond) \
    do { \
        if (!(cond)) { \
            std::fprintf(stderr, "  ASSERTION FAILED at %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            throw 1; \
        } \
    } while (false)

std::wstring make_temp_ini_path(const wchar_t* suffix) {
    wchar_t tmp_dir[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp_dir);
    return std::wstring(tmp_dir) + L"nax_sj_test_" + std::to_wstring(GetCurrentProcessId()) + L"_" + suffix + L".ini";
}

nax::sj::ResolvedJobInteractions make_default_job_keys() {
    nax::sj::ResolvedJobInteractions keys{};
    keys.shop_360_idx = 6;
    keys.shop_120_idx = 5;
    keys.func_talk_360_idx = 289;
    return keys;
}

TEST_CASE(default_config_enables_witch_and_job_preservation_with_no_hotkeys) {
    const auto cfg = nax::sj::default_config();
    REQUIRE(cfg.enabled);
    REQUIRE(cfg.preserve_witches);
    REQUIRE(cfg.preserve_all_job_npcs);
    REQUIRE(cfg.live_dynamic_guard);
    REQUIRE(cfg.audio_feedback);
    REQUIRE(cfg.hotkey_toggle == 0u);
    REQUIRE(cfg.hotkey_dump == 0u);
}

TEST_CASE(parse_config_handles_utf8_bom_comments_and_roundtrip) {
    const std::string raw =
        "\xEF\xBB\xBF"
        "; comment line\n"
        "[General]\n"
        "Enabled=false\n"
        "PreserveWitches=1\n"
        "PreserveAllJobNpcs=0\n"
        "LiveDynamicGuard=false\n"
        "AudioFeedback=no\n"
        "[Hotkeys]\n"
        "ToggleEnabled=F11\n"
        "DumpSpouseStatus=F12\n";
    const auto cfg = nax::sj::parse_config_text(raw);
    REQUIRE(!cfg.enabled);
    REQUIRE(cfg.preserve_witches);
    REQUIRE(!cfg.preserve_all_job_npcs);
    REQUIRE(!cfg.live_dynamic_guard);
    REQUIRE(!cfg.audio_feedback);
    REQUIRE(cfg.hotkey_toggle == static_cast<uint32_t>(VK_F11));
    REQUIRE(cfg.hotkey_dump == static_cast<uint32_t>(VK_F12));

    const auto roundtrip = nax::sj::parse_config_text(nax::sj::serialize_config(cfg));
    REQUIRE(roundtrip.enabled == cfg.enabled);
    REQUIRE(roundtrip.preserve_witches == cfg.preserve_witches);
    REQUIRE(roundtrip.preserve_all_job_npcs == cfg.preserve_all_job_npcs);
    REQUIRE(roundtrip.live_dynamic_guard == cfg.live_dynamic_guard);
    REQUIRE(roundtrip.audio_feedback == cfg.audio_feedback);
    REQUIRE(roundtrip.hotkey_toggle == cfg.hotkey_toggle);
    REQUIRE(roundtrip.hotkey_dump == cfg.hotkey_dump);
}

TEST_CASE(clamp_config_rejects_duplicate_and_unsafe_hotkeys) {
    nax::sj::SpouseJobsConfig cfg = nax::sj::default_config();
    cfg.hotkey_toggle = VK_F10;
    cfg.hotkey_dump = VK_F10;
    const auto clamped_dup = nax::sj::clamp_config(cfg);
    REQUIRE(clamped_dup.hotkey_toggle == static_cast<uint32_t>(VK_F10));
    REQUIRE(clamped_dup.hotkey_dump == 0u);

    REQUIRE(!nax::sj::is_supported_hotkey(VK_ESCAPE));
    REQUIRE(!nax::sj::is_supported_hotkey(VK_LBUTTON));
    REQUIRE(!nax::sj::is_supported_hotkey(VK_SPACE));
    REQUIRE(!nax::sj::is_supported_hotkey(VK_CONTROL));
    REQUIRE(nax::sj::is_supported_hotkey(0u));
    REQUIRE(nax::sj::is_supported_hotkey('G'));
    REQUIRE(nax::sj::is_supported_hotkey(VK_F11));

    const std::string bad_ini =
        "[Hotkeys]\n"
        "ToggleEnabled=ESC\n"
        "DumpSpouseStatus=NotAKey\n";
    const auto parsed = nax::sj::parse_config_text(bad_ini);
    REQUIRE(parsed.hotkey_toggle == 0u);
    REQUIRE(parsed.hotkey_dump == 0u);
}

TEST_CASE(config_file_create_reload_and_save_preserves_values) {
    const std::wstring path = make_temp_ini_path(L"roundtrip");
    DeleteFileW(path.c_str());

    nax::sj::SpouseJobsConfig cfg{};
    const auto st = nax::sj::load_or_create_config_file(path, cfg);
    REQUIRE(st == nax::sj::ConfigLoadStatus::Created);
    REQUIRE(cfg.enabled);
    REQUIRE(cfg.preserve_witches);
    REQUIRE(cfg.preserve_all_job_npcs);

    cfg.preserve_all_job_npcs = false;
    cfg.hotkey_toggle = '0';
    cfg.hotkey_dump = '9';
    REQUIRE(nax::sj::hotkey_name('0') == "D0");
    REQUIRE(nax::sj::hotkey_name('9') == "D9");
    const uint32_t alt_f9 = nax::sj::parse_hotkey_value("Alt+F9", 0);
    REQUIRE(alt_f9 == (static_cast<uint32_t>(VK_F9) | 0x00020000u));
    REQUIRE(nax::sj::hotkey_name(alt_f9) == "Alt+F9");
    REQUIRE(nax::sj::parse_hotkey_value("Alt+F4", 0) == 0);
    REQUIRE(nax::sj::save_config_file(path, cfg));

    nax::sj::SpouseJobsConfig reloaded{};
    REQUIRE(nax::sj::reload_config_file(path, reloaded));
    REQUIRE(reloaded.enabled);
    REQUIRE(reloaded.preserve_witches);
    REQUIRE(!reloaded.preserve_all_job_npcs);
    REQUIRE(reloaded.hotkey_toggle == static_cast<uint32_t>('0'));
    REQUIRE(reloaded.hotkey_dump == static_cast<uint32_t>('9'));

    // Empty mid-write file must be rejected by reload_config_file without overwriting reloaded.
    {
        std::ofstream trunc(path.c_str(), std::ios::binary | std::ios::trunc);
        REQUIRE(trunc.is_open());
    }
    REQUIRE(!nax::sj::reload_config_file(path, reloaded));
    REQUIRE(!reloaded.preserve_all_job_npcs);
    REQUIRE(reloaded.hotkey_toggle == static_cast<uint32_t>('0'));

    DeleteFileW(path.c_str());
}

TEST_CASE(is_witch_store_character_detects_all_four_witch_stores_and_rejects_ordinary_merchants) {
    REQUIRE(nax::sj::is_witch_store_character("NHW_Unique_power_Witch_Store", "Store_Crim_Witch"));
    REQUIRE(nax::sj::is_witch_store_character("NHW_Unique_Wisdom_Witch_Store", "Store_Her_Witch"));
    REQUIRE(nax::sj::is_witch_store_character("NHW_Unique_Goodness_Witch_Store", "Store_Pai_Witch"));
    REQUIRE(nax::sj::is_witch_store_character("NHW_Unique_Modesty_Witch_Store", "Store_Dem_Witch"));
    REQUIRE(nax::sj::is_witch_store_character("Some_NPC", "Store_Dem_Witch"));
    REQUIRE(!nax::sj::is_witch_store_character("NHW_Blacksmith_01", "Store_Blacksmith_01"));
    REQUIRE(!nax::sj::is_witch_store_character("NHW_Villager_01", ""));
}

TEST_CASE(should_preserve_character_job_honors_enabled_witches_and_all_jobs_flags) {
    nax::sj::CharacterJobRecord witch{};
    witch.is_marriageable = true;
    witch.is_witch_store = true;
    witch.npc_idx = 232;
    witch.store_idx = 180;
    witch.npc_func_mask = 0x1;

    nax::sj::CharacterJobRecord blacksmith{};
    blacksmith.is_marriageable = true;
    blacksmith.is_witch_store = false;
    blacksmith.npc_idx = 40;
    blacksmith.store_idx = nax::sj::kInvalidIndex16;
    blacksmith.npc_func_mask = 0x20;

    nax::sj::CharacterJobRecord non_marriageable = witch;
    non_marriageable.is_marriageable = false;

    nax::sj::CharacterJobRecord jobless{};
    jobless.is_marriageable = true;
    jobless.npc_idx = nax::sj::kInvalidIndex16;

    auto cfg = nax::sj::default_config();
    REQUIRE(nax::sj::should_preserve_character_job(witch, cfg));
    REQUIRE(nax::sj::should_preserve_character_job(blacksmith, cfg));
    REQUIRE(!nax::sj::should_preserve_character_job(non_marriageable, cfg));
    REQUIRE(!nax::sj::should_preserve_character_job(jobless, cfg));

    cfg.preserve_all_job_npcs = false;
    REQUIRE(nax::sj::should_preserve_character_job(witch, cfg));
    REQUIRE(!nax::sj::should_preserve_character_job(blacksmith, cfg));

    cfg.preserve_witches = false;
    REQUIRE(!nax::sj::should_preserve_character_job(witch, cfg));
    REQUIRE(!nax::sj::should_preserve_character_job(blacksmith, cfg));

    cfg = nax::sj::default_config();
    cfg.enabled = false;
    REQUIRE(!nax::sj::should_preserve_character_job(witch, cfg));
    REQUIRE(!nax::sj::should_preserve_character_job(blacksmith, cfg));
}

TEST_CASE(select_job_interaction_key_prefers_shop_for_stores_and_func_talk_for_services) {
    const auto keys = make_default_job_keys();

    nax::sj::CharacterJobRecord store_npc{};
    store_npc.store_idx = 180;
    store_npc.npc_func_mask = 0x1;
    REQUIRE(nax::sj::select_job_interaction_key(store_npc, keys) == 6u);

    nax::sj::CharacterJobRecord service_npc{};
    service_npc.store_idx = nax::sj::kInvalidIndex16;
    service_npc.npc_func_mask = 0x20;
    REQUIRE(nax::sj::select_job_interaction_key(service_npc, keys) == 289u);

    // Fallback when Npc_Shop_360 is missing.
    auto fallback_keys = keys;
    fallback_keys.shop_360_idx = nax::sj::kInvalidIndex16;
    REQUIRE(nax::sj::select_job_interaction_key(store_npc, fallback_keys) == 5u);

    // Fallback when Npc_FuncNpcTalk_360 is missing.
    fallback_keys = keys;
    fallback_keys.func_talk_360_idx = nax::sj::kInvalidIndex16;
    REQUIRE(nax::sj::select_job_interaction_key(service_npc, fallback_keys) == 6u);

    nax::sj::ResolvedJobInteractions empty{};
    REQUIRE(nax::sj::select_job_interaction_key(store_npc, empty) == nax::sj::kInvalidIndex16);
}

TEST_CASE(build_augmented_interaction_array_appends_without_duplicates_and_enforces_bounds) {
    const auto keys = make_default_job_keys();
    std::vector<uint16_t> out;

    // Empty original array gets the job key appended cleanly.
    REQUIRE(nax::sj::build_augmented_interaction_array(nullptr, 0, 6, keys, out));
    REQUIRE(out.size() == 1 && out[0] == 6u);

    // Existing non-job interactions are preserved in exact order with job key appended.
    const uint16_t existing[] = {12, 45, 77};
    REQUIRE(nax::sj::build_augmented_interaction_array(existing, 3, 6, keys, out));
    REQUIRE(out.size() == 4);
    REQUIRE(out[0] == 12u && out[1] == 45u && out[2] == 77u && out[3] == 6u);

    // Already contains any recognized job interaction -> returns false (no duplicate added).
    const uint16_t with_shop[] = {12, 5, 77};
    REQUIRE(!nax::sj::build_augmented_interaction_array(with_shop, 3, 6, keys, out));
    REQUIRE(out.empty());

    // Null pointer with nonzero count is rejected.
    REQUIRE(!nax::sj::build_augmented_interaction_array(nullptr, 2, 6, keys, out));

    // At kMaxSaneCharInteractions capacity -> rejected without overflow.
    std::vector<uint16_t> full(nax::sj::kMaxSaneCharInteractions, 99u);
    REQUIRE(!nax::sj::build_augmented_interaction_array(full.data(), static_cast<uint32_t>(full.size()), 6, keys, out));
}

TEST_CASE(is_marital_state_married_matches_only_state_two) {
    REQUIRE(!nax::sj::is_marital_state_married(nax::sj::kMaritalStateSingle));
    REQUIRE(!nax::sj::is_marital_state_married(nax::sj::kMaritalStateDating));
    REQUIRE(nax::sj::is_marital_state_married(nax::sj::kMaritalStateMarried));
    REQUIRE(!nax::sj::is_marital_state_married(nax::sj::kMaritalStateDivorced));
    REQUIRE(!nax::sj::is_marital_state_married(255u));
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 3 && std::strcmp(argv[1], "--write-default-ini") == 0) {
        std::ofstream out(argv[2], std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            std::fprintf(stderr, "Failed to open output INI path: %s\n", argv[2]);
            return 2;
        }
        const std::string content = nax::sj::serialize_config(nax::sj::default_config());
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!out.good()) {
            std::fprintf(stderr, "Failed to write output INI path: %s\n", argv[2]);
            return 2;
        }
        return 0;
    }

    for (const auto& tc : registry()) {
        try {
            tc.fn();
            ++g_passed;
            std::printf("[PASS] tests/test_spousejobs.cpp::%s\n", tc.name);
        } catch (...) {
            ++g_failed;
            std::printf("[FAIL] tests/test_spousejobs.cpp::%s\n", tc.name);
        }
    }
    std::printf("\nNax-SpouseJobs native C++ tests: %d passed, %d failed.\n", g_passed, g_failed);
    return (g_failed == 0) ? 0 : 1;
}
