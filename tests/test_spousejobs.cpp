#include "sj_banter.h"
#include "sj_config.h"
#include "sj_icon_loader.h"
#include "sj_kiss.h"
#include "sj_model.h"
#include "sj_voice_player.h"
#include "sj_wardrobe.h"

#include <windows.h>

#include <cmath>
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

TEST_CASE(default_config_enables_witch_and_job_preservation_with_ctrl_f2_menu_only) {
    const auto cfg = nax::sj::default_config();
    REQUIRE(cfg.enabled);
    REQUIRE(cfg.preserve_witches);
    REQUIRE(cfg.preserve_all_job_npcs);
    REQUIRE(cfg.live_dynamic_guard);
    REQUIRE(cfg.audio_feedback);
    REQUIRE(cfg.enable_romance_interactions);
    REQUIRE(cfg.enable_affection_buff);
    REQUIRE(cfg.affection_buff_skill_key == 10030u);
    REQUIRE(cfg.affection_buff_cooldown_seconds == 5u);
    REQUIRE(cfg.extra_spouse_interactions.empty());
    REQUIRE(cfg.hotkey_menu == nax::sj::parse_hotkey_value("Ctrl+F2", 0));
    REQUIRE(cfg.hotkey_toggle == 0u);
    REQUIRE(cfg.hotkey_dump == 0u);
    REQUIRE(cfg.hotkey_summon == 0u);
    REQUIRE(cfg.hotkey_toggle_follow == 0u);
    REQUIRE(cfg.hotkey_banter == 0u);
    REQUIRE(cfg.hotkey_toggle_combat_mode == 0u);
    REQUIRE(cfg.hotkey_equip_weapon == 0u);
    REQUIRE(cfg.hotkey_toggle_ride == 0u);
    REQUIRE(cfg.hotkey_wardrobe == 0u);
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

TEST_CASE(romance_config_roundtrip_clamping_and_summon_hotkey_dedup) {
    const std::string raw =
        "[Romance]\n"
        "EnableRomanceInteractions=0\n"
        "EnableAffectionBuff=1\n"
        "AffectionBuffSkillKey=10030\n"
        "AffectionBuffCooldownSeconds=0\n"
        "ExtraSpouseInteractions=Npc_Kiss_360, 1000412\n"
        "[Hotkeys]\n"
        "ToggleEnabled=Ctrl+F8\n"
        "DumpSpouseStatus=Ctrl+F9\n"
        "SummonSpouse=Ctrl+F8\n";
    const auto cfg = nax::sj::parse_config_text(raw);
    REQUIRE(!cfg.enable_romance_interactions);
    REQUIRE(cfg.enable_affection_buff);
    REQUIRE(cfg.affection_buff_skill_key == 10030u);
    REQUIRE(cfg.affection_buff_cooldown_seconds == 1u); // clamped up from 0
    REQUIRE(cfg.extra_spouse_interactions == "Npc_Kiss_360, 1000412");
    REQUIRE(cfg.hotkey_toggle == (static_cast<uint32_t>(VK_F8) | 0x00010000u));
    REQUIRE(cfg.hotkey_dump == (static_cast<uint32_t>(VK_F9) | 0x00010000u));
    REQUIRE(cfg.hotkey_summon == 0u); // duplicate with ToggleEnabled rejected

    auto cfg2 = cfg;
    cfg2.hotkey_summon = nax::sj::parse_hotkey_value("Alt+H", 0);
    const auto rt = nax::sj::parse_config_text(nax::sj::serialize_config(cfg2));
    REQUIRE(rt.enable_romance_interactions == cfg2.enable_romance_interactions);
    REQUIRE(rt.enable_affection_buff == cfg2.enable_affection_buff);
    REQUIRE(rt.affection_buff_skill_key == cfg2.affection_buff_skill_key);
    REQUIRE(rt.affection_buff_cooldown_seconds == cfg2.affection_buff_cooldown_seconds);
    REQUIRE(rt.extra_spouse_interactions == cfg2.extra_spouse_interactions);
    REQUIRE(rt.hotkey_summon == cfg2.hotkey_summon);
}

TEST_CASE(is_vanilla_romance_interaction_name_matches_affection_and_rejects_gimmicks) {
    REQUIRE(nax::sj::is_vanilla_romance_interaction_name("Npc_Hug_360"));
    REQUIRE(nax::sj::is_vanilla_romance_interaction_name("LivingTogether_Kiss"));
    REQUIRE(nax::sj::is_vanilla_romance_interaction_name("Spouse_Embrace_360"));
    REQUIRE(nax::sj::is_vanilla_romance_interaction_name("LivingTogether_Pet"));
    REQUIRE(nax::sj::is_vanilla_romance_interaction_name("Spouse_Lift_Up"));
    REQUIRE(nax::sj::is_vanilla_romance_interaction_name("Affection_WatchScenery"));
    REQUIRE(nax::sj::is_vanilla_romance_interaction_name("LivingTogether_SitTogether"));

    REQUIRE(!nax::sj::is_vanilla_romance_interaction_name(""));
    REQUIRE(!nax::sj::is_vanilla_romance_interaction_name("Pet_Dog_01"));
    REQUIRE(!nax::sj::is_vanilla_romance_interaction_name("Lift_Box_Gimmick"));
    REQUIRE(!nax::sj::is_vanilla_romance_interaction_name("Npc_Shop_360"));
    REQUIRE(!nax::sj::is_vanilla_romance_interaction_name("Affinity_Start_Success"));
    REQUIRE(!nax::sj::is_vanilla_romance_interaction_name("LivingTogether_Divorce"));
    REQUIRE(!nax::sj::is_vanilla_romance_interaction_name("Quest_Hug_Cutscene"));
    REQUIRE(!nax::sj::is_vanilla_romance_interaction_name("Debug_Kiss_Test"));
    REQUIRE(!nax::sj::is_vanilla_romance_interaction_name("Huge_Boulder_Push"));
    REQUIRE(!nax::sj::is_vanilla_romance_interaction_name("Thug_Shrug_Talk"));
    REQUIRE(!nax::sj::is_vanilla_romance_interaction_name("Affection_Cancel"));
    REQUIRE(!nax::sj::is_vanilla_romance_interaction_name("Affection_Decrease"));
    REQUIRE(!nax::sj::is_vanilla_romance_interaction_name("Child_Caress"));
    REQUIRE(nax::sj::is_vanilla_romance_interaction_name("LivingTogether_Location_Hug"));

    // Negative and leading-zero values must not wrap around or parse as octal.
    const auto bad_nums = nax::sj::parse_config_text(
        "[Romance]\n"
        "AffectionBuffSkillKey=-1\n"
        "AffectionBuffCooldownSeconds=010\n");
    REQUIRE(bad_nums.affection_buff_skill_key == 10030u);
    REQUIRE(bad_nums.affection_buff_cooldown_seconds == 10u);
}

TEST_CASE(extra_interactions_csv_and_merge_keys_dedup_and_bound) {
    const auto tokens = nax::sj::parse_extra_interactions_csv(" Npc_Kiss_360 , , 1000412 ,Spouse_Hug ");
    REQUIRE(tokens.size() == 3u);
    REQUIRE(tokens[0] == "Npc_Kiss_360");
    REQUIRE(tokens[1] == "1000412");
    REQUIRE(tokens[2] == "Spouse_Hug");

    REQUIRE(nax::sj::matches_extra_interaction_token("npc_kiss_360", 999u, "Npc_Kiss_360"));
    REQUIRE(nax::sj::matches_extra_interaction_token("1000412", 1000412u, "Anything"));
    REQUIRE(!nax::sj::matches_extra_interaction_token("1000412", 1000413u, "Other"));

    const uint16_t existing[] = {10, 20, 30};
    const uint16_t desired[] = {20, 40, 40, 50};
    std::vector<uint16_t> merged;
    REQUIRE(nax::sj::merge_interaction_keys(existing, 3, desired, 4, merged));
    REQUIRE(merged.size() == 5u);
    REQUIRE(merged[0] == 10u && merged[1] == 20u && merged[2] == 30u && merged[3] == 40u && merged[4] == 50u);

    // No new keys -> returns false.
    const uint16_t dup_only[] = {10, 30};
    REQUIRE(!nax::sj::merge_interaction_keys(existing, 3, dup_only, 2, merged));
}

TEST_CASE(npc_pronoun_rewriter_handles_male_female_preserves_length_and_skips_plural_combat) {
    std::string m, f;
    REQUIRE(nax::sj::try_build_gendered_prompt_variants("Get to know them", m, f));
    REQUIRE(m == "Get to know him");
    REQUIRE(f == "Get to know her");
    REQUIRE(m.size() <= std::string("Get to know them").size());
    REQUIRE(f.size() <= std::string("Get to know them").size());

    REQUIRE(nax::sj::try_build_gendered_prompt_variants("Ask about their past", m, f));
    REQUIRE(m == "Ask about his past");
    REQUIRE(f == "Ask about her past");

    REQUIRE(nax::sj::try_build_gendered_prompt_variants("Spend time with them", m, f));
    REQUIRE(m == "Spend time with him");
    REQUIRE(f == "Spend time with her");

    // Plural/combat/quest/dialogue strings must NEVER be rewritten.
    REQUIRE(!nax::sj::try_build_gendered_prompt_variants("Defeat them all", m, f));
    REQUIRE(!nax::sj::try_build_gendered_prompt_variants("Gather them before sunset", m, f));
    REQUIRE(!nax::sj::try_build_gendered_prompt_variants("Guard the countess! Hold them back!", m, f));
    REQUIRE(!nax::sj::try_build_gendered_prompt_variants("Give them a real hit!", m, f));
    REQUIRE(!nax::sj::try_build_gendered_prompt_variants("Hold them.", m, f));
    REQUIRE(!nax::sj::try_build_gendered_prompt_variants("Workshop", m, f));

    // Config round-trip for FixNpcPronouns, EnableCompanionOrders, AutoFollowOnSummon, and ToggleSpouseFollow.
    auto cfg = nax::sj::default_config();
    REQUIRE(cfg.fix_npc_pronouns);
    REQUIRE(cfg.enable_companion_orders);
    REQUIRE(cfg.auto_follow_on_summon);
    REQUIRE(cfg.hotkey_toggle_follow == 0u);
    cfg.fix_npc_pronouns = false;
    cfg.enable_companion_orders = false;
    cfg.auto_follow_on_summon = false;
    cfg.hotkey_toggle_follow = nax::sj::parse_hotkey_value("Alt+J", 0);
    const auto rt = nax::sj::parse_config_text(nax::sj::serialize_config(cfg));
    REQUIRE(!rt.fix_npc_pronouns);
    REQUIRE(!rt.enable_companion_orders);
    REQUIRE(!rt.auto_follow_on_summon);
    REQUIRE(rt.hotkey_toggle_follow == cfg.hotkey_toggle_follow);

    // Duplicate ToggleSpouseFollow colliding with SummonSpouse is cleared.
    auto dup = nax::sj::default_config();
    dup.hotkey_summon = nax::sj::parse_hotkey_value("Alt+H", 0);
    dup.hotkey_toggle_follow = dup.hotkey_summon;
    const auto clamped = nax::sj::clamp_config(dup);
    REQUIRE(clamped.hotkey_summon == dup.hotkey_summon);
    REQUIRE(clamped.hotkey_toggle_follow == 0u);
}

TEST_CASE(banter_config_roundtrip_clamping_and_hotkey_dedup) {
    const std::string raw =
        "[Banter]\n"
        "EnableBanter=1\n"
        "EnableNativeVoiceBarks=0\n"
        "EnableCustomBanter=1\n"
        "BanterCooldownSeconds=1\n"
        "IdleBanterIntervalSeconds=5\n"
        "BanterSubtitleDurationSeconds=99\n"
        "BanterSubtitleOpacity=10\n"
        "BanterSubtitleBottomOffsetPx=900\n"
        "[Hotkeys]\n"
        "SummonSpouse=Alt+H\n"
        "TriggerSpouseBanter=Alt+H\n";
    const auto cfg = nax::sj::parse_config_text(raw);
    REQUIRE(cfg.enable_banter);
    REQUIRE(!cfg.enable_native_voice_barks);
    REQUIRE(cfg.enable_custom_banter);
    REQUIRE(cfg.banter_cooldown_seconds == 3u);
    REQUIRE(cfg.idle_banter_interval_seconds == 15u);
    REQUIRE(cfg.banter_subtitle_duration_seconds == 15u);
    REQUIRE(cfg.banter_subtitle_opacity == 80u);
    REQUIRE(cfg.banter_subtitle_bottom_offset_px == 400u);
    REQUIRE(cfg.hotkey_banter == 0u); // duplicate with SummonSpouse rejected

    auto cfg2 = cfg;
    cfg2.hotkey_banter = nax::sj::parse_hotkey_value("Alt+B", 0);
    const auto rt = nax::sj::parse_config_text(nax::sj::serialize_config(cfg2));
    REQUIRE(rt.enable_banter == cfg2.enable_banter);
    REQUIRE(rt.enable_native_voice_barks == cfg2.enable_native_voice_barks);
    REQUIRE(rt.enable_custom_banter == cfg2.enable_custom_banter);
    REQUIRE(rt.banter_cooldown_seconds == cfg2.banter_cooldown_seconds);
    REQUIRE(rt.idle_banter_interval_seconds == cfg2.idle_banter_interval_seconds);
    REQUIRE(rt.banter_subtitle_duration_seconds == cfg2.banter_subtitle_duration_seconds);
    REQUIRE(rt.banter_subtitle_opacity == cfg2.banter_subtitle_opacity);
    REQUIRE(rt.banter_subtitle_bottom_offset_px == cfg2.banter_subtitle_bottom_offset_px);
    REQUIRE(rt.hotkey_banter == cfg2.hotkey_banter);
}

TEST_CASE(banter_pack_default_parsing_and_priority_lookup) {
    const auto def_pack = nax::sj::build_default_banter_pack();
    REQUIRE(def_pack.sections.count("default") == 1u);
    REQUIRE(def_pack.sections.count("witch") == 1u);

    const std::string custom =
        "[Default]\n"
        "Greeting=Default line A | Default line B\n"
        "[Witch]\n"
        "Greeting=Witch line\n"
        "[Character_Klara]\n"
        "Greeting=Named line\n"
        "[CharIdx_42]\n"
        "Greeting=Exact index line\n";
    nax::sj::BanterScheduler sched;
    sched.set_pack(nax::sj::parse_banter_ini(custom));

    // CharIdx overrides Character, Witch, and Default.
    const auto s1 = sched.pick_line(nax::sj::BanterEvent::Greeting, 42, "Klara", true, false, 0);
    REQUIRE(s1.valid && s1.text == "Exact index line");

    // Character_<Name> overrides Witch and Default.
    const auto s2 = sched.pick_line(nax::sj::BanterEvent::Greeting, 99, "Klara", true, false, 0);
    REQUIRE(s2.valid && s2.text == "Named line");

    // Witch overrides Default when is_witch_spouse == true.
    const auto s3 = sched.pick_line(nax::sj::BanterEvent::Greeting, 99, "Other", true, false, 0);
    REQUIRE(s3.valid && s3.text == "Witch line");

    // Default fallback when non-witch and no specific section.
    const auto s4 = sched.pick_line(nax::sj::BanterEvent::Greeting, 99, "Other", false, false, 0);
    REQUIRE(s4.valid && (s4.text == "Default line A" || s4.text == "Default line B"));
}

TEST_CASE(banter_scheduler_non_repeating_cooldowns_and_duration_scaling) {
    const std::string custom =
        "[Default]\n"
        "IdleFollow=Line one | Line two\n"
        "AffectionHug=Hug one | Hug two\n";
    nax::sj::BanterScheduler sched;
    sched.set_pack(nax::sj::parse_banter_ini(custom));

    // Non-repeating with identical seed on a 2-line pool alternates cleanly.
    const auto a = sched.pick_line(nax::sj::BanterEvent::IdleFollow, 1, "", false, true, 0);
    const auto b = sched.pick_line(nax::sj::BanterEvent::IdleFollow, 1, "", false, true, 0);
    REQUIRE(a.valid && b.valid && a.text != b.text);

    // Cooldown gating: ambient IdleFollow respects full cooldown (25s), interactive AffectionHug caps at 4s.
    REQUIRE(sched.can_trigger(nax::sj::BanterEvent::IdleFollow, 10000, 25));
    sched.mark_triggered(nax::sj::BanterEvent::IdleFollow, 10000);
    REQUIRE(!sched.can_trigger(nax::sj::BanterEvent::IdleFollow, 20000, 25));
    REQUIRE(sched.can_trigger(nax::sj::BanterEvent::IdleFollow, 35000, 25));
    REQUIRE(!sched.can_trigger(nax::sj::BanterEvent::AffectionHug, 12000, 25));
    REQUIRE(sched.can_trigger(nax::sj::BanterEvent::AffectionHug, 14000, 25));

    // Idle interval gating.
    REQUIRE(!sched.is_idle_due(50000, 90));
    REQUIRE(sched.is_idle_due(100000, 90));

    // Duration scaling clamps cleanly and increases for longer lines.
    const uint32_t short_ms = nax::sj::BanterScheduler::compute_display_duration_ms("Short line.", 6);
    const uint32_t long_ms = nax::sj::BanterScheduler::compute_display_duration_ms(
        "This is a much longer situational line that should stay on screen slightly longer so the player can read it comfortably.", 6);
    REQUIRE(short_ms == 6000u);
    REQUIRE(long_ms > short_ms && long_ms <= 15000u);
}

TEST_CASE(banter_native_dialog_type_name_classification) {
    REQUIRE(nax::sj::classify_native_dialog_type_name("AIDialog_Greeting_Near") == nax::sj::BanterEvent::Greeting);
    REQUIRE(nax::sj::classify_native_dialog_type_name("Spouse_Hug_Voice") == nax::sj::BanterEvent::AffectionHug);
    REQUIRE(nax::sj::classify_native_dialog_type_name("Marriage_Kiss_Reaction") == nax::sj::BanterEvent::AffectionKiss);
    REQUIRE(nax::sj::classify_native_dialog_type_name("Party_Follow_Ack") == nax::sj::BanterEvent::FollowStart);
    REQUIRE(nax::sj::classify_native_dialog_type_name("Npc_Idle_Home") == nax::sj::BanterEvent::IdleHome);
    REQUIRE(nax::sj::classify_native_dialog_type_name("Combat_Alert") == nax::sj::BanterEvent::IdleFollow);
    REQUIRE(nax::sj::classify_native_dialog_type_name("Misc_Unrelated") == nax::sj::BanterEvent::Count);
}

TEST_CASE(combat_and_mount_config_roundtrip_clamping_and_hotkey_dedup) {
    const auto def = nax::sj::default_config();
    REQUIRE(def.enable_spouse_combat);
    REQUIRE(def.spouse_combat_mode == nax::sj::SpouseCombatMode::Fight);
    REQUIRE(def.auto_equip_weapon);
    REQUIRE(def.spouse_weapon_item_key == 0u);
    REQUIRE(def.sync_player_aggro_in_fight_mode);
    REQUIRE(def.enable_ride_together);
    REQUIRE(def.auto_ride_with_player);
    REQUIRE(def.hotkey_toggle_combat_mode == 0u);
    REQUIRE(def.hotkey_equip_weapon == 0u);
    REQUIRE(def.hotkey_toggle_ride == 0u);

    const std::string raw =
        "[Combat]\n"
        "EnableSpouseCombat=1\n"
        "SpouseCombatMode=Passive\n"
        "AutoEquipWeapon=0\n"
        "SpouseWeaponItemKey=54321\n"
        "SyncPlayerAggroInFightMode=0\n"
        "[Mount]\n"
        "EnableRideTogether=0\n"
        "AutoRideWithPlayer=0\n"
        "[Hotkeys]\n"
        "ToggleSpouseFollow=Alt+J\n"
        "ToggleSpouseCombatMode=Alt+K\n"
        "EquipSpouseWeapon=Alt+J\n"
        "ToggleSpouseRide=Alt+M\n";
    const auto cfg = nax::sj::parse_config_text(raw);
    REQUIRE(cfg.enable_spouse_combat);
    REQUIRE(cfg.spouse_combat_mode == nax::sj::SpouseCombatMode::Passive);
    REQUIRE(!cfg.auto_equip_weapon);
    REQUIRE(cfg.spouse_weapon_item_key == 54321u);
    REQUIRE(!cfg.sync_player_aggro_in_fight_mode);
    REQUIRE(!cfg.enable_ride_together);
    REQUIRE(!cfg.auto_ride_with_player);
    REQUIRE(cfg.hotkey_toggle_follow == nax::sj::parse_hotkey_value("Alt+J", 0));
    REQUIRE(cfg.hotkey_toggle_combat_mode == nax::sj::parse_hotkey_value("Alt+K", 0));
    REQUIRE(cfg.hotkey_equip_weapon == 0u); // duplicate with ToggleSpouseFollow rejected
    REQUIRE(cfg.hotkey_toggle_ride == nax::sj::parse_hotkey_value("Alt+M", 0));

    // Round-trip through serialize_config and verify out-of-range item key clamps to 0.
    auto cfg2 = cfg;
    cfg2.hotkey_equip_weapon = nax::sj::parse_hotkey_value("Alt+E", 0);
    const auto rt = nax::sj::parse_config_text(nax::sj::serialize_config(cfg2));
    REQUIRE(rt.spouse_combat_mode == nax::sj::SpouseCombatMode::Passive);
    REQUIRE(rt.spouse_weapon_item_key == 54321u);
    REQUIRE(rt.enable_ride_together == false);
    REQUIRE(rt.auto_ride_with_player == false);
    REQUIRE(rt.hotkey_toggle_combat_mode == cfg2.hotkey_toggle_combat_mode);
    REQUIRE(rt.hotkey_equip_weapon == cfg2.hotkey_equip_weapon);
    REQUIRE(rt.hotkey_toggle_ride == cfg2.hotkey_toggle_ride);

    auto bad = nax::sj::default_config();
    bad.spouse_weapon_item_key = 0xFFFFFFFFu;
    const auto clamped = nax::sj::clamp_config(bad);
    REQUIRE(clamped.spouse_weapon_item_key == 0u);
}

TEST_CASE(wardrobe_classifier_accepts_all_wearable_slots_and_separates_gender) {
    struct Case {
        const char* name;
        nax::sj::WardrobeSlot slot;
        nax::sj::NpcGender gender;
    };
    const Case cases[] = {
        {"cd_phw_00_ub_0002", nax::sj::WardrobeSlot::UpperBody, nax::sj::NpcGender::Female},
        {"cd_phw_00_lb_0005", nax::sj::WardrobeSlot::LowerBody, nax::sj::NpcGender::Female},
        {"cd_phw_00_hand_0002", nax::sj::WardrobeSlot::Gloves, nax::sj::NpcGender::Female},
        {"cd_phw_00_foot_0003", nax::sj::WardrobeSlot::Boots, nax::sj::NpcGender::Female},
        {"cd_nhw_00_hel_0010", nax::sj::WardrobeSlot::Helm, nax::sj::NpcGender::Female},
        {"cd_nhw_00_cloak_0010", nax::sj::WardrobeSlot::Cloak, nax::sj::NpcGender::Female},
        {"cd_phw_00_jacket_0005", nax::sj::WardrobeSlot::Jacket, nax::sj::NpcGender::Female},
        {"cd_nhw_00_vest_belt_0010", nax::sj::WardrobeSlot::Vest, nax::sj::NpcGender::Female},
        {"cd_phw_00_sho_0002", nax::sj::WardrobeSlot::Shoulder, nax::sj::NpcGender::Female},
        {"cd_phw_00_belt_0002", nax::sj::WardrobeSlot::Belt, nax::sj::NpcGender::Female},
        {"cd_nhw_00_mask_0010", nax::sj::WardrobeSlot::Mask, nax::sj::NpcGender::Female},
        {"cd_phw_00_acc_0005", nax::sj::WardrobeSlot::Accessory, nax::sj::NpcGender::Female},
        {"cd_phw_00_earring_0001", nax::sj::WardrobeSlot::Earring, nax::sj::NpcGender::Female},
        {"cd_phw_00_uw_02_0001", nax::sj::WardrobeSlot::Underwear, nax::sj::NpcGender::Female},
        {"pgw_00_hair_acc_00_0001", nax::sj::WardrobeSlot::Hair, nax::sj::NpcGender::Female},
        {"cd_phm_00_ub_0012", nax::sj::WardrobeSlot::UpperBody, nax::sj::NpcGender::Male},
        {"cd_nhm_00_cloak_0003", nax::sj::WardrobeSlot::Cloak, nax::sj::NpcGender::Male},
    };
    for (const auto& c : cases) {
        nax::sj::WardrobeSlot slot = nax::sj::WardrobeSlot::Count;
        nax::sj::NpcGender gender = nax::sj::NpcGender::Unknown;
        REQUIRE(nax::sj::classify_part_prefab_name(c.name, slot, gender));
        REQUIRE(slot == c.slot);
        REQUIRE(gender == c.gender);
        const std::string lbl = nax::sj::format_part_prefab_label(c.name, slot);
        REQUIRE(!lbl.empty());
    }
}

TEST_CASE(wardrobe_classifier_rejects_monsters_children_nude_heads_and_weapons) {
    const char* rejected[] = {
        "",
        "cd_m0001_00_de_phw_lb_21001",
        "phw_00_nude_00_0001",
        "phw_00_nude_40_6001",
        "cd_phw_child_ub_0001",
        "cd_phw_girl_ub_0002",
        "phw_00_head_00_0001",
        "p8_phw_00_head_sub_00_0001",
        "phw_00_tooth_0001",
        "phw_00_fuzz_00_0001",
        "cd_phw_01_gauntlet_0001",
        "cd_phw_02_sword_0001",
        "cd_phw_03_shield_0131",
        "cd_t0253_phw_hand_rope_0001",
        "bad name with spaces",
        "cd_phw_00_ub_0001=evil",
    };
    for (const char* name : rejected) {
        nax::sj::WardrobeSlot slot = nax::sj::WardrobeSlot::Count;
        nax::sj::NpcGender gender = nax::sj::NpcGender::Unknown;
        REQUIRE(!nax::sj::classify_part_prefab_name(name, slot, gender));
    }
}

TEST_CASE(wardrobe_outfits_ini_roundtrip_custom_hidden_vanilla_and_reset) {
    const std::string ini =
        "[Default]\n"
        "Cloak=NONE\n"
        "\n"
        "[CharIdx_412]\n"
        "UpperBody=cd_phw_00_ub_0009\n"
        "LowerBody=cd_phw_00_lb_0005\n"
        "Helm=HIDE\n"
        "Boots=Vanilla\n"
        "Hair=pgw_00_hair_acc_00_0001\n";

    auto store = nax::sj::parse_wardrobe_outfits_text(ini);
    const auto* sp = store.find_for_spouse(412);
    REQUIRE(sp != nullptr);
    REQUIRE(sp->slots[static_cast<size_t>(nax::sj::WardrobeSlot::UpperBody)].mode == nax::sj::WardrobeSlotMode::Custom);
    REQUIRE(sp->slots[static_cast<size_t>(nax::sj::WardrobeSlot::UpperBody)].part_name == "cd_phw_00_ub_0009");
    REQUIRE(sp->slots[static_cast<size_t>(nax::sj::WardrobeSlot::Helm)].mode == nax::sj::WardrobeSlotMode::Hidden);
    REQUIRE(sp->slots[static_cast<size_t>(nax::sj::WardrobeSlot::Boots)].mode == nax::sj::WardrobeSlotMode::Vanilla);
    REQUIRE(sp->slots[static_cast<size_t>(nax::sj::WardrobeSlot::Hair)].part_name == "pgw_00_hair_acc_00_0001");

    // Unlisted spouse falls back to [Default].
    const auto* fallback = store.find_for_spouse(999);
    REQUIRE(fallback != nullptr);
    REQUIRE(fallback->slots[static_cast<size_t>(nax::sj::WardrobeSlot::Cloak)].mode == nax::sj::WardrobeSlotMode::Hidden);

    // Serialize and re-parse cleanly.
    const auto rt = nax::sj::parse_wardrobe_outfits_text(nax::sj::serialize_wardrobe_outfits(store));
    const auto* sp_rt = rt.find_for_spouse(412);
    REQUIRE(sp_rt != nullptr);
    REQUIRE(sp_rt->slots[static_cast<size_t>(nax::sj::WardrobeSlot::UpperBody)].part_name == "cd_phw_00_ub_0009");
    REQUIRE(sp_rt->slots[static_cast<size_t>(nax::sj::WardrobeSlot::Helm)].mode == nax::sj::WardrobeSlotMode::Hidden);

    // Resetting spouse when [Default] has overrides keeps an explicit all-Vanilla entry so [Default] does not resurrect.
    store.reset_spouse(412);
    const auto* after_reset = store.find_for_spouse(412);
    REQUIRE(after_reset != nullptr);
    REQUIRE(!after_reset->has_any_override());
    const auto reset_rt = nax::sj::parse_wardrobe_outfits_text(nax::sj::serialize_wardrobe_outfits(store));
    const auto* reset_sp = reset_rt.find_for_spouse(412);
    REQUIRE(reset_sp != nullptr);
    REQUIRE(reset_sp->slots[static_cast<size_t>(nax::sj::WardrobeSlot::Cloak)].mode == nax::sj::WardrobeSlotMode::Vanilla);

    // Editing one slot on a spouse who inherited [Default] preserves the inherited [Default] slots.
    store.set_slot_choice(777, nax::sj::WardrobeSlot::LowerBody,
        nax::sj::WardrobeSlotChoice{nax::sj::WardrobeSlotMode::Custom, "cd_phw_00_lb_0005"});
    const auto* sp777 = store.find_for_spouse(777);
    REQUIRE(sp777 != nullptr);
    REQUIRE(sp777->slots[static_cast<size_t>(nax::sj::WardrobeSlot::Cloak)].mode == nax::sj::WardrobeSlotMode::Hidden);
    REQUIRE(sp777->slots[static_cast<size_t>(nax::sj::WardrobeSlot::LowerBody)].part_name == "cd_phw_00_lb_0005");
}

TEST_CASE(wardrobe_config_section_and_hotkey_dedup_roundtrip) {
    const auto def = nax::sj::default_config();
    REQUIRE(def.enable_spouse_wardrobe);
    REQUIRE(def.auto_apply_saved_outfit);
    REQUIRE(def.hotkey_wardrobe == 0u);

    const std::string ini =
        "[Wardrobe]\n"
        "EnableSpouseWardrobe=0\n"
        "AutoApplySavedOutfit=0\n"
        "[Hotkeys]\n"
        "ToggleSpouseRide=Alt+M\n"
        "ToggleSpouseWardrobe=Alt+M\n";
    const auto cfg = nax::sj::parse_config_text(ini);
    REQUIRE(!cfg.enable_spouse_wardrobe);
    REQUIRE(!cfg.auto_apply_saved_outfit);
    REQUIRE(cfg.hotkey_toggle_ride == nax::sj::parse_hotkey_value("Alt+M", 0));
    REQUIRE(cfg.hotkey_wardrobe == 0u); // duplicate with ToggleSpouseRide rejected

    auto cfg2 = cfg;
    cfg2.enable_spouse_wardrobe = true;
    cfg2.hotkey_wardrobe = nax::sj::parse_hotkey_value("Alt+W", 0);
    const auto rt = nax::sj::parse_config_text(nax::sj::serialize_config(cfg2));
    REQUIRE(rt.enable_spouse_wardrobe);
    REQUIRE(!rt.auto_apply_saved_outfit);
    REQUIRE(rt.hotkey_wardrobe == cfg2.hotkey_wardrobe);
}

TEST_CASE(hub_menu_hotkey_defaults_to_ctrl_f2_clamps_invalid_and_wins_dedup) {
    const uint32_t ctrl_f2 = nax::sj::parse_hotkey_value("Ctrl+F2", 0);
    REQUIRE(ctrl_f2 == (static_cast<uint32_t>(VK_F2) | 0x00010000u));

    // ToggleMenu=None or unsafe key must fall back to Ctrl+F2 so the Hub always remains reachable.
    const auto none_cfg = nax::sj::parse_config_text("[Hotkeys]\nToggleMenu=None\n");
    REQUIRE(none_cfg.hotkey_menu == ctrl_f2);

    const auto unsafe_cfg = nax::sj::parse_config_text("[Hotkeys]\nToggleMenu=ESC\n");
    REQUIRE(unsafe_cfg.hotkey_menu == ctrl_f2);

    // ToggleMenu wins deduplication if an optional hotkey tries to reuse the same chord.
    const auto dup_cfg = nax::sj::parse_config_text(
        "[Hotkeys]\n"
        "ToggleMenu=Ctrl+F2\n"
        "ToggleSpouseWardrobe=Ctrl+F2\n"
        "SummonSpouse=Ctrl+F2\n");
    REQUIRE(dup_cfg.hotkey_menu == ctrl_f2);
    REQUIRE(dup_cfg.hotkey_wardrobe == 0u);
    REQUIRE(dup_cfg.hotkey_summon == 0u);

    // Custom valid ToggleMenu chord round-trips cleanly through serialize_config and parse_config_text.
    auto custom = nax::sj::default_config();
    custom.hotkey_menu = nax::sj::parse_hotkey_value("Alt+F8", 0);
    const auto serialized = nax::sj::serialize_config(custom);
    REQUIRE(serialized.find("ToggleMenu=Alt+F8") != std::string::npos);
    const auto rt = nax::sj::parse_config_text(serialized);
    REQUIRE(rt.hotkey_menu == custom.hotkey_menu);
}

TEST_CASE(hub_delta_commands_toggle_step_and_hotkey_assign_preserve_concurrent_state) {
    auto cfg = nax::sj::default_config();
    // Incremental toggles flip only their own target field without clobbering sibling fields.
    REQUIRE(nax::sj::apply_hub_toggle_field(cfg, 1)); // preserve_witches -> false
    REQUIRE(!cfg.preserve_witches);
    REQUIRE(cfg.enabled);
    REQUIRE(nax::sj::apply_hub_toggle_field(cfg, 17)); // enable_spouse_wardrobe -> false
    REQUIRE(!cfg.enable_spouse_wardrobe);
    REQUIRE(!cfg.preserve_witches);
    REQUIRE(!nax::sj::apply_hub_toggle_field(cfg, 99));

    // Incremental steppers clamp cleanly within bounds.
    const uint32_t orig_banter_cd = cfg.banter_cooldown_seconds;
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 0, +1));
    REQUIRE(cfg.banter_cooldown_seconds == orig_banter_cd + 5u);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 0, -1));
    REQUIRE(cfg.banter_cooldown_seconds == orig_banter_cd);
    REQUIRE(!nax::sj::apply_hub_step_field(cfg, 0, 0));
    REQUIRE(!nax::sj::apply_hub_step_field(cfg, 9, +1));

    // Optional slot cannot steal ToggleMenu's active chord (default Ctrl+F2 or custom Alt+F8).
    const uint32_t ctrl_f2 = nax::sj::parse_hotkey_value("Ctrl+F2", 0);
    const uint32_t alt_f8 = nax::sj::parse_hotkey_value("Alt+F8", 0);
    const uint32_t ctrl_del = nax::sj::parse_hotkey_value("Ctrl+Delete", 0);
    REQUIRE(ctrl_del != 0u);
    REQUIRE(!nax::sj::assign_hub_hotkey_slot(cfg, 2, ctrl_f2));
    REQUIRE(cfg.hotkey_menu == ctrl_f2);
    REQUIRE(cfg.hotkey_summon == 0u);

    // Customizing ToggleMenu to Alt+F8 frees Ctrl+F2 for an optional slot; attempting to steal Alt+F8
    // into a third slot must fail without resetting ToggleMenu or wiping the slot holding Ctrl+F2.
    REQUIRE(nax::sj::assign_hub_hotkey_slot(cfg, 0, alt_f8));
    REQUIRE(cfg.hotkey_menu == alt_f8);
    REQUIRE(nax::sj::assign_hub_hotkey_slot(cfg, 1, ctrl_f2));
    REQUIRE(cfg.hotkey_wardrobe == ctrl_f2);
    REQUIRE(!nax::sj::assign_hub_hotkey_slot(cfg, 2, alt_f8));
    REQUIRE(cfg.hotkey_menu == alt_f8);
    REQUIRE(cfg.hotkey_wardrobe == ctrl_f2);
    REQUIRE(cfg.hotkey_summon == 0u);

    // Modifier+Delete chords bind cleanly, and clearing ToggleMenu restores Ctrl+F2 safely.
    REQUIRE(nax::sj::assign_hub_hotkey_slot(cfg, 2, ctrl_del));
    REQUIRE(cfg.hotkey_summon == ctrl_del);
    REQUIRE(nax::sj::assign_hub_hotkey_slot(cfg, 0, 0u));
    REQUIRE(cfg.hotkey_menu == ctrl_f2);
    REQUIRE(cfg.hotkey_wardrobe == 0u); // deduped against restored Ctrl+F2
    REQUIRE(cfg.hotkey_summon == ctrl_del); // unrelated binding untouched
}

TEST_CASE(wardrobe_label_formatting_and_natural_sort_produce_clean_names) {
    REQUIRE(nax::sj::format_part_prefab_label("cd_nhw_de_ub_0001", nax::sj::WardrobeSlot::UpperBody) ==
        "Demeniss Outfit #1");
    REQUIRE(nax::sj::format_part_prefab_label("cd_nhw_so_cloak_0004", nax::sj::WardrobeSlot::Cloak) ==
        "Southern Cloak #4");
    REQUIRE(nax::sj::format_part_prefab_label("cd_phw_00_hair_00_0008_01", nax::sj::WardrobeSlot::Hair) ==
        "Heroine Hairstyle #8 (Style 1)");
    REQUIRE(nax::sj::format_part_prefab_label("cd_nhw_00_foot_0012", nax::sj::WardrobeSlot::Boots) ==
        "Classic Boots #12");
    REQUIRE(nax::sj::format_part_prefab_label("cd_nhw_de_ub_0001_black", nax::sj::WardrobeSlot::UpperBody) ==
        "Demeniss Outfit #1 (Black)");
    REQUIRE(nax::sj::format_part_prefab_label("cd_phw_00_hair_00_0008_01_a", nax::sj::WardrobeSlot::Hair) ==
        "Heroine Hairstyle #8 (Style 1, A)");
    REQUIRE(nax::sj::format_part_prefab_label("cd_phw_01_hand_0001", nax::sj::WardrobeSlot::Gloves) ==
        "Heroine Gloves #1 (Set 1)");
    REQUIRE(nax::sj::format_part_prefab_label("cd_phw_02_hand_0001", nax::sj::WardrobeSlot::Gloves) ==
        "Heroine Gloves #1 (Set 2)");

    REQUIRE(nax::sj::natural_less_part_label("Demeniss Outfit #2", "Demeniss Outfit #10"));
    REQUIRE(nax::sj::natural_less_part_label("Demeniss Outfit #3", "Demeniss Outfit #26"));
    REQUIRE(!nax::sj::natural_less_part_label("Demeniss Outfit #26", "Demeniss Outfit #3"));
    // Verify strict weak ordering even with leading zeros of different byte lengths.
    REQUIRE(nax::sj::natural_less_part_label("A 0001", "A 0001 a"));
    REQUIRE(nax::sj::natural_less_part_label("A 0001 a", "A 1 b"));
    REQUIRE(nax::sj::natural_less_part_label("A 0001", "A 1 b"));
    REQUIRE(!nax::sj::natural_less_part_label("A 1 b", "A 0001"));
}

TEST_CASE(dds_dxt1_and_dxt5_icon_decoder_and_premul_downsample) {
    auto write_u32 = [](std::vector<uint8_t>& buf, size_t off, uint32_t v) {
        buf[off + 0] = static_cast<uint8_t>(v & 0xFFu);
        buf[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        buf[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        buf[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    };

    // Valid 4x4 DXT5 DDS: pure red (RGB565 0xF800) with alpha 0x80 across all 16 pixels.
    std::vector<uint8_t> dds(128 + 16, 0u);
    std::memcpy(dds.data(), "DDS ", 4);
    write_u32(dds, 4, 124u);
    write_u32(dds, 12, 4u);
    write_u32(dds, 16, 4u);
    std::memcpy(dds.data() + 84, "DXT5", 4);
    dds[128 + 0] = 0x80u; // a0
    dds[128 + 1] = 0x40u; // a1 (indices all 0 -> a0 = 0x80)
    dds[128 + 8] = 0x00u; // c0 low
    dds[128 + 9] = 0xF8u; // c0 high (pure red)
    dds[128 + 10] = 0x00u;
    dds[128 + 11] = 0x00u;

    int w = 0, h = 0;
    std::vector<uint8_t> bgra;
    REQUIRE(nax::sj::decode_dds_dxt_to_bgra(dds.data(), dds.size(), w, h, bgra));
    REQUIRE(w == 4 && h == 4 && bgra.size() == 64u);
    REQUIRE(bgra[0] == 0u && bgra[1] == 0u && bgra[2] == 255u && bgra[3] == 0x80u);

    std::vector<uint8_t> small;
    REQUIRE(nax::sj::downsample_bgra_premul(bgra.data(), w, h, 2, small));
    REQUIRE(small.size() == 16u);
    REQUIRE(small[3] == 0x80u);
    REQUIRE(small[2] == 0x80u); // premultiplied red: 255 * 128 / 255 == 128

    // Truncated or invalid magic must fail cleanly.
    dds[0] = 'X';
    REQUIRE(!nax::sj::decode_dds_dxt_to_bgra(dds.data(), dds.size(), w, h, bgra));
    REQUIRE(!nax::sj::decode_dds_dxt_to_bgra(dds.data(), 16u, w, h, bgra));
}

TEST_CASE(witch_school_classification_and_combat_skill_scoring_excludes_unsafe_skills) {
    REQUIRE(nax::sj::classify_witch_school("NHW_Unique_power_Witch_Store", "Store_Crim_Witch") == nax::sj::WitchSchool::Power);
    REQUIRE(nax::sj::classify_witch_school("NHW_Unique_Wisdom_Witch_Store", "Store_Her_Witch") == nax::sj::WitchSchool::Wisdom);
    REQUIRE(nax::sj::classify_witch_school("NHW_Unique_Goodness_Witch_Store", "Store_Pai_Witch") == nax::sj::WitchSchool::Goodness);
    REQUIRE(nax::sj::classify_witch_school("NHW_Unique_Modesty_Witch_Store", "Store_Dem_Witch") == nax::sj::WitchSchool::Modesty);
    REQUIRE(nax::sj::classify_witch_school("NHW_Blacksmith_01", "Store_Blacksmith_01") == nax::sj::WitchSchool::None);

    // Unsafe / instant-death / immune / passive / non-combat skills must be strictly rejected.
    REQUIRE(!nax::sj::is_safe_witch_combat_skill_name("InstantDeath_Ice"));
    REQUIRE(!nax::sj::is_safe_witch_combat_skill_name("ABYSSIMMUNE"));
    REQUIRE(!nax::sj::is_safe_witch_combat_skill_name("Decrease_MpFireStat"));
    REQUIRE(!nax::sj::is_safe_witch_combat_skill_name("Debug_FirePillar"));
    REQUIRE(!nax::sj::is_safe_witch_combat_skill_name("Skill_Check_AbyssFalling"));
    REQUIRE(!nax::sj::is_safe_witch_combat_skill_name("Skill_Kliff_MpWind"));
    REQUIRE(!nax::sj::is_safe_witch_combat_skill_name("Active_RecoveryHp_Ship"));
    REQUIRE(nax::sj::is_safe_witch_combat_skill_name("Skill_FirePillar"));

    // Elemental school preference scoring.
    REQUIRE(nax::sj::score_witch_offense_skill(nax::sj::WitchSchool::Power, "FirePillar") >
            nax::sj::score_witch_offense_skill(nax::sj::WitchSchool::Power, "FireArrow"));
    REQUIRE(nax::sj::score_witch_offense_skill(nax::sj::WitchSchool::Wisdom, "IceTornado") >
            nax::sj::score_witch_offense_skill(nax::sj::WitchSchool::Wisdom, "Lightning"));
    REQUIRE(nax::sj::score_witch_offense_skill(nax::sj::WitchSchool::Goodness, "WindGust") > 0);
    REQUIRE(nax::sj::score_witch_offense_skill(nax::sj::WitchSchool::Modesty, "AbyssBolt") > 0);
    REQUIRE(nax::sj::score_witch_offense_skill(nax::sj::WitchSchool::Power, "InstantDeath_Fire") == 0);
    REQUIRE(nax::sj::score_witch_blessing_skill(nax::sj::WitchSchool::Wisdom, "IceShield") > 0);
    REQUIRE(nax::sj::score_witch_blessing_skill(nax::sj::WitchSchool::Goodness, "Skill_HpRecovery") > 0);
}

TEST_CASE(witch_magic_config_roundtrip_clamping_and_hub_delta_controls) {
    const std::string ini =
        "[Combat]\n"
        "EnableWitchCombatMagic=0\n"
        "WitchMagicBlessingPlayer=0\n"
        "WitchMagicCooldownSeconds=1\n"
        "WitchPowerSpellKey=12345\n"
        "WitchWisdomSpellKey=23456\n"
        "WitchGoodnessSpellKey=34567\n"
        "WitchModestySpellKey=45678\n";
    auto cfg = nax::sj::parse_config_text(ini);
    REQUIRE(!cfg.enable_witch_combat_magic);
    REQUIRE(!cfg.witch_magic_blessing_player);
    REQUIRE(cfg.witch_magic_cooldown_seconds == 3u); // clamped up from 1
    REQUIRE(cfg.witch_power_spell_key == 12345u);
    REQUIRE(cfg.witch_wisdom_spell_key == 23456u);
    REQUIRE(cfg.witch_goodness_spell_key == 34567u);
    REQUIRE(cfg.witch_modesty_spell_key == 45678u);

    REQUIRE(nax::sj::apply_hub_toggle_field(cfg, 20));
    REQUIRE(cfg.enable_witch_combat_magic);
    REQUIRE(nax::sj::apply_hub_toggle_field(cfg, 21));
    REQUIRE(cfg.witch_magic_blessing_player);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 3, +1));
    REQUIRE(cfg.witch_magic_cooldown_seconds == 5u);

    const auto rt = nax::sj::parse_config_text(nax::sj::serialize_config(cfg));
    REQUIRE(rt.enable_witch_combat_magic == cfg.enable_witch_combat_magic);
    REQUIRE(rt.witch_magic_blessing_player == cfg.witch_magic_blessing_player);
    REQUIRE(rt.witch_magic_cooldown_seconds == cfg.witch_magic_cooldown_seconds);
    REQUIRE(rt.witch_power_spell_key == cfg.witch_power_spell_key);
    REQUIRE(rt.witch_wisdom_spell_key == cfg.witch_wisdom_spell_key);
    REQUIRE(rt.witch_goodness_spell_key == cfg.witch_goodness_spell_key);
    REQUIRE(rt.witch_modesty_spell_key == cfg.witch_modesty_spell_key);
}

TEST_CASE(open_spouse_shop_hotkey_parses_serializes_and_assigns_in_hub_slot) {
    auto def = nax::sj::default_config();
    REQUIRE(def.hotkey_open_shop == 0u);
    REQUIRE(nax::sj::kHubHotkeySlotCount == 12);

    const auto parsed = nax::sj::parse_config_text("[Hotkeys]\nOpenSpouseShop=Alt+B\n");
    const uint32_t alt_b = nax::sj::parse_hotkey_value("Alt+B", 0);
    REQUIRE(alt_b != 0u);
    REQUIRE(parsed.hotkey_open_shop == alt_b);

    const std::string text = nax::sj::serialize_config(parsed);
    REQUIRE(text.find("OpenSpouseShop=Alt+B") != std::string::npos);

    auto cfg = nax::sj::default_config();
    REQUIRE(nax::sj::assign_hub_hotkey_slot(cfg, 4, alt_b));
    REQUIRE(cfg.hotkey_open_shop == alt_b);
    REQUIRE(nax::sj::assign_hub_hotkey_slot(cfg, 4, 0u));
    REQUIRE(cfg.hotkey_open_shop == 0u);
}

TEST_CASE(wardrobe_icon_resolver_matches_cd_prefix_index_variant_and_mannequin_keys) {
    nax::sj::WardrobeIconArchive arch;
    const nax::sj::PamtIconEntry dummy{0u, 128u, 0u};
    arch.index_icon_entry("itemicon_abyssreward_geass_helm", dummy);
    arch.index_icon_entry("itemicon_prefab_cd_phw_00_hel_0005", dummy);
    arch.index_icon_entry("itemicon_prefab_cd_phw_00_hel_0029_index05", dummy);
    arch.index_icon_entry("itemicon_prefab_cd_m0001_00_de_phw_ub_21001", dummy);
    arch.index_icon_entry("cd_itemicon_barbershop_cd_phw_00_hair_00_0504", dummy);
    arch.index_icon_entry("itemicon_prefab_cd_phw_00_cloak_00_0145_s", dummy);
    arch.index_icon_entry("cd_itemicon_barbershop_cd_phw_00_head_makeup_cheek_0001", dummy);
    arch.index_icon_entry("itemicon_prefab_cd_phm_00_hel_0099", dummy);

    std::string key;
    bool exact = false;

    // PartPrefab missing cd_ prefix still matches itemicon_prefab_cd_* exactly.
    REQUIRE(arch.resolve_icon_for_part("phw_00_hel_0005", nax::sj::WardrobeSlot::Helm, key, exact));
    REQUIRE(exact && key == "itemicon_prefab_cd_phw_00_hel_0005");

    // Indexed variant icon (_index05) matches base PartPrefab.
    REQUIRE(arch.resolve_icon_for_part("phw_00_hel_0029", nax::sj::WardrobeSlot::Helm, key, exact));
    REQUIRE(exact && key == "itemicon_prefab_cd_phw_00_hel_0029_index05");

    // Mannequin upper-body icon (cd_m0001_00_de_phw_ub_21001) matches wearable phw upper-body PartPrefab.
    REQUIRE(arch.resolve_icon_for_part("cd_phw_00_ub_21001", nax::sj::WardrobeSlot::UpperBody, key, exact));
    REQUIRE(exact && key == "itemicon_prefab_cd_m0001_00_de_phw_ub_21001");

    // Barbershop hair icon without trailing _01 variant matches phw_00_hair_00_0504_01.
    REQUIRE(arch.resolve_icon_for_part("phw_00_hair_00_0504_01", nax::sj::WardrobeSlot::Hair, key, exact));
    REQUIRE(exact && key == "cd_itemicon_barbershop_cd_phw_00_hair_00_0504");

    // Single-letter variant cloak icon (_s) matches base cloak PartPrefab.
    REQUIRE(arch.resolve_icon_for_part("phw_00_cloak_00_0145", nax::sj::WardrobeSlot::Cloak, key, exact));
    REQUIRE(exact && key == "itemicon_prefab_cd_phw_00_cloak_00_0145_s");

    // Strict same-rig isolation: female phw helmet #99 must never match male phm helmet #99, and falls back to category icon.
    REQUIRE(arch.resolve_icon_for_part("phw_00_hel_0099", nax::sj::WardrobeSlot::Helm, key, exact));
    REQUIRE(!exact && key == "itemicon_abyssreward_geass_helm");

    // Makeup icon must never match a helmet ID.
    REQUIRE(arch.resolve_icon_for_part("phw_00_hel_0001", nax::sj::WardrobeSlot::Helm, key, exact));
    REQUIRE(!exact && key == "itemicon_abyssreward_geass_helm");

    // Direct ItemInfo icon stems resolve case-insensitively via has_icon_key and reject unknown stems.
    REQUIRE(arch.has_icon_key("itemicon_abyssreward_geass_helm"));
    REQUIRE(arch.has_icon_key("ItemIcon_AbyssReward_Geass_Helm"));
    REQUIRE(!arch.has_icon_key("itemicon_nonexistent_helmet_9999"));
    REQUIRE(!arch.has_icon_key(""));
}

TEST_CASE(lip_kiss_phase_weights_ease_in_hold_release_and_cancel_cleanly) {
    const auto start = nax::sj::evaluate_kiss_phase(0.0f, 5.5f, nax::sj::KissSequenceMode::DirectEmbrace);
    REQUIRE(!start.finished);
    REQUIRE(start.body_w == 0.0f);
    REQUIRE(start.kiss_w == 0.0f);

    // Eyes begin closing ahead of full lip contact.
    const auto lead = nax::sj::evaluate_kiss_phase(0.60f, 5.5f, nax::sj::KissSequenceMode::DirectEmbrace);
    REQUIRE(lead.eye_w > lead.kiss_w);

    // Mid-hold (Beat 2) reaches full lip-to-lip contact and closed eyes.
    const auto hold = nax::sj::evaluate_kiss_phase(2.0f, 5.5f, nax::sj::KissSequenceMode::DirectEmbrace);
    REQUIRE(!hold.finished);
    REQUIRE(hold.body_w > 0.99f);
    REQUIRE(hold.kiss_w > 0.99f);
    REQUIRE(hold.eye_w > 0.99f);
    REQUIRE(hold.lip_w > 0.99f);

    // CheekKissOverride tracks the 7.4s paired clip cleanly and finishes at duration.
    const auto ck_hold = nax::sj::evaluate_kiss_phase(3.5f, 7.4f, nax::sj::KissSequenceMode::CheekKissOverride);
    REQUIRE(!ck_hold.finished && ck_hold.kiss_w > 0.99f);
    const auto ck_done = nax::sj::evaluate_kiss_phase(7.45f, 7.4f, nax::sj::KissSequenceMode::CheekKissOverride);
    REQUIRE(ck_done.finished && ck_done.kiss_w == 0.0f);

    // Cancel fade eases smoothly to zero and marks finished.
    const auto cancel_mid = nax::sj::evaluate_kiss_phase(2.5f, 5.5f, nax::sj::KissSequenceMode::DirectEmbrace, 0.175f, 0.35f);
    REQUIRE(!cancel_mid.finished && cancel_mid.kiss_w > 0.35f && cancel_mid.kiss_w < 0.65f);
    const auto cancel_end = nax::sj::evaluate_kiss_phase(2.5f, 5.5f, nax::sj::KissSequenceMode::DirectEmbrace, 0.36f, 0.35f);
    REQUIRE(cancel_end.finished && cancel_end.kiss_w == 0.0f);
}

TEST_CASE(lip_kiss_anchor_adapts_to_height_difference_slopes_and_opposing_nose_tilt) {
    nax::sj::KissActorTelemetry player{};
    player.valid = true;
    player.pelvis_world = {10.0f, 1.00f, 5.0f};
    player.chest_world = {10.0f, 1.38f, 5.0f};
    player.head_world = {10.0f, 1.72f, 5.0f};
    player.lip_world = {10.0f, 1.70f, 4.86f};

    nax::sj::KissActorTelemetry spouse{};
    spouse.valid = true;
    spouse.pelvis_world = {10.0f, 0.92f, 4.40f};
    spouse.chest_world = {10.0f, 1.24f, 4.40f};
    spouse.head_world = {10.0f, 1.56f, 4.40f};
    spouse.lip_world = {10.0f, 1.54f, 4.54f};

    const auto anchor = nax::sj::compute_kiss_anchor(player, spouse, 13.0f);
    REQUIRE(anchor.valid);
    // Contact height sits comfortably between the shorter and taller partner's lip heights.
    REQUIRE(anchor.lip_contact_world.y > 1.54f && anchor.lip_contact_world.y < 1.66f);
    // Player and spouse target lip pivots are separated by 1.1cm (snug direct skin-to-skin outer lip contact).
    const float lip_sep = nax::sj::vec_len(nax::sj::vec_sub(anchor.spouse_target_lip, anchor.player_target_lip));
    REQUIRE(std::fabs(lip_sep - 0.011f) < 0.001f);

    // Verify complementary head roll tilt puts top-of-heads leaning in opposite world lateral directions.
    nax::sj::Vec3 p_fwd{}, p_up{}, s_fwd{}, s_up{};
    nax::sj::compute_kiss_face_basis(anchor, true, player.head_world, 0.0f, p_fwd, p_up);
    nax::sj::compute_kiss_face_basis(anchor, false, spouse.head_world, 0.0f, s_fwd, s_up);
    // Faces point directly opposite along the kiss axis.
    REQUIRE(nax::sj::vec_dot(p_fwd, s_fwd) < -0.92f);
    // Horizontal lateral components of p_up and s_up have opposite signs (noses pass cleanly side-by-side).
    const float p_lat = p_up.x;
    const float s_lat = s_up.x;
    REQUIRE(std::fabs(p_lat) > 0.15f && std::fabs(s_lat) > 0.15f);
    REQUIRE((p_lat * s_lat) < 0.0f);

    // Reject targets that are too far apart (> 4m).
    spouse.pelvis_world.z = -5.0f;
    REQUIRE(!nax::sj::compute_kiss_anchor(player, spouse, 13.0f).valid);
}

TEST_CASE(lip_kiss_local_aim_solver_aligns_head_basis_and_clamps_extreme_angles) {
    // Row-major identity parent, head initially turned 40 deg sideways around +Y.
    const nax::sj::Mat4 parent_w = nax::sj::mat4_identity();
    const nax::sj::Mat4 init_rot = nax::sj::mat4_axis_angle(nax::sj::Vec3{0.0f, 1.0f, 0.0f}, 0.70f);
    nax::sj::Mat4 cur_local = init_rot;
    cur_local.m[3][0] = 0.01f;
    cur_local.m[3][1] = 0.12f;
    cur_local.m[3][2] = -0.02f;

    const nax::sj::Vec3 cur_fwd = nax::sj::mat4_transform_dir(nax::sj::Vec3{0.0f, 0.0f, -1.0f}, cur_local);
    const nax::sj::Vec3 cur_up = nax::sj::Vec3{0.0f, 1.0f, 0.0f};
    const nax::sj::Vec3 dst_fwd = nax::sj::Vec3{0.0f, 0.0f, -1.0f};
    const nax::sj::Vec3 dst_up = nax::sj::vec_normalize(nax::sj::Vec3{-0.22f, 0.97f, 0.0f});

    const nax::sj::Mat4 solved = nax::sj::solve_local_aim_matrix(
        cur_local, cur_local, parent_w, cur_fwd, cur_up, dst_fwd, dst_up, 1.2f, 1.0f);
    REQUIRE(nax::sj::is_finite_mat4(solved));
    // Translation preserved exactly.
    REQUIRE(std::fabs(solved.m[3][0] - 0.01f) < 1e-5f);
    REQUIRE(std::fabs(solved.m[3][1] - 0.12f) < 1e-5f);
    REQUIRE(std::fabs(solved.m[3][2] + 0.02f) < 1e-5f);
    // New forward aligns closely with dst_fwd.
    const nax::sj::Vec3 new_fwd = nax::sj::mat4_transform_dir(nax::sj::Vec3{0.0f, 0.0f, -1.0f}, solved);
    REQUIRE(nax::sj::vec_dot(new_fwd, dst_fwd) > 0.995f);
}

TEST_CASE(lip_kiss_two_bone_arm_ik_reaches_embrace_target_without_nan_on_extreme_inputs) {
    // Simple 2-bone arm: shoulder at (0, 1.5, 0), elbow at (0, 1.2, 0) [len=0.30], hand at (0, 0.92, 0) [len=0.28].
    const nax::sj::Mat4 parent_w = nax::sj::mat4_identity();
    nax::sj::Mat4 upper_l = nax::sj::mat4_identity();
    upper_l.m[3][1] = 1.50f;
    nax::sj::Mat4 lower_l = nax::sj::mat4_identity();
    lower_l.m[3][1] = -0.30f;
    const nax::sj::Mat4 upper_w = upper_l;
    const nax::sj::Mat4 lower_w = nax::sj::mat4_mul(lower_l, upper_w);
    const nax::sj::Vec3 hand_w{0.0f, 0.92f, 0.0f};
    const nax::sj::Vec3 target{0.08f, 1.48f, -0.34f};
    const nax::sj::Vec3 pole{0.25f, 1.15f, -0.10f};

    const auto ik = nax::sj::solve_two_bone_arm_ik(upper_l, lower_l, parent_w, upper_w, lower_w, hand_w, target, pole, 1.0f);
    REQUIRE(ik.valid);
    REQUIRE(nax::sj::is_finite_mat4(ik.upper_local) && nax::sj::is_finite_mat4(ik.lower_local));

    // Recompute solved hand world position and verify hand lands within 5mm of target.
    const nax::sj::Mat4 upd_u = nax::sj::mat4_mul(ik.upper_local, parent_w);
    const nax::sj::Mat4 upd_l = nax::sj::mat4_mul(ik.lower_local, upd_u);
    const nax::sj::Vec3 solved_hand = nax::sj::mat4_transform_point(nax::sj::Vec3{0.0f, -0.28f, 0.0f}, upd_l);
    REQUIRE(nax::sj::vec_len(nax::sj::vec_sub(solved_hand, target)) < 0.005f);

    // Out-of-reach target clamps cleanly with zero NaNs.
    const auto far_ik = nax::sj::solve_two_bone_arm_ik(
        upper_l, lower_l, parent_w, upper_w, lower_w, hand_w, nax::sj::Vec3{0.0f, 1.5f, -5.0f}, pole, 1.0f);
    REQUIRE(far_ik.valid && nax::sj::is_finite_mat4(far_ik.upper_local) && nax::sj::is_finite_mat4(far_ik.lower_local));

    // Mirrored right-side parent (negative determinant diag(1, 1, -1)) must NOT flip 180 degrees and must reach < 5mm.
    nax::sj::Mat4 mirrored_parent = nax::sj::mat4_identity();
    mirrored_parent.m[2][2] = -1.0f;
    nax::sj::Mat4 m_upper_l = nax::sj::mat4_axis_angle(nax::sj::Vec3{1.0f, 0.0f, 0.0f}, 0.45f);
    m_upper_l.m[3][0] = -0.18f;
    m_upper_l.m[3][1] = 1.50f;
    nax::sj::Mat4 m_lower_l = nax::sj::mat4_identity();
    m_lower_l.m[3][1] = -0.30f;
    const nax::sj::Mat4 m_upper_w = nax::sj::mat4_mul(m_upper_l, mirrored_parent);
    const nax::sj::Mat4 m_lower_w = nax::sj::mat4_mul(m_lower_l, m_upper_w);
    const nax::sj::Vec3 m_hand_w = nax::sj::mat4_transform_point(nax::sj::Vec3{0.0f, -0.28f, 0.0f}, m_lower_w);
    const nax::sj::Vec3 m_target{-0.09f, 1.52f, -0.32f};
    const nax::sj::Vec3 m_pole{-0.35f, 1.15f, -0.10f};
    const auto mir_ik = nax::sj::solve_two_bone_arm_ik(
        m_upper_l, m_lower_l, mirrored_parent, m_upper_w, m_lower_w, m_hand_w, m_target, m_pole, 1.0f);
    REQUIRE(mir_ik.valid);
    const nax::sj::Mat4 m_upd_u = nax::sj::mat4_mul(mir_ik.upper_local, mirrored_parent);
    const nax::sj::Mat4 m_upd_l = nax::sj::mat4_mul(mir_ik.lower_local, m_upd_u);
    const nax::sj::Vec3 m_solved_hand = nax::sj::mat4_transform_point(nax::sj::Vec3{0.0f, -0.28f, 0.0f}, m_upd_l);
    REQUIRE(nax::sj::vec_len(nax::sj::vec_sub(m_solved_hand, m_target)) < 0.005f);

    // Handedness round-trip consistency: player facing -Z (left=+X, right=-X) places left hand on +X (waist) and right hand on -X (jaw).
    nax::sj::KissActorTelemetry p_tel{};
    p_tel.valid = true;
    p_tel.pelvis_world = {0.0f, 1.0f, 0.0f};
    p_tel.chest_world = {0.0f, 1.35f, 0.0f};
    p_tel.head_world = {0.0f, 1.68f, 0.0f};
    p_tel.lip_world = {0.0f, 1.66f, -0.14f};
    nax::sj::KissActorTelemetry s_tel{};
    s_tel.valid = true;
    s_tel.pelvis_world = {0.0f, 0.96f, -0.50f};
    s_tel.chest_world = {0.0f, 1.30f, -0.50f};
    s_tel.head_world = {0.0f, 1.60f, -0.50f};
    s_tel.lip_world = {0.0f, 1.58f, -0.36f};
    const auto anc = nax::sj::compute_kiss_anchor(p_tel, s_tel, 13.0f);
    REQUIRE(anc.valid && anc.axis_p2s.z < -0.99f);
    nax::sj::Vec3 p_lh{}, p_rh{}, p_lp{}, p_rp{};
    nax::sj::compute_embrace_hand_targets(anc, true, s_tel, p_lh, p_rh, p_lp, p_rp);
    // Player facing -Z has left = +X and right = -X: left hand stays on +X, right hand stays on -X (never crossed).
    REQUIRE(p_lh.x > 0.05f && p_rh.x < -0.05f);
    REQUIRE(p_lp.x > 0.05f && p_rp.x < -0.05f);
}

TEST_CASE(lip_kiss_config_roundtrip_clamping_hub_controls_and_hotkey_slot) {
    auto def = nax::sj::default_config();
    REQUIRE(def.enable_real_lip_kiss);
    REQUIRE(def.relabel_cheek_kiss_prompt);
    REQUIRE(def.kiss_duration_seconds == 5u);
    REQUIRE(def.kiss_head_tilt_degrees == 13u);
    REQUIRE(def.hotkey_kiss == 0u);

    const std::string ini =
        "[Romance]\n"
        "EnableRealLipKiss=0\n"
        "RelabelCheekKissPrompt=0\n"
        "KissDurationSeconds=99\n"
        "KissHeadTiltDegrees=45\n"
        "[Hotkeys]\n"
        "KissSpouse=Alt+K\n";
    auto cfg = nax::sj::parse_config_text(ini);
    REQUIRE(!cfg.enable_real_lip_kiss);
    REQUIRE(!cfg.relabel_cheek_kiss_prompt);
    REQUIRE(cfg.kiss_duration_seconds == 10u);
    REQUIRE(cfg.kiss_head_tilt_degrees == 25u);
    const uint32_t alt_k = nax::sj::parse_hotkey_value("Alt+K", 0);
    REQUIRE(alt_k != 0u && cfg.hotkey_kiss == alt_k);

    REQUIRE(nax::sj::apply_hub_toggle_field(cfg, 22));
    REQUIRE(cfg.enable_real_lip_kiss);
    REQUIRE(nax::sj::apply_hub_toggle_field(cfg, 23));
    REQUIRE(cfg.relabel_cheek_kiss_prompt);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 4, -1));
    REQUIRE(cfg.kiss_duration_seconds == 9u);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 5, -1));
    REQUIRE(cfg.kiss_head_tilt_degrees == 23u);

    REQUIRE(nax::sj::assign_hub_hotkey_slot(cfg, 3, 0u));
    REQUIRE(cfg.hotkey_kiss == 0u);
    REQUIRE(nax::sj::assign_hub_hotkey_slot(cfg, 3, alt_k));
    REQUIRE(cfg.hotkey_kiss == alt_k);

    const auto rt = nax::sj::parse_config_text(nax::sj::serialize_config(cfg));
    REQUIRE(rt.enable_real_lip_kiss == cfg.enable_real_lip_kiss);
    REQUIRE(rt.relabel_cheek_kiss_prompt == cfg.relabel_cheek_kiss_prompt);
    REQUIRE(rt.kiss_duration_seconds == cfg.kiss_duration_seconds);
    REQUIRE(rt.kiss_head_tilt_degrees == cfg.kiss_head_tilt_degrees);
    REQUIRE(rt.hotkey_kiss == cfg.hotkey_kiss);
}

TEST_CASE(companion_mind_emotion_classification_and_personality_reactions) {
    nax::sj::SpouseMindEngine eng;
    const uint16_t fierce_idx = 401u;
    const uint16_t nurturing_idx = 402u;

    auto& st_f = eng.get_or_create(fierce_idx, nax::sj::WitchSchool::Power);
    auto& st_n = eng.get_or_create(nurturing_idx, nax::sj::WitchSchool::Goodness);
    REQUIRE(st_f.personality == nax::sj::SpousePersonality::Fierce);
    REQUIRE(st_n.personality == nax::sj::SpousePersonality::Nurturing);

    const float f_before = st_f.mood;
    const float n_before = st_n.mood;
    eng.record_event(fierce_idx, nax::sj::WitchSchool::Power, nax::sj::MindEvent::CombatModePassive, 1000u);
    eng.record_event(nurturing_idx, nax::sj::WitchSchool::Goodness, nax::sj::MindEvent::CombatModePassive, 1000u);
    REQUIRE((f_before - st_f.mood) > (n_before - st_n.mood));

    eng.record_event(nurturing_idx, nax::sj::WitchSchool::Goodness, nax::sj::MindEvent::Kiss, 2000u);
    eng.record_event(nurturing_idx, nax::sj::WitchSchool::Goodness, nax::sj::MindEvent::Kiss, 60000u);
    // Very high mood + low social need allows warm spouses to express Playful, while moderate social need/warmth yields Affectionate.
    st_n.social_need = 0.15f;
    st_n.mood = 0.84f;
    REQUIRE(nax::sj::classify_spouse_emotion(st_n) == nax::sj::SpouseEmotion::Playful);
    st_n.mood = 0.72f;
    st_n.social_need = 0.40f;
    REQUIRE(nax::sj::classify_spouse_emotion(st_n) == nax::sj::SpouseEmotion::Affectionate);

    st_f.mood = 0.42f;
    for (int i = 0; i < 4; ++i) {
        eng.record_event(fierce_idx, nax::sj::WitchSchool::Power, nax::sj::MindEvent::ShopVisit, 10000u + static_cast<uint64_t>(i) * 1000u);
    }
    REQUIRE(st_f.shop_visits_without_affection == 4u);
    REQUIRE(nax::sj::classify_spouse_emotion(st_f) == nax::sj::SpouseEmotion::Grumpy);
}

TEST_CASE(companion_mind_expression_pose_stays_finite_and_bounded_across_all_emotions) {
    nax::sj::SpouseMindState st{};
    const std::pair<float, float> pairs[] = {
        {0.50f, 0.55f},
        {0.85f, 0.78f},
        {0.50f, 0.85f},
        {0.60f, 0.65f},
        {0.70f, 0.30f},
        {0.40f, 0.20f},
    };
    for (size_t i = 0; i < std::size(pairs); ++i) {
        st.warmth = pairs[i].first;
        st.mood = pairs[i].second;
        st.tension = (i == 3 || i == 4) ? 0.75f : 0.05f;
        const auto pose = nax::sj::compute_expression_pose(st, 12.5f, 1.8f, i == 3, 1.25f);
        REQUIRE(std::isfinite(pose.smile) && pose.smile >= -1.0f && pose.smile <= 1.0f);
        REQUIRE(std::isfinite(pose.brow_raise) && pose.brow_raise >= -1.0f && pose.brow_raise <= 1.0f);
        REQUIRE(std::isfinite(pose.brow_worry) && pose.brow_worry >= 0.0f && pose.brow_worry <= 1.0f);
        REQUIRE(std::isfinite(pose.eye_squint) && pose.eye_squint >= 0.0f && pose.eye_squint <= 1.0f);
        REQUIRE(std::isfinite(pose.head_tilt_rad) && std::fabs(pose.head_tilt_rad) <= 0.25f);
        REQUIRE(std::isfinite(pose.gaze_avert_rad) && std::fabs(pose.gaze_avert_rad) <= 0.30f);
    }
    const auto zero_pose = nax::sj::compute_expression_pose(st, 5.0f, 1.5f, false, 0.0f);
    REQUIRE(zero_pose.smile == 0.0f && zero_pose.brow_raise == 0.0f && zero_pose.gaze_avert_rad == 0.0f);
}

TEST_CASE(companion_mind_utility_ai_prioritizes_protective_blessing_and_gates_affection) {
    nax::sj::SpouseMindEngine eng;
    const uint16_t cidx = 510u;
    auto& st = eng.get_or_create(cidx, nax::sj::WitchSchool::Goodness);
    st.warmth = 0.85f;
    st.mood = 0.78f;

    nax::sj::MindSensorInput in{};
    in.now_ms = 50000u;
    in.spouse_char_idx = cidx;
    in.witch_school = nax::sj::WitchSchool::Goodness;
    in.spouse_present = true;
    in.is_following = true;
    in.dist_to_player_m = 3.0f;
    in.enemy_count = 3u;
    in.player_hp_ratio = 0.25f;
    in.spouse_hp_ratio = 0.90f;
    const auto r1 = eng.tick(in);
    REQUIRE(r1.state_valid);
    REQUIRE(r1.reaction.triggered);
    REQUIRE(r1.decision.kind == nax::sj::AutonomousDecisionKind::CastProtectiveBlessing);
    // Uncommitted decision must not consume cooldown yet; committing locks out immediate re-fire.
    const auto r1_retry = eng.tick(in);
    REQUIRE(r1_retry.decision.kind == nax::sj::AutonomousDecisionKind::CastProtectiveBlessing);
    eng.commit_decision(cidx, r1.decision.kind, in.now_ms);
    const auto r1_cd = eng.tick(in);
    REQUIRE(r1_cd.decision.kind == nax::sj::AutonomousDecisionKind::None);

    in.now_ms = 200000u;
    in.enemy_count = 0u;
    in.player_hp_ratio = 0.95f;
    in.dist_to_player_m = 1.6f;
    st.warmth = 0.88f;
    st.mood = 0.82f;
    st.tension = 0.0f;
    st.social_need = 0.70f;
    const auto r2 = eng.tick(in);
    REQUIRE(r2.decision.kind == nax::sj::AutonomousDecisionKind::InitiateAffection);
    eng.commit_decision(cidx, r2.decision.kind, in.now_ms);

    in.now_ms = 600000u;
    st.mood = 0.20f;
    const auto r3 = eng.tick(in);
    REQUIRE(r3.decision.kind == nax::sj::AutonomousDecisionKind::None);
}

TEST_CASE(companion_mind_weather_and_nightfall_edge_triggers_respect_baseline) {
    nax::sj::SpouseMindEngine eng;
    const uint16_t cidx = 511u;

    nax::sj::MindSensorInput in{};
    in.now_ms = 10000u;
    in.spouse_char_idx = cidx;
    in.spouse_present = true;
    in.dist_to_player_m = 2.5f;
    in.weather_valid = true;
    in.weather_mask = nax::sj::weather_flag::kSunny;
    in.ingame_hour = 14;
    in.enable_autonomy = false;
    const auto base_res = eng.tick(in);
    REQUIRE(!base_res.reaction.triggered);

    in.now_ms = 20000u;
    in.weather_mask = nax::sj::weather_flag::kRainy;
    const auto rain_res = eng.tick(in);
    REQUIRE(rain_res.reaction.triggered && rain_res.reaction.event == nax::sj::MindEvent::WeatherHarsh);

    in.now_ms = 30000u;
    in.ingame_hour = 22;
    const auto night_res = eng.tick(in);
    REQUIRE(night_res.reaction.triggered && night_res.reaction.event == nax::sj::MindEvent::Nightfall);
}

TEST_CASE(companion_mind_ini_persistence_and_mood_banter_fallback) {
    nax::sj::SpouseMindEngine eng;
    auto& st = eng.get_or_create(77u, nax::sj::WitchSchool::Wisdom);
    st.warmth = 0.812f;
    st.mood = 0.431f;
    st.tension = 0.250f;
    st.social_need = 0.550f;
    st.battles_fought_together = 9u;
    st.personality = nax::sj::SpousePersonality::Guarded;
    st.personality_overridden = true;

    const std::string saved = eng.serialize_ini_text();
    nax::sj::SpouseMindEngine loaded;
    REQUIRE(loaded.load_from_ini_text(saved));
    const auto* st2 = loaded.find(77u);
    REQUIRE(st2 != nullptr);
    REQUIRE(std::fabs(st2->warmth - 0.812f) < 0.002f);
    REQUIRE(std::fabs(st2->mood - 0.431f) < 0.002f);
    REQUIRE(st2->battles_fought_together == 9u);
    REQUIRE(st2->personality == nax::sj::SpousePersonality::Guarded && st2->personality_overridden);

    nax::sj::BanterScheduler sched;
    sched.set_pack(nax::sj::build_default_banter_pack());
    const auto grumpy_sum = sched.pick_line(
        nax::sj::BanterEvent::Summon, 77u, "Elowen", true, true, 0u, nax::sj::SpouseEmotion::Grumpy, true);
    REQUIRE(grumpy_sum.valid && grumpy_sum.used_mood_variant);
    const auto calm_sum = sched.pick_line(
        nax::sj::BanterEvent::Summon, 77u, "Elowen", true, true, 0u, nax::sj::SpouseEmotion::Calm, true);
    REQUIRE(calm_sum.valid && !calm_sum.used_mood_variant);
    const auto combat_vic = sched.pick_line(
        nax::sj::BanterEvent::CombatVictory, 77u, "Elowen", true, true, 0u, nax::sj::SpouseEmotion::FiredUp, true);
    REQUIRE(combat_vic.valid && combat_vic.used_mood_variant);

    // Higher-priority spouse section unsuffixed line must beat [Default] mood-suffixed line.
    const std::string custom_ini =
        "[CharIdx_77]\n"
        "Summon=Custom spouse summon line.\n"
        "[Default]\n"
        "Summon.Grumpy=Generic grumpy default line.\n";
    sched.set_pack(nax::sj::parse_banter_ini(custom_ini));
    const auto custom_pick = sched.pick_line(
        nax::sj::BanterEvent::Summon, 77u, "Elowen", true, true, 0u, nax::sj::SpouseEmotion::Grumpy, true);
    REQUIRE(custom_pick.valid && !custom_pick.used_mood_variant && custom_pick.text == "Custom spouse summon line.");
}

TEST_CASE(companion_mind_config_roundtrip_clamping_and_hub_controls) {
    const std::string ini =
        "[Mind]\n"
        "EnableCompanionMind=0\n"
        "EnableMindExpressions=0\n"
        "EnableMindReactions=0\n"
        "EnableMindAutonomy=0\n"
        "MindAllowAutonomousCombat=0\n"
        "MindAllowAutonomousAffection=0\n"
        "MindAutonomyCooldownSeconds=999\n"
        "MindExpressionIntensityPercent=250\n";
    auto cfg = nax::sj::parse_config_text(ini);
    REQUIRE(!cfg.enable_companion_mind);
    REQUIRE(!cfg.enable_mind_expressions);
    REQUIRE(!cfg.enable_mind_reactions);
    REQUIRE(!cfg.enable_mind_autonomy);
    REQUIRE(!cfg.mind_allow_autonomous_combat);
    REQUIRE(!cfg.mind_allow_autonomous_affection);
    REQUIRE(cfg.mind_autonomy_cooldown_seconds == 300u);
    REQUIRE(cfg.mind_expression_intensity_percent == 150u);

    for (int tid = 25; tid <= 30; ++tid) {
        REQUIRE(nax::sj::apply_hub_toggle_field(cfg, tid));
    }
    REQUIRE(cfg.enable_companion_mind && cfg.enable_mind_expressions && cfg.enable_mind_reactions);
    REQUIRE(cfg.enable_mind_autonomy && cfg.mind_allow_autonomous_combat && cfg.mind_allow_autonomous_affection);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 7, -1) && cfg.mind_autonomy_cooldown_seconds == 295u);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 8, -1) && cfg.mind_expression_intensity_percent == 140u);

    const auto rt = nax::sj::parse_config_text(nax::sj::serialize_config(cfg));
    REQUIRE(rt.enable_companion_mind == cfg.enable_companion_mind);
    REQUIRE(rt.enable_mind_expressions == cfg.enable_mind_expressions);
    REQUIRE(rt.enable_mind_autonomy == cfg.enable_mind_autonomy);
    REQUIRE(rt.mind_autonomy_cooldown_seconds == cfg.mind_autonomy_cooldown_seconds);
    REQUIRE(rt.mind_expression_intensity_percent == cfg.mind_expression_intensity_percent);
}

TEST_CASE(living_kiss_five_beat_choreography_breath_pause_tilt_flip_and_caress_stay_bounded) {
    // Beat 2 (first passionate kiss): positive complementary tilt, active jaw/lip rhythm, caress & finger curl.
    const auto b2 = nax::sj::evaluate_kiss_phase(2.50f, 7.4f, nax::sj::KissSequenceMode::CheekKissOverride);
    REQUIRE(!b2.finished && b2.kiss_w > 0.99f && b2.body_w > 0.99f);
    REQUIRE(b2.tilt_scale > 1.05f && b2.tilt_scale < 1.50f);
    REQUIRE(b2.jaw_open > 0.10f && b2.jaw_open <= 0.95f);
    REQUIRE(b2.finger_curl > 0.65f && b2.embrace_deepen > 0.35f);

    // Beat 3 (intimate breath micro-part at u = 0.525, t = 3.76s): faces separate cleanly by ~2cm as tilt crosses 0.
    const auto b3 = nax::sj::evaluate_kiss_phase(3.76f, 7.4f, nax::sj::KissSequenceMode::CheekKissOverride);
    REQUIRE(!b3.finished && b3.kiss_w > 0.99f);
    REQUIRE(b3.lip_gap_m > 0.014f && b3.lip_gap_m < 0.030f);
    REQUIRE(std::fabs(b3.tilt_scale) < 0.30f);
    REQUIRE(b3.breath_m > 0.005f && b3.smile_w > 0.40f);

    // Beat 4 (second deeper kiss on opposite head tilt): negative tilt_scale, tighter pelvis pull, deeper embrace.
    const auto b4 = nax::sj::evaluate_kiss_phase(5.20f, 7.4f, nax::sj::KissSequenceMode::CheekKissOverride);
    REQUIRE(!b4.finished && b4.kiss_w > 0.99f);
    REQUIRE(b4.tilt_scale < -1.10f && b4.tilt_scale > -1.60f);
    REQUIRE(b4.pelvis_pull_m < -0.010f);
    REQUIRE(b4.embrace_deepen > 0.80f);

    // Short 3.5s kiss disables the Beat 3 tilt flip cleanly so it never rushes through 0.
    const auto short_mid = nax::sj::evaluate_kiss_phase(1.90f, 3.5f, nax::sj::KissSequenceMode::DirectEmbrace);
    REQUIRE(!short_mid.finished && short_mid.tilt_scale > 0.80f && short_mid.lip_gap_m < 0.005f);

    // Non-finite duration or tilt angle must never produce NaN outputs.
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const auto nan_dur = nax::sj::evaluate_kiss_phase(1.0f, qnan, nax::sj::KissSequenceMode::DirectEmbrace);
    REQUIRE(nan_dur.finished && std::isfinite(nan_dur.kiss_w) && std::isfinite(nan_dur.tilt_scale));

    // Verify opposite-side tilt preserves finite orthonormal face basis and spouse hands rise with embrace_deepen.
    nax::sj::KissActorTelemetry p_tel{}, s_tel{};
    p_tel.valid = true;
    p_tel.pelvis_world = {0.0f, 1.00f, 0.0f};
    p_tel.chest_world = {0.0f, 1.35f, 0.0f};
    p_tel.head_world = {0.0f, 1.68f, 0.0f};
    p_tel.lip_world = {0.0f, 1.66f, -0.14f};
    s_tel.valid = true;
    s_tel.pelvis_world = {0.0f, 0.96f, -0.50f};
    s_tel.chest_world = {0.0f, 1.30f, -0.50f};
    s_tel.head_world = {0.0f, 1.60f, -0.50f};
    s_tel.lip_world = {0.0f, 1.58f, -0.36f};
    const auto anc = nax::sj::compute_kiss_anchor(p_tel, s_tel, 13.0f);
    nax::sj::Vec3 pf{}, pu{}, sf{}, su{};
    nax::sj::compute_kiss_face_basis(anc, true, p_tel.head_world, b4.sway_rad, pf, pu, b4.tilt_scale, b4.head_nod_rad);
    nax::sj::compute_kiss_face_basis(anc, false, s_tel.head_world, b4.sway_rad, sf, su, b4.tilt_scale, b4.head_nod_rad);
    REQUIRE(nax::sj::is_finite_vec3(pf) && nax::sj::is_finite_vec3(pu));
    REQUIRE(nax::sj::is_finite_vec3(sf) && nax::sj::is_finite_vec3(su));
    REQUIRE(pu.x * su.x < -0.02f); // opposite world-X lean when both tilt toward own left shoulder

    nax::sj::Vec3 sl0{}, sr0{}, slp0{}, srp0{}, sl1{}, sr1{}, slp1{}, srp1{};
    nax::sj::compute_embrace_hand_targets(anc, false, p_tel, sl0, sr0, slp0, srp0, 0.0f, 0.0f);
    nax::sj::compute_embrace_hand_targets(anc, false, p_tel, sl1, sr1, slp1, srp1, 1.0f, 0.5f);
    REQUIRE(sl1.y > sl0.y + 0.03f && sr1.y > sr0.y + 0.02f);
}

TEST_CASE(voice_player_pcm16_wav_parser_envelope_hash_and_priority_lookup) {
    // Reject truncated and non-RIFF buffers cleanly.
    const uint8_t junk[16] = {'N', 'O', 'P', 'E'};
    REQUIRE(!nax::sj::parse_pcm16_wav_bytes(junk, sizeof(junk)).valid);

    // Build a valid 24kHz mono PCM16 WAV with an extra JUNK chunk: 300ms loud tone + 300ms silence.
    constexpr uint32_t kSr = 24000u;
    constexpr uint32_t kFrames = kSr * 6u / 10u; // 600ms
    constexpr uint32_t kDataBytes = kFrames * 2u;
    constexpr uint32_t kJunkBytes = 8u;
    std::vector<uint8_t> wav;
    auto push_bytes = [&](const void* p, size_t n) {
        const auto* b = reinterpret_cast<const uint8_t*>(p);
        wav.insert(wav.end(), b, b + n);
    };
    auto push_u16 = [&](uint16_t v) { push_bytes(&v, 2); };
    auto push_u32 = [&](uint32_t v) { push_bytes(&v, 4); };

    push_bytes("RIFF", 4);
    push_u32(4u + 24u + (8u + kJunkBytes) + (8u + kDataBytes));
    push_bytes("WAVE", 4);
    push_bytes("fmt ", 4);
    push_u32(16u);
    push_u16(1u);            // PCM
    push_u16(1u);            // Mono
    push_u32(kSr);           // Sample rate
    push_u32(kSr * 2u);      // Byte rate
    push_u16(2u);            // Block align
    push_u16(16u);           // Bits per sample
    push_bytes("JUNK", 4);
    push_u32(kJunkBytes);
    const uint8_t zeros[kJunkBytes]{};
    push_bytes(zeros, kJunkBytes);
    push_bytes("data", 4);
    push_u32(kDataBytes);
    for (uint32_t i = 0; i < kFrames; ++i) {
        const float amp = (i < kFrames / 2u) ? (18000.0f * std::sin(static_cast<float>(i) * 0.08f)) : 0.0f;
        const int16_t s = static_cast<int16_t>(amp);
        push_bytes(&s, 2);
    }

    const auto parsed = nax::sj::parse_pcm16_wav_bytes(wav.data(), wav.size());
    REQUIRE(parsed.valid);
    REQUIRE(parsed.channels == 1u && parsed.sample_rate == kSr && parsed.bits_per_sample == 16u);
    REQUIRE(parsed.duration_ms >= 595u && parsed.duration_ms <= 605u);
    REQUIRE(parsed.lip_envelope_50hz.size() >= 28u);
    REQUIRE(parsed.lip_envelope_50hz[6] > 140u);   // Active speech during first 300ms
    REQUIRE(parsed.lip_envelope_50hz.back() < 20u); // Silent tail during last 300ms

    // Hash normalization: trimming and case folding match identically.
    const uint32_t h1 = nax::sj::hash_banter_line_text("Smooth as ever. Save the rest for tonight.");
    const uint32_t h2 = nax::sj::hash_banter_line_text("  smooth as ever. save the rest for tonight.  ");
    REQUIRE(h1 == h2 && h1 != 0u);

    // Priority path resolution under a unique temp folder (exact paths cleaned up after test).
    wchar_t temp_dir[MAX_PATH]{};
    REQUIRE(GetTempPathW(MAX_PATH, temp_dir) > 0u);
    const std::wstring base = std::wstring(temp_dir) + L"nax_sj_voice_test_" + std::to_wstring(GetCurrentProcessId());
    const std::wstring d_def = base + L"\\Default";
    const std::wstring d_wit = base + L"\\Witch";
    const std::wstring d_chr = base + L"\\Character_Elowen";
    CreateDirectoryW(base.c_str(), nullptr);
    CreateDirectoryW(d_def.c_str(), nullptr);
    CreateDirectoryW(d_wit.c_str(), nullptr);
    CreateDirectoryW(d_chr.c_str(), nullptr);

    auto touch_file = [](const std::wstring& p) {
        std::ofstream f(p.c_str(), std::ios::binary | std::ios::trunc);
        f.write("RIFF", 4);
    };
    const std::wstring f_def = d_def + L"\\AffectionKiss_01.wav";
    const std::wstring f_wit = d_wit + L"\\AffectionKiss_01.wav";
    wchar_t hbuf[64]{};
    swprintf_s(hbuf, L"\\AffectionKiss_%08X.wav", h1);
    const std::wstring f_chr = d_chr + hbuf;
    touch_file(f_def);
    touch_file(f_wit);
    touch_file(f_chr);

    const std::wstring p_chr = nax::sj::resolve_banter_voice_wav_path(
        base, nax::sj::BanterEvent::AffectionKiss, 0, "Smooth as ever. Save the rest for tonight.", 3096, "NHW_Unique_Wisdom_Witch_Store", true);
    const std::wstring p_wit = nax::sj::resolve_banter_voice_wav_path(
        base, nax::sj::BanterEvent::AffectionKiss, 0, "Another line.", 3096, "NHW_Unique_Wisdom_Witch_Store", true);
    const std::wstring p_def = nax::sj::resolve_banter_voice_wav_path(
        base, nax::sj::BanterEvent::AffectionKiss, 0, "Another line.", 999, "Merchant", false);
    // Mood variant must never match an unrelated unsuffixed base slot file (AffectionKiss_01.wav).
    const std::wstring p_mood_miss = nax::sj::resolve_banter_voice_wav_path(
        base, nax::sj::BanterEvent::AffectionKiss, 0, "Unvoiced mood line.", 3096, "NHW_Unique_Wisdom_Witch_Store", true, true, "Affectionate");
    REQUIRE(p_chr == f_chr);
    REQUIRE(p_wit == f_wit);
    REQUIRE(p_def == f_def);
    REQUIRE(p_mood_miss.empty());

    DeleteFileW(f_chr.c_str());
    DeleteFileW(f_wit.c_str());
    DeleteFileW(f_def.c_str());
    RemoveDirectoryW(d_chr.c_str());
    RemoveDirectoryW(d_wit.c_str());
    RemoveDirectoryW(d_def.c_str());
    RemoveDirectoryW(base.c_str());
}

TEST_CASE(custom_voice_pack_config_roundtrip_clamping_and_hub_controls) {
    auto def = nax::sj::default_config();
    REQUIRE(def.enable_custom_voice_packs);
    REQUIRE(def.custom_voice_volume_percent == 90u);

    const std::string ini =
        "[Banter]\n"
        "EnableCustomVoicePacks=0\n"
        "CustomVoiceVolumePercent=250\n";
    auto cfg = nax::sj::parse_config_text(ini);
    REQUIRE(!cfg.enable_custom_voice_packs);
    REQUIRE(cfg.custom_voice_volume_percent == 100u);

    REQUIRE(nax::sj::apply_hub_toggle_field(cfg, 24));
    REQUIRE(cfg.enable_custom_voice_packs);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 6, -1));
    REQUIRE(cfg.custom_voice_volume_percent == 90u);

    const auto rt = nax::sj::parse_config_text(nax::sj::serialize_config(cfg));
    REQUIRE(rt.enable_custom_voice_packs == cfg.enable_custom_voice_packs);
    REQUIRE(rt.custom_voice_volume_percent == cfg.custom_voice_volume_percent);
}

TEST_CASE(cutscene_suppression_ui_mode_and_post_cutscene_grace_window_rules) {
    // Non-gameplay loading/menu/logout GameStates (0..3, 5) must suppress spouse chatter.
    for (uint8_t m = 0u; m <= 3u; ++m) {
        REQUIRE(nax::sj::is_cutscene_suppressing_ui_mode(m));
    }
    REQUIRE(nax::sj::is_cutscene_suppressing_ui_mode(5u));
    // Active in-game play (4 = ingame-global), temp (6), and unknown (0xFF) must never suppress.
    REQUIRE(!nax::sj::is_cutscene_suppressing_ui_mode(4u));
    REQUIRE(!nax::sj::is_cutscene_suppressing_ui_mode(6u));
    REQUIRE(!nax::sj::is_cutscene_suppressing_ui_mode(0xFFu));

    // Active cutscene always suppresses regardless of grace duration.
    REQUIRE(nax::sj::is_cutscene_suppressed_window(true, 10000u, 0u, 0u));
    REQUIRE(nax::sj::is_cutscene_suppressed_window(true, 10000u, 0u, 2500u));

    // Post-cutscene settle grace holds suppression for 2500ms after end, then resumes cleanly.
    REQUIRE(nax::sj::is_cutscene_suppressed_window(false, 11000u, 10000u, 2500u));
    REQUIRE(nax::sj::is_cutscene_suppressed_window(false, 12499u, 10000u, 2500u));
    REQUIRE(!nax::sj::is_cutscene_suppressed_window(false, 12500u, 10000u, 2500u));
    REQUIRE(!nax::sj::is_cutscene_suppressed_window(false, 11000u, 10000u, 0u));
    REQUIRE(!nax::sj::is_cutscene_suppressed_window(false, 5000u, 10000u, 2500u));
    REQUIRE(!nax::sj::is_cutscene_suppressed_window(false, 1000u, 0u, 2500u));
}

TEST_CASE(banter_pack_default_fallback_merge_preserves_custom_lines_and_fills_missing_events) {
    const std::string legacy_ini =
        "[Default]\n"
        "Summon=My custom default summon line.\n"
        "[Witch]\n"
        "IdleFollow=My custom witch travel line.\n"
        "[Character_Elowen]\n"
        "CombatStart=My custom Elowen battle cry.\n";

    auto pack = nax::sj::parse_banter_ini(legacy_ini);
    nax::sj::merge_missing_default_banter_lines(pack);

    nax::sj::BanterScheduler sched;
    sched.set_pack(std::move(pack));

    // Existing customized lines must remain untouched and never be overwritten by defaults.
    const auto def_sum = sched.pick_line(
        nax::sj::BanterEvent::Summon, 999u, "Other", false, true, 0u, nax::sj::SpouseEmotion::Calm, false);
    REQUIRE(def_sum.valid && def_sum.text == "My custom default summon line.");

    const auto witch_idle = sched.pick_line(
        nax::sj::BanterEvent::IdleFollow, 999u, "Other", true, true, 0u, nax::sj::SpouseEmotion::Calm, false);
    REQUIRE(witch_idle.valid && witch_idle.text == "My custom witch travel line.");

    const auto elowen_combat = sched.pick_line(
        nax::sj::BanterEvent::CombatStart, 3096u, "Elowen", true, true, 0u, nax::sj::SpouseEmotion::Calm, true);
    REQUIRE(elowen_combat.valid && elowen_combat.text == "My custom Elowen battle cry.");

    // Missing Companion Mind events and mood variants must be populated from built-in defaults.
    const auto witch_low_hp = sched.pick_line(
        nax::sj::BanterEvent::PlayerLowHp, 3096u, "Elowen", true, true, 0u, nax::sj::SpouseEmotion::Worried, true);
    REQUIRE(witch_low_hp.valid && !witch_low_hp.text.empty());

    const auto witch_weather = sched.pick_line(
        nax::sj::BanterEvent::WeatherHarsh, 3096u, "Elowen", true, true, 0u, nax::sj::SpouseEmotion::Calm, true);
    REQUIRE(witch_weather.valid && !witch_weather.text.empty());

    const auto witch_grumpy_sum = sched.pick_line(
        nax::sj::BanterEvent::Summon, 3096u, "Elowen", true, true, 0u, nax::sj::SpouseEmotion::Grumpy, true);
    REQUIRE(witch_grumpy_sum.valid && witch_grumpy_sum.used_mood_variant);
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
    if (argc == 3 && std::strcmp(argv[1], "--write-default-banter-ini") == 0) {
        std::ofstream out(argv[2], std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            std::fprintf(stderr, "Failed to open output banter INI path: %s\n", argv[2]);
            return 2;
        }
        const std::string content = nax::sj::default_banter_ini_text();
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!out.good()) {
            std::fprintf(stderr, "Failed to write output banter INI path: %s\n", argv[2]);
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
