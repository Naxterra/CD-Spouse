#include "sj_banter.h"
#include "sj_config.h"
#include "sj_icon_loader.h"
#include "sj_kiss.h"
#include "sj_lang.h"
#include "sj_loadout.h"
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
    REQUIRE(!nax::sj::apply_hub_step_field(cfg, 15, +1));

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
    REQUIRE(st_f.personality == nax::sj::SpousePersonality::Daemoness);
    REQUIRE(st_n.personality == nax::sj::SpousePersonality::Daemoness);
    st_f.personality = nax::sj::SpousePersonality::Fierce;
    st_f.personality_overridden = true;
    st_n.personality = nax::sj::SpousePersonality::Nurturing;
    st_n.personality_overridden = true;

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
    st.personality = nax::sj::SpousePersonality::Nurturing;
    st.personality_overridden = true;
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
    in.dist_to_player_m = 2.0f;
    st.warmth = 0.88f;
    st.mood = 0.82f;
    st.tension = 0.0f;
    st.social_need = 0.70f;
    const auto r2_far = eng.tick(in);
    REQUIRE(r2_far.decision.kind == nax::sj::AutonomousDecisionKind::None);

    in.now_ms = 205000u;
    in.dist_to_player_m = 1.1f;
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

TEST_CASE(civilian_combat_panic_suppression_protects_unarmed_job_spouses_and_allows_armed_fighters) {
    REQUIRE(nax::sj::should_suppress_civilian_combat_panic(true, false));
    REQUIRE(!nax::sj::should_suppress_civilian_combat_panic(true, true));
    REQUIRE(!nax::sj::should_suppress_civilian_combat_panic(false, false));
    REQUIRE(!nax::sj::should_suppress_civilian_combat_panic(false, true));
}

TEST_CASE(fear_detect_reaction_classifier_matches_engine_fear_and_runaway_enums_only) {
    // Verified from CrimsonDesert.exe 0x05F4F3F0 DetectReaction enum table.
    REQUIRE(nax::sj::is_fear_or_runaway_detect_reaction(0x01u)); // Fear
    REQUIRE(nax::sj::is_fear_or_runaway_detect_reaction(0x03u)); // ApproachFearTarget
    REQUIRE(nax::sj::is_fear_or_runaway_detect_reaction(0x17u)); // Runaway
    REQUIRE(nax::sj::is_fear_or_runaway_detect_reaction(0x18u)); // WarningFear
    REQUIRE(nax::sj::is_fear_or_runaway_detect_reaction(0x2Au)); // FearIndirect
    REQUIRE(nax::sj::is_fear_or_runaway_detect_reaction(0x2Bu)); // WarningFearIndirect

    // Non-fear reactions (Battle, Interaction, Ignore, Ally, Attack, MustBattle) must not be misclassified as Fear.
    REQUIRE(!nax::sj::is_fear_or_runaway_detect_reaction(0x00u)); // Battle
    REQUIRE(!nax::sj::is_fear_or_runaway_detect_reaction(0x12u)); // Interaction
    REQUIRE(!nax::sj::is_fear_or_runaway_detect_reaction(0x15u)); // Ignore
    REQUIRE(!nax::sj::is_fear_or_runaway_detect_reaction(0x1Cu)); // Ally
    REQUIRE(!nax::sj::is_fear_or_runaway_detect_reaction(0x20u)); // Attack
    REQUIRE(!nax::sj::is_fear_or_runaway_detect_reaction(0x2Fu)); // MustBattle

    // Hostile combat detect reactions match Battle/Attack/Assassination/MustBattle only.
    REQUIRE(nax::sj::is_hostile_combat_detect_reaction(0x00u));  // Battle
    REQUIRE(nax::sj::is_hostile_combat_detect_reaction(0x1Fu));  // Assassination
    REQUIRE(nax::sj::is_hostile_combat_detect_reaction(0x20u));  // Attack
    REQUIRE(nax::sj::is_hostile_combat_detect_reaction(0x21u));  // AttackReaction
    REQUIRE(nax::sj::is_hostile_combat_detect_reaction(0x2Fu));  // MustBattle
    REQUIRE(!nax::sj::is_hostile_combat_detect_reaction(0x01u)); // Fear
    REQUIRE(!nax::sj::is_hostile_combat_detect_reaction(0x15u)); // Ignore
    REQUIRE(!nax::sj::is_hostile_combat_detect_reaction(0x1Cu)); // Ally

    // Calm DetectReactionInfo scorer rejects invalid keys or any Fear weight and prefers pure zero-reaction entries.
    REQUIRE(nax::sj::score_calm_detect_reaction_candidate(0xFFFFu, false, 0u) == 0u);
    REQUIRE(nax::sj::score_calm_detect_reaction_candidate(12u, true, 0u) == 0u);
    REQUIRE(nax::sj::score_calm_detect_reaction_candidate(5u, false, 0u) >
            nax::sj::score_calm_detect_reaction_candidate(6u, false, 3u));
}

TEST_CASE(hostile_combat_actor_type_filter_accepts_monsters_and_hostile_npcs_while_rejecting_players_and_gimmicks) {
    REQUIRE(!nax::sj::is_valid_hostile_combat_actor_type(0u)); // Invalid
    REQUIRE(!nax::sj::is_valid_hostile_combat_actor_type(1u)); // Player
    REQUIRE(nax::sj::is_valid_hostile_combat_actor_type(2u));  // Monster / Combat NPC
    REQUIRE(nax::sj::is_valid_hostile_combat_actor_type(3u));  // NPC
    REQUIRE(nax::sj::is_valid_hostile_combat_actor_type(4u));  // Monster / Creature
    REQUIRE(!nax::sj::is_valid_hostile_combat_actor_type(7u)); // Gimmick
}

TEST_CASE(witch_four_slot_spellbook_scoring_separates_single_aoe_heal_and_buff_and_excludes_unsafe) {
    REQUIRE(std::strcmp(nax::sj::witch_spell_kind_name(nax::sj::WitchSpellKind::SingleTarget), "SingleTarget") == 0);
    REQUIRE(std::strcmp(nax::sj::witch_spell_kind_name(nax::sj::WitchSpellKind::AoE), "AoE") == 0);
    REQUIRE(std::strcmp(nax::sj::witch_spell_kind_name(nax::sj::WitchSpellKind::Heal), "Heal") == 0);
    REQUIRE(std::strcmp(nax::sj::witch_spell_kind_name(nax::sj::WitchSpellKind::Buff), "Buff") == 0);

    // AoE prefers wide/area elemental skills over single-target bolts.
    REQUIRE(nax::sj::score_witch_aoe_skill(nax::sj::WitchSchool::Wisdom, "Skill_IceTornado") >
            nax::sj::score_witch_aoe_skill(nax::sj::WitchSchool::Wisdom, "Skill_Damian_MpLightning"));
    REQUIRE(nax::sj::score_witch_aoe_skill(nax::sj::WitchSchool::Power, "Skill_FirePillar") >
            nax::sj::score_witch_aoe_skill(nax::sj::WitchSchool::Power, "Skill_FireArrow"));
    REQUIRE(nax::sj::score_witch_aoe_skill(nax::sj::WitchSchool::Goodness, "Skill_WindStorm") > 0);
    REQUIRE(nax::sj::score_witch_aoe_skill(nax::sj::WitchSchool::Modesty, "Skill_AbyssWave") > 0);

    // Heal matches HP recovery skills, prefers non-groggy heals over groggy ones, and rejects unsafe skills.
    REQUIRE(nax::sj::score_witch_heal_skill(nax::sj::WitchSchool::Wisdom, "Active_Groggy_RecoveryHp_10") > 0);
    REQUIRE(nax::sj::score_witch_heal_skill(nax::sj::WitchSchool::Goodness, "Skill_Heal_Party") >
            nax::sj::score_witch_heal_skill(nax::sj::WitchSchool::Goodness, "Active_Groggy_RecoveryHp_10"));
    REQUIRE(nax::sj::score_witch_heal_skill(nax::sj::WitchSchool::Power, "Skill_AbyssHpDrain") == 0);
    REQUIRE(nax::sj::score_witch_heal_skill(nax::sj::WitchSchool::Wisdom, "Skill_MpRecovery") == 0);

    // Buff picks combat buffs/shields separately from healing and offensive shield-throw attacks.
    REQUIRE(nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Power, "Skill_RushAttackBuff") >= 100);
    REQUIRE(nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Wisdom, "Active_IceShield") >= 100);
    REQUIRE(nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Wisdom, "Skill_Damian_ShieldThrow") == 0);
    REQUIRE(nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Wisdom, "Skill_ShieldDash") == 0);
    REQUIRE(nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Goodness, "Skill_Damian_ShieldThrow") == 0);
    REQUIRE(nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Goodness, "Skill_ShieldDash") == 0);
    REQUIRE(nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Modesty, "Skill_Damian_ShieldThrow") == 0);
    REQUIRE(nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Modesty, "Skill_ShieldDash") == 0);
    REQUIRE(nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Goodness, "Active_Groggy_RecoveryHp_10") == 0);
    REQUIRE(nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Goodness, "Active_IceShield") > 0);
    // Real AoE spells beat gimmick/visual-only variants of the same family.
    REQUIRE(nax::sj::score_witch_aoe_skill(nax::sj::WitchSchool::Power, "Skill_FireTornado") >
            nax::sj::score_witch_aoe_skill(nax::sj::WitchSchool::Power, "Gimmick_Active_GoldenStar_FlameTornado"));
}

TEST_CASE(companion_mind_tactical_spell_selector_chooses_heal_buff_aoe_or_single_by_battle_state) {
    nax::sj::WitchSpellContext base{};
    base.has_single_target = true;
    base.has_aoe = true;
    base.has_heal = true;
    base.has_buff = true;
    base.allow_player_blessing = true;
    base.heal_ready = true;
    base.buff_needed = false;
    base.player_hp_ratio = 0.95f;
    base.spouse_hp_ratio = 0.95f;

    // 1. Single enemy with buff already up -> SingleTarget.
    auto ctx = base;
    ctx.personality = nax::sj::SpousePersonality::Analytical;
    ctx.enemy_count = 1u;
    REQUIRE(nax::sj::select_witch_combat_spell(ctx).kind == nax::sj::WitchSpellKind::SingleTarget);

    // 2. Pack of 2+ enemies with buff already up -> AoE.
    ctx = base;
    ctx.personality = nax::sj::SpousePersonality::Analytical;
    ctx.enemy_count = 3u;
    REQUIRE(nax::sj::select_witch_combat_spell(ctx).kind == nax::sj::WitchSpellKind::AoE);

    // 3. Analytical/Guarded Witch opens combat with Buff when buff_needed == true,
    //    whereas Fierce Witch blasts a lone enemy with SingleTarget first.
    ctx = base;
    ctx.personality = nax::sj::SpousePersonality::Analytical;
    ctx.enemy_count = 1u;
    ctx.buff_needed = true;
    REQUIRE(nax::sj::select_witch_combat_spell(ctx).kind == nax::sj::WitchSpellKind::Buff);

    ctx.personality = nax::sj::SpousePersonality::Fierce;
    REQUIRE(nax::sj::select_witch_combat_spell(ctx).kind == nax::sj::WitchSpellKind::SingleTarget);

    // 4. Personality-adapted Heal threshold: Nurturing heals at 70% HP; Fierce stays offensive at 60% and heals at 40%.
    ctx = base;
    ctx.personality = nax::sj::SpousePersonality::Nurturing;
    ctx.enemy_count = 2u;
    ctx.player_hp_ratio = 0.70f;
    auto h1 = nax::sj::select_witch_combat_spell(ctx);
    REQUIRE(h1.kind == nax::sj::WitchSpellKind::Heal && !h1.also_heal_spouse);

    ctx.personality = nax::sj::SpousePersonality::Fierce;
    ctx.player_hp_ratio = 0.60f;
    REQUIRE(nax::sj::select_witch_combat_spell(ctx).kind == nax::sj::WitchSpellKind::AoE);

    ctx.player_hp_ratio = 0.40f;
    ctx.spouse_hp_ratio = 0.45f;
    auto h2 = nax::sj::select_witch_combat_spell(ctx);
    REQUIRE(h2.kind == nax::sj::WitchSpellKind::Heal && h2.also_heal_spouse);

    // 5. Out of combat: healthy -> None, injured -> post-battle Heal.
    ctx = base;
    ctx.personality = nax::sj::SpousePersonality::Analytical;
    ctx.enemy_count = 0u;
    ctx.player_hp_ratio = 0.95f;
    REQUIRE(nax::sj::select_witch_combat_spell(ctx).kind == nax::sj::WitchSpellKind::None);

    ctx.player_hp_ratio = 0.50f;
    REQUIRE(nax::sj::select_witch_combat_spell(ctx).kind == nax::sj::WitchSpellKind::Heal);

    // 6. Out of combat with Heal on cooldown must NOT waste Buff even when prefer_support and buff_needed are true.
    ctx.heal_ready = false;
    ctx.buff_needed = true;
    ctx.prefer_support = true;
    REQUIRE(nax::sj::select_witch_combat_spell(ctx).kind == nax::sj::WitchSpellKind::None);

    // 7. Passive / support-only mode (allow_offense == false) must NEVER fall through to AoE or SingleTarget.
    ctx = base;
    ctx.enemy_count = 3u;
    ctx.allow_offense = false;
    ctx.buff_needed = false;
    ctx.heal_ready = false;
    ctx.prefer_support = true;
    REQUIRE(nax::sj::select_witch_combat_spell(ctx).kind == nax::sj::WitchSpellKind::None);
}

TEST_CASE(detect_reaction_range_probe_catches_vision_mid_far_and_indirect_ranges) {
    // Only all-zero or negative range tuples are inactive.
    REQUIRE(!nax::sj::detect_reaction_entry_has_range(0.0f, 0.0f, 0.0f, 0.0f));
    REQUIRE(!nax::sj::detect_reaction_entry_has_range(-1.0f, 0.0f, -0.5f, 0.0f));
    // Any positive vision (+0x00), mid (+0x0C), far (+0x10), or indirect (+0x20) range must be detected,
    // preventing civilian Fear profiles with indirect=0.0f from being misclassified as calm.
    REQUIRE(nax::sj::detect_reaction_entry_has_range(15.0f, 0.0f, 0.0f, 0.0f));
    REQUIRE(nax::sj::detect_reaction_entry_has_range(0.0f, 10.0f, 0.0f, 0.0f));
    REQUIRE(nax::sj::detect_reaction_entry_has_range(0.0f, 0.0f, 8.0f, 0.0f));
    REQUIRE(nax::sj::detect_reaction_entry_has_range(0.0f, 0.0f, 0.0f, 5.0f));
    // Hostile combat DetectReaction enums include HatefulOverride1..5 while rejecting Fear/Ignore/Warning.
    REQUIRE(nax::sj::is_hostile_combat_detect_reaction(0x00u));
    REQUIRE(nax::sj::is_hostile_combat_detect_reaction(0x36u));
    REQUIRE(nax::sj::is_hostile_combat_detect_reaction(0x3Au));
    REQUIRE(!nax::sj::is_hostile_combat_detect_reaction(0x01u));
    REQUIRE(!nax::sj::is_hostile_combat_detect_reaction(0x15u));
    REQUIRE(!nax::sj::is_hostile_combat_detect_reaction(0x16u));
}

TEST_CASE(witch_buff_and_blessing_reject_melee_guard_and_wrestle_shield_skills) {
    // Live-observed melee shield skill must be rejected completely so Active_IceShield always wins.
    REQUIRE(nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Wisdom, "Skill_Oongka_ShieldJustGuard_Wrestle") == 0);
    REQUIRE(nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Goodness, "Skill_Oongka_ShieldJustGuard_Wrestle") == 0);
    REQUIRE(nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Modesty, "Skill_Oongka_ShieldJustGuard_Wrestle") == 0);
    REQUIRE(nax::sj::score_witch_blessing_skill(nax::sj::WitchSchool::Wisdom, "Skill_Oongka_ShieldJustGuard_Wrestle") == 0);
    REQUIRE(nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Wisdom, "Skill_ShieldParry") == 0);
    REQUIRE(nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Wisdom, "Skill_ShieldBlock") == 0);
    REQUIRE(nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Goodness, "Active_GuardBuff") > 0);
    // Active_IceShield must beat any generic shield skill by more than the +25 effect bonus.
    const int ice_score = nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Wisdom, "Active_IceShield");
    const int generic_shield = nax::sj::score_witch_buff_skill(nax::sj::WitchSchool::Wisdom, "Active_MagicShield");
    REQUIRE(ice_score >= generic_shield + 30);
}

TEST_CASE(custom_equip_item_list_packs_deduplicated_64_byte_entries_for_char_info_298) {
    const uint16_t raw_ids[nax::sj::kMaxCustomEquipItems] = {412u, nax::sj::kInvalidIndex16, 412u, 905u};
    nax::sj::CharacterEquipmentData out[nax::sj::kMaxCustomEquipItems]{};
    const uint32_t count = nax::sj::build_custom_equip_item_list(raw_ids, out);
    REQUIRE(count == 2u);
    REQUIRE(out[0].equip_item_idx == 412u);
    REQUIRE(out[0].equip_drop_set_idx == nax::sj::kInvalidIndex16);
    REQUIRE(out[1].equip_item_idx == 905u);
    REQUIRE(out[1].equip_drop_set_idx == nax::sj::kInvalidIndex16);
    REQUIRE(out[2].equip_item_idx == nax::sj::kInvalidIndex16);
    REQUIRE(out[3].equip_item_idx == nax::sj::kInvalidIndex16);

    const uint16_t empty_ids[nax::sj::kMaxCustomEquipItems] = {
        nax::sj::kInvalidIndex16, nax::sj::kInvalidIndex16, nax::sj::kInvalidIndex16, nax::sj::kInvalidIndex16
    };
    REQUIRE(nax::sj::build_custom_equip_item_list(empty_ids, out) == 0u);
}

TEST_CASE(select_witch_combat_equip_fields_unarmed_armed_and_restore_preserve_witch_ref_and_backup) {
    nax::sj::WitchCombatEquipFields orig{};
    orig.socket_84 = 0x0002u;
    orig.equip_info_9e = 0x0010u;
    orig.weapon_type_260 = 0xFFFFu;
    orig.equip_list_298_ptr = 0ull;
    orig.equip_list_2a0_cnt = 0ull;

    nax::sj::WitchCombatEquipFields ref_witch{};
    ref_witch.socket_84 = 0x001Au;
    ref_witch.equip_info_9e = 0x0005u;
    ref_witch.weapon_type_260 = 16u;
    ref_witch.equip_list_298_ptr = 0x12340000ull;
    ref_witch.equip_list_2a0_cnt = 2ull | (2ull << 32);

    // 1. Unarmed Witch combat enabled -> clones Witch idx=9's 2 native items + +0x84/+0x9E/+0x260.
    const auto unarmed = nax::sj::select_witch_combat_equip_fields(
        true, orig, ref_witch, false, 0ull, 0ull);
    REQUIRE(unarmed.socket_84 == 0x001Au);
    REQUIRE(unarmed.equip_info_9e == 0x0005u);
    REQUIRE(unarmed.weapon_type_260 == 16u);
    REQUIRE(unarmed.equip_list_298_ptr == ref_witch.equip_list_298_ptr);
    REQUIRE(unarmed.equip_list_2a0_cnt == ref_witch.equip_list_2a0_cnt);

    // 2. Armed Witch with custom Gear (including custom weapon) -> uses merged +0x298 and ALWAYS keeps Witch idx=9's +0x84/+0x9E/+0x260.
    const uint64_t custom_ptr = 0x56780000ull;
    const uint64_t custom_cnt = 3ull | (4ull << 32);
    const auto armed = nax::sj::select_witch_combat_equip_fields(
        true, orig, ref_witch, true, custom_ptr, custom_cnt);
    REQUIRE(armed.socket_84 == 0x001Au);
    REQUIRE(armed.equip_info_9e == 0x0005u);
    REQUIRE(armed.weapon_type_260 == 16u);
    REQUIRE(armed.equip_list_298_ptr == custom_ptr);
    REQUIRE(armed.equip_list_2a0_cnt == custom_cnt);

    // 3. Partial ref_witch (invalid +0x84) -> falls back per-field to orig_backup without losing valid ref_witch fields.
    nax::sj::WitchCombatEquipFields partial_ref = ref_witch;
    partial_ref.socket_84 = nax::sj::kInvalidIndex16;
    const auto armed_partial = nax::sj::select_witch_combat_equip_fields(
        true, orig, partial_ref, true, custom_ptr, custom_cnt);
    REQUIRE(armed_partial.socket_84 == 0x0002u);
    REQUIRE(armed_partial.equip_info_9e == 0x0005u);
    REQUIRE(armed_partial.weapon_type_260 == 16u);

    // 4. Passive / disabled -> restores orig_backup verbatim regardless of custom gear.
    const auto restored = nax::sj::select_witch_combat_equip_fields(
        false, orig, ref_witch, true, custom_ptr, custom_cnt);
    REQUIRE(restored == orig);
}

TEST_CASE(should_override_zero_weapon_index_sv_preserves_nonzero_and_waits_for_reinit) {
    // Before vtable[+0x80] reinit: never override.
    REQUIRE(!nax::sj::should_override_zero_weapon_index_sv(false, true, 0));
    // After reinit, if _weaponIndex was not found: do not override.
    REQUIRE(!nax::sj::should_override_zero_weapon_index_sv(true, false, 0));
    // After reinit, if vtable[+0x80] populated a non-zero _weaponIndex: preserve it.
    REQUIRE(!nax::sj::should_override_zero_weapon_index_sv(true, true, 1));
    REQUIRE(!nax::sj::should_override_zero_weapon_index_sv(true, true, 3));
    REQUIRE(!nax::sj::should_override_zero_weapon_index_sv(true, true, -1));
    // After reinit, if _weaponIndex is still 0: override.
    REQUIRE(nax::sj::should_override_zero_weapon_index_sv(true, true, 0));
}

TEST_CASE(merge_witch_native_and_custom_equip_items_preserves_native_weapons_with_nonweapon_gear) {
    nax::sj::CharacterEquipmentData native_w9[2]{};
    native_w9[0].equip_item_idx = 501u;
    native_w9[1].equip_item_idx = 502u;

    nax::sj::CharacterEquipmentData custom_gear[3]{};
    custom_gear[0].equip_item_idx = 900u; // Armor
    custom_gear[1].equip_item_idx = 502u; // Duplicate of native[1] -> deduplicated
    custom_gear[2].equip_item_idx = 901u; // Accessory

    nax::sj::CharacterEquipmentData merged[nax::sj::kMaxCustomEquipItems]{};
    const uint32_t cnt = nax::sj::merge_witch_native_and_custom_equip_items(
        native_w9, 2u, custom_gear, 3u, merged);
    REQUIRE(cnt == 4u);
    REQUIRE(merged[0].equip_item_idx == 501u);
    REQUIRE(merged[1].equip_item_idx == 502u);
    REQUIRE(merged[2].equip_item_idx == 900u);
    REQUIRE(merged[3].equip_item_idx == 901u);

    // Overflow beyond 4 items is safely capped without losing native weapons.
    nax::sj::CharacterEquipmentData extra_custom[3]{};
    extra_custom[0].equip_item_idx = 910u;
    extra_custom[1].equip_item_idx = 911u;
    extra_custom[2].equip_item_idx = 912u;
    const uint32_t capped_cnt = nax::sj::merge_witch_native_and_custom_equip_items(
        native_w9, 2u, extra_custom, 3u, merged);
    REQUIRE(capped_cnt == 4u);
    REQUIRE(merged[0].equip_item_idx == 501u);
    REQUIRE(merged[1].equip_item_idx == 502u);
    REQUIRE(merged[2].equip_item_idx == 910u);
    REQUIRE(merged[3].equip_item_idx == 911u);

    // Null native list falls back cleanly to custom items only.
    const uint32_t custom_only = nax::sj::merge_witch_native_and_custom_equip_items(
        nullptr, 0u, custom_gear, 1u, merged);
    REQUIRE(custom_only == 1u);
    REQUIRE(merged[0].equip_item_idx == 900u);
    REQUIRE(merged[1].equip_item_idx == nax::sj::kInvalidIndex16);
}

TEST_CASE(witch_offense_spell_usable_suppresses_zero_dmg_unless_explicit_override_and_keeps_support_active) {
    // Auto-discovered dmg==0 offense skills must never be dispatched via fn_apply_self_skill.
    REQUIRE(!nax::sj::is_witch_offense_spell_usable(42u, 0, false));
    REQUIRE(!nax::sj::is_witch_offense_spell_usable(42u, -10, false));
    REQUIRE(!nax::sj::is_witch_offense_spell_usable(nax::sj::kInvalidIndex16, 250, true));
    // Positive HP damage or explicit user INI override remain usable.
    REQUIRE(nax::sj::is_witch_offense_spell_usable(42u, 250, false));
    REQUIRE(nax::sj::is_witch_offense_spell_usable(42u, 0, true));

    // When both SingleTarget and AoE are suppressed (dmg==0, non-override), Heal and Buff still work cleanly.
    nax::sj::WitchSpellContext ctx{};
    ctx.personality = nax::sj::SpousePersonality::Fierce;
    ctx.emotion = nax::sj::SpouseEmotion::Calm;
    ctx.enemy_count = 2u;
    ctx.player_hp_ratio = 0.95f;
    ctx.spouse_hp_ratio = 0.95f;
    ctx.has_single_target = nax::sj::is_witch_offense_spell_usable(42u, 0, false);
    ctx.has_aoe = nax::sj::is_witch_offense_spell_usable(43u, 0, false);
    ctx.has_heal = true;
    ctx.has_buff = true;
    ctx.allow_offense = true;
    ctx.allow_player_blessing = true;
    ctx.heal_ready = true;
    ctx.buff_needed = true;
    REQUIRE(nax::sj::select_witch_combat_spell(ctx).kind == nax::sj::WitchSpellKind::Buff);

    ctx.buff_needed = false;
    REQUIRE(nax::sj::select_witch_combat_spell(ctx).kind == nax::sj::WitchSpellKind::None);

    ctx.player_hp_ratio = 0.40f;
    REQUIRE(nax::sj::select_witch_combat_spell(ctx).kind == nax::sj::WitchSpellKind::Heal);
}

TEST_CASE(buff_level_desc_layout_empty_and_active_clamps_zero_start_tick) {
    static_assert(sizeof(nax::sj::BuffLevelDesc) == 0x28u, "BuffLevelDesc size must be 0x28");
    static_assert(offsetof(nax::sj::BuffLevelDesc, start_tick) == 0x00u, "start_tick offset");
    static_assert(offsetof(nax::sj::BuffLevelDesc, end_tick) == 0x08u, "end_tick offset");
    static_assert(offsetof(nax::sj::BuffLevelDesc, level) == 0x10u, "level offset");
    static_assert(offsetof(nax::sj::BuffLevelDesc, unique_id) == 0x14u, "unique_id offset");
    static_assert(offsetof(nax::sj::BuffLevelDesc, reserved_18) == 0x18u, "reserved_18 offset");
    static_assert(offsetof(nax::sj::BuffLevelDesc, skill_id) == 0x1Cu, "skill_id offset");
    static_assert(offsetof(nax::sj::BuffLevelDesc, flags) == 0x20u, "flags offset");
    static_assert(offsetof(nax::sj::BuffLevelDesc, pad) == 0x21u, "pad offset");
    REQUIRE(sizeof(nax::sj::BuffLevelDesc) == 0x28u);

    const auto empty_d = nax::sj::make_empty_buff_level_desc();
    REQUIRE(empty_d.start_tick == 0ull);
    REQUIRE(empty_d.end_tick == 0ull);
    REQUIRE(empty_d.level == 0u);
    REQUIRE(empty_d.unique_id == 0xFFFFFFFFu);
    REQUIRE(empty_d.reserved_18 == 0u);
    REQUIRE(empty_d.skill_id == 0u);
    REQUIRE(empty_d.flags == 2u);
    for (uint8_t b : empty_d.pad) {
        REQUIRE(b == 0u);
    }

    // Zero tick must be clamped to >= 1 so stacking mode 4 never skips the active descriptor.
    const auto active_zero = nax::sj::make_active_buff_level_desc(
        0ull,
        nax::sj::kBuffLevelDetectReactionBattle,
        nax::sj::kModBuffLevelUniqueIdDetectReaction);
    REQUIRE(active_zero.start_tick == 1ull);
    REQUIRE(active_zero.end_tick == 0ull);
    REQUIRE(active_zero.level == 4u);
    REQUIRE(active_zero.unique_id == 0x534A0001u);
    REQUIRE(active_zero.reserved_18 == 0u);
    REQUIRE(active_zero.skill_id == 0u);
    REQUIRE(active_zero.flags == 0u);
    for (uint8_t b : active_zero.pad) {
        REQUIRE(b == 0u);
    }

    // Non-zero server ticks are preserved verbatim.
    const auto active_tick = nax::sj::make_active_buff_level_desc(
        987654321ull,
        nax::sj::kBuffLevelBattleOrderMelee,
        nax::sj::kModBuffLevelUniqueIdBattleOrder);
    REQUIRE(active_tick.start_tick == 987654321ull);
    REQUIRE(active_tick.end_tick == 0ull);
    REQUIRE(active_tick.level == 1u);
    REQUIRE(active_tick.unique_id == 0x534A0002u);
    REQUIRE(active_tick.flags == 0u);
}

TEST_CASE(witch_combat_anim_evaluates_stance_fade_cast_phases_and_finger_splay) {
    // 1. Out of combat with no active cast -> all weights stay zero.
    const auto idle = nax::sj::evaluate_witch_combat_anim(false, 0ull, 0ull, false, 0ull, 1850u, 10000ull);
    REQUIRE(idle.stance_env == 0.0f);
    REQUIRE(idle.cast_env == 0.0f);
    REQUIRE(idle.finger_angle == 0.0f);

    // 2. Entering combat smoothly ramps stance_env from 0 to 1 over 450ms with softly curled fingers.
    const auto st_mid = nax::sj::evaluate_witch_combat_anim(true, 10000ull, 0ull, false, 0ull, 1850u, 10225ull);
    REQUIRE(st_mid.stance_env > 0.40f && st_mid.stance_env < 0.60f);
    REQUIRE(st_mid.finger_angle < -0.05f);
    const auto st_full = nax::sj::evaluate_witch_combat_anim(true, 10000ull, 0ull, false, 0ull, 1850u, 10600ull);
    REQUIRE(st_full.stance_env > 0.99f);
    REQUIRE(st_full.cast_env == 0.0f);

    // 3. Active cast across all 5 styles produces distinct, bounded full-body kinematics and curl-to-splay fingers.
    const auto nova_gather = nax::sj::evaluate_witch_combat_anim(
        true, 10000ull, 0ull, true, 11000ull, 2000u, 11520ull, nax::sj::WitchCastStyle::TempestNova);
    REQUIRE(nova_gather.cast_env > 0.95f);
    REQUIRE(nova_gather.gather > 0.85f);
    REQUIRE(nova_gather.r_finger_angle < -0.35f);

    const auto nova_release = nax::sj::evaluate_witch_combat_anim(
        true, 10000ull, 0ull, true, 11000ull, 2000u, 12200ull, nax::sj::WitchCastStyle::TempestNova);
    REQUIRE(nova_release.cast_env > 0.95f);
    REQUIRE(nova_release.release > 0.95f);
    REQUIRE(nova_release.root_fwd_m > 0.08f);
    REQUIRE(nova_release.r_hand_fwd >= 0.46f && nova_release.r_hand_fwd <= 0.56f);
    REQUIRE(nova_release.r_finger_angle > 0.12f);

    // ArcaneLance twists torso right on wind-up then whips left and forward on release without arm hyperextension.
    const auto lance_coil = nax::sj::evaluate_witch_combat_anim(
        true, 10000ull, 0ull, true, 11000ull, 1850u, 11480ull, nax::sj::WitchCastStyle::ArcaneLance);
    const auto lance_snap = nax::sj::evaluate_witch_combat_anim(
        true, 10000ull, 0ull, true, 11000ull, 1850u, 12050ull, nax::sj::WitchCastStyle::ArcaneLance);
    REQUIRE(lance_coil.torso_yaw_rad < -0.35f);
    REQUIRE(lance_snap.torso_yaw_rad > 0.18f);
    REQUIRE(lance_snap.r_hand_fwd >= 0.45f && lance_snap.r_hand_fwd <= 0.56f);

    // SkyCall lifts BOTH hands overhead and tilts head skyward during invocation, then sweeps both down-forward.
    const auto sky_up = nax::sj::evaluate_witch_combat_anim(
        true, 10000ull, 0ull, true, 11000ull, 2200u, 11650ull, nax::sj::WitchCastStyle::SkyCall);
    const auto sky_slam = nax::sj::evaluate_witch_combat_anim(
        true, 10000ull, 0ull, true, 11000ull, 2200u, 12450ull, nax::sj::WitchCastStyle::SkyCall);
    REQUIRE(sky_up.l_hand_up > 0.42f && sky_up.r_hand_up > 0.42f);
    REQUIRE(sky_up.head_pitch_rad > 0.16f);
    REQUIRE(sky_slam.l_hand_fwd >= 0.45f && sky_slam.r_hand_fwd >= 0.45f &&
            sky_slam.l_hand_fwd <= 0.56f && sky_slam.r_hand_fwd <= 0.56f &&
            sky_slam.l_hand_up < 0.20f && sky_slam.r_hand_up < 0.20f);

    // DualBarrage fires left hand on Beat 1 then right hand on Beat 2 with opposite torso twists.
    const auto dual_b1 = nax::sj::evaluate_witch_combat_anim(
        true, 10000ull, 0ull, true, 11000ull, 2100u, 11580ull, nax::sj::WitchCastStyle::DualBarrage);
    const auto dual_b2 = nax::sj::evaluate_witch_combat_anim(
        true, 10000ull, 0ull, true, 11000ull, 2100u, 12420ull, nax::sj::WitchCastStyle::DualBarrage);
    REQUIRE(dual_b1.l_hand_fwd >= 0.45f && dual_b1.torso_yaw_rad < -0.20f);
    REQUIRE(dual_b2.r_hand_fwd >= 0.45f && dual_b2.torso_yaw_rad > 0.20f);

    // RadiantBlessing stays grounded and opens both palms forward cleanly.
    const auto bless = nax::sj::evaluate_witch_combat_anim(
        true, 10000ull, 0ull, true, 11000ull, 1950u, 12150ull, nax::sj::WitchCastStyle::RadiantBlessing);
    REQUIRE(bless.l_hand_fwd > 0.25f && bless.r_hand_fwd > 0.25f);
    REQUIRE(bless.root_up_m <= 0.05f);
    REQUIRE(bless.l_finger_angle > 0.08f && bless.r_finger_angle > 0.08f);

    // 4. Cast expires cleanly at duration_ms while stance remains active; exiting combat fades stance back to zero.
    const auto post_cast = nax::sj::evaluate_witch_combat_anim(true, 10000ull, 0ull, true, 11000ull, 2000u, 13050ull);
    REQUIRE(post_cast.cast_env == 0.0f);
    REQUIRE(post_cast.stance_env > 0.99f);

    const auto fading_out = nax::sj::evaluate_witch_combat_anim(false, 10000ull, 14000ull, false, 0ull, 0u, 14275ull);
    REQUIRE(fading_out.stance_env > 0.40f && fading_out.stance_env < 0.60f);
    const auto done_out = nax::sj::evaluate_witch_combat_anim(false, 10000ull, 14000ull, false, 0ull, 0u, 14700ull);
    REQUIRE(done_out.stance_env == 0.0f);

    // 5. Rejects degenerate short durations (< 400ms).
    const auto bad_dur = nax::sj::evaluate_witch_combat_anim(false, 0ull, 0ull, true, 15000ull, 200u, 15100ull);
    REQUIRE(bad_dur.cast_env == 0.0f);
}

TEST_CASE(witch_spell_vfx_keys_and_four_stage_timing_cover_all_schools) {
    // 1. Every Witch school + Heal/Buff resolves valid native EffectInfo keys and bounded scales.
    for (const auto school : {nax::sj::WitchSchool::Power, nax::sj::WitchSchool::Wisdom,
                              nax::sj::WitchSchool::Goodness, nax::sj::WitchSchool::Modesty}) {
        const auto single = nax::sj::select_witch_vfx_keys_for_school(school, nax::sj::WitchSpellKind::SingleTarget, 0u);
        const auto aoe = nax::sj::select_witch_vfx_keys_for_school(school, nax::sj::WitchSpellKind::AoE, 1u);
        REQUIRE(single.conjure_key >= 1000000u && single.projectile_key >= 1000000u && single.impact_key >= 1000000u);
        REQUIRE(aoe.conjure_key >= 1000000u && aoe.projectile_key >= 1000000u && aoe.impact_key >= 1000000u);
        REQUIRE(aoe.impact_scale >= single.impact_scale);
    }
    // Wisdom alternates cleanly between Lightning (SingleTarget variant 0) and Frost (AoE / variant 1).
    const auto wis_bolt = nax::sj::select_witch_vfx_keys_for_school(nax::sj::WitchSchool::Wisdom, nax::sj::WitchSpellKind::SingleTarget, 0u);
    const auto wis_ice = nax::sj::select_witch_vfx_keys_for_school(nax::sj::WitchSchool::Wisdom, nax::sj::WitchSpellKind::AoE, 0u);
    REQUIRE(wis_bolt.projectile_key != wis_ice.projectile_key);
    REQUIRE(wis_bolt.impact_key != wis_ice.impact_key);

    const auto heal = nax::sj::select_witch_vfx_keys_for_school(nax::sj::WitchSchool::Wisdom, nax::sj::WitchSpellKind::Heal, 0u);
    const auto buff = nax::sj::select_witch_vfx_keys_for_school(nax::sj::WitchSchool::Goodness, nax::sj::WitchSpellKind::Buff, 0u);
    REQUIRE(heal.conjure_key == 1000523u);
    REQUIRE(heal.impact_key == 1000523u);
    REQUIRE(buff.conjure_key == 1000523u && buff.projectile_key == 1000523u && buff.impact_key == 1000523u);

    // No Witch school or support spell may emit infinite looping aura/charge/tornado/projectile effects
    // (1000578, 1002057, 1001990, 1002031, 1001039, 1001080, 1001294, 1001421, 1000463).
    auto is_forbidden_loop_vfx = [](uint32_t k) {
        return k == 1000578u || k == 1002057u || k == 1001990u || k == 1002031u ||
               k == 1001039u || k == 1001080u || k == 1001294u || k == 1001421u || k == 1000463u;
    };
    for (const auto school : {nax::sj::WitchSchool::Power, nax::sj::WitchSchool::Wisdom,
                              nax::sj::WitchSchool::Goodness, nax::sj::WitchSchool::Modesty}) {
        for (const auto kind : {nax::sj::WitchSpellKind::SingleTarget, nax::sj::WitchSpellKind::AoE,
                                nax::sj::WitchSpellKind::Heal, nax::sj::WitchSpellKind::Buff}) {
            for (uint32_t v = 0u; v < 2u; ++v) {
                const auto fx = nax::sj::select_witch_vfx_keys_for_school(school, kind, v);
                REQUIRE(!is_forbidden_loop_vfx(fx.conjure_key));
                REQUIRE(!is_forbidden_loop_vfx(fx.conjure_secondary_key));
                REQUIRE(!is_forbidden_loop_vfx(fx.projectile_key));
                REQUIRE(!is_forbidden_loop_vfx(fx.impact_key));
                REQUIRE(!is_forbidden_loop_vfx(fx.impact_secondary_key));
            }
        }
    }

    // 2. Travel duration clamps cleanly for degenerate, close, mid, and far ranges.
    REQUIRE(nax::sj::compute_witch_spell_travel_ms(-5.0f) == 320u);
    REQUIRE(nax::sj::compute_witch_spell_travel_ms(2.0f) == 280u);
    REQUIRE(nax::sj::compute_witch_spell_travel_ms(12.0f) >= 700u && nax::sj::compute_witch_spell_travel_ms(12.0f) <= 850u);
    REQUIRE(nax::sj::compute_witch_spell_travel_ms(60.0f) == 950u);

    // 3. Four-stage progression: Prepare -> Release -> Travel (parabolic peak at u=0.5) -> Impact -> Done.
    const uint64_t t0 = 50000ull;
    const auto s_prep0 = nax::sj::evaluate_witch_spell_timing(t0, 750u, 500u, t0 + 30ull, 0.40f);
    REQUIRE(s_prep0.stage == nax::sj::WitchSpellStage::Prepare);
    REQUIRE(!s_prep0.should_conjure && !s_prep0.should_launch && !s_prep0.should_impact);

    const auto s_prep1 = nax::sj::evaluate_witch_spell_timing(t0, 750u, 500u, t0 + 400ull, 0.40f);
    REQUIRE(s_prep1.stage == nax::sj::WitchSpellStage::Prepare);
    REQUIRE(s_prep1.should_conjure && !s_prep1.should_launch && !s_prep1.should_impact);

    const auto s_rel = nax::sj::evaluate_witch_spell_timing(t0, 750u, 500u, t0 + 770ull, 0.40f);
    REQUIRE(s_rel.stage == nax::sj::WitchSpellStage::Release);
    REQUIRE(s_rel.should_launch && !s_rel.should_impact);

    const auto s_mid = nax::sj::evaluate_witch_spell_timing(t0, 750u, 500u, t0 + 1000ull, 0.40f);
    REQUIRE(s_mid.stage == nax::sj::WitchSpellStage::Travel);
    REQUIRE(s_mid.travel_u > 0.49f && s_mid.travel_u < 0.51f);
    REQUIRE(s_mid.arc_offset_y_m > 0.39f && s_mid.arc_offset_y_m < 0.41f);
    REQUIRE(s_mid.should_launch && !s_mid.should_impact);

    const auto s_imp = nax::sj::evaluate_witch_spell_timing(t0, 750u, 500u, t0 + 1300ull, 0.40f);
    REQUIRE(s_imp.stage == nax::sj::WitchSpellStage::Impact);
    REQUIRE(s_imp.should_impact && s_imp.travel_u == 1.0f);

    const auto s_done = nax::sj::evaluate_witch_spell_timing(t0, 750u, 500u, t0 + 2100ull, 0.40f);
    REQUIRE(s_done.stage == nax::sj::WitchSpellStage::Done);
    REQUIRE(s_done.total_anim_ms >= 1850u);

    // 4. Long-range release_ms alignment ensures Hadouken palms finish snapping forward right at elapsed == prepare_ms.
    const auto long_ev = nax::sj::evaluate_witch_spell_timing(t0, 750u, 950u, t0 + 750ull, 0.35f);
    const auto long_pose = nax::sj::evaluate_witch_combat_anim(
        true, t0 - 1000ull, 0ull, true, t0, long_ev.total_anim_ms, t0 + 750ull,
        nax::sj::WitchCastStyle::ArcaneLance, 750u);
    REQUIRE(long_pose.release > 0.99f);
    REQUIRE(long_pose.l_hand_fwd >= 0.46f && long_pose.l_hand_fwd <= 0.56f &&
            long_pose.r_hand_fwd >= 0.46f && long_pose.r_hand_fwd <= 0.56f);
}

TEST_CASE(spouse_catchup_warp_triggers_fast_in_combat_and_blocks_unsafe_states) {
    nax::sj::SpouseCatchUpWarpInput base{};
    base.spouse_following = true;
    base.spouse_spawned = true;
    base.spouse_client_loaded = true;
    base.distance_m = 45.0f;
    base.far_since_ms = 10000u;
    base.now_ms = 12000u;

    // 1. Safe exploring catch-up (>22m for >=800ms) warps, then throttles for 2500ms.
    auto ev = nax::sj::evaluate_spouse_catchup_warp(base);
    REQUIRE(ev.is_far && ev.should_warp);

    auto throttled = base;
    throttled.last_warp_ms = 10000u;
    throttled.now_ms = 12000u; // 2000ms < 2500ms exploring throttle
    ev = nax::sj::evaluate_spouse_catchup_warp(throttled);
    REQUIRE(ev.is_far && !ev.should_warp);

    // 2. Combat catch-up triggers at >18m after only 400ms dwell, with faster 1800ms combat throttle.
    auto combat = base;
    combat.in_combat = true;
    combat.distance_m = 22.0f;
    combat.far_since_ms = 10000u;
    combat.now_ms = 10300u; // 300ms < 400ms
    ev = nax::sj::evaluate_spouse_catchup_warp(combat);
    REQUIRE(ev.is_far && !ev.should_warp);

    combat.now_ms = 10450u; // 450ms >= 400ms
    ev = nax::sj::evaluate_spouse_catchup_warp(combat);
    REQUIRE(ev.is_far && ev.should_warp);

    combat.last_warp_ms = 8500u; // 1950ms >= 1800ms combat throttle
    ev = nax::sj::evaluate_spouse_catchup_warp(combat);
    REQUIRE(ev.is_far && ev.should_warp);

    // 3. Unloaded spouse in combat warps after 400ms dwell.
    auto unloaded = base;
    unloaded.spouse_client_loaded = false;
    unloaded.in_combat = true;
    unloaded.distance_m = 0.0f;
    unloaded.far_since_ms = 10000u;
    unloaded.now_ms = 10450u;
    ev = nax::sj::evaluate_spouse_catchup_warp(unloaded);
    REQUIRE(ev.is_far && ev.should_warp);

    // 4. Close spouse or blocked states (not following, mounted, cutscene, kiss, NaN distance) never warp.
    auto close = base;
    close.distance_m = 18.0f;
    close.in_combat = true;
    ev = nax::sj::evaluate_spouse_catchup_warp(close);
    REQUIRE(!ev.is_far && !ev.should_warp);

    auto mounted = base;
    mounted.player_mounted = true;
    ev = nax::sj::evaluate_spouse_catchup_warp(mounted);
    REQUIRE(!ev.is_far && !ev.should_warp);

    auto not_following = base;
    not_following.spouse_following = false;
    ev = nax::sj::evaluate_spouse_catchup_warp(not_following);
    REQUIRE(!ev.is_far && !ev.should_warp);

    auto cs = base;
    cs.cutscene_suppressed = true;
    ev = nax::sj::evaluate_spouse_catchup_warp(cs);
    REQUIRE(!ev.is_far && !ev.should_warp);

    auto kiss = base;
    kiss.kiss_active = true;
    ev = nax::sj::evaluate_spouse_catchup_warp(kiss);
    REQUIRE(!ev.is_far && !ev.should_warp);

    auto bad_dist = base;
    bad_dist.distance_m = std::numeric_limits<float>::quiet_NaN();
    ev = nax::sj::evaluate_spouse_catchup_warp(bad_dist);
    REQUIRE(!ev.is_far && !ev.should_warp);
}

TEST_CASE(spouse_catchup_warp_ignores_post_summon_grace_and_sector_desync_distances) {
    nax::sj::SpouseCatchUpWarpInput in{};
    in.spouse_following = true;
    in.spouse_spawned = true;
    in.spouse_client_loaded = true;
    in.in_combat = true;
    in.distance_m = 46.5f;
    in.far_since_ms = 10000u;
    in.last_summon_ms = 9000u;
    in.now_ms = 12000u; // 3000ms after summon (< 6000ms settle grace)

    auto ev = nax::sj::evaluate_spouse_catchup_warp(in);
    REQUIRE(!ev.is_far && !ev.should_warp);

    // Past the 6000ms grace, a sane loaded distance triggers normally.
    in.now_ms = 15500u;
    ev = nax::sj::evaluate_spouse_catchup_warp(in);
    REQUIRE(ev.is_far && ev.should_warp);

    // Loaded client actor reporting > 1000m (sector-origin desync, e.g. 4607.7m / 9885m / 11319.8m) must never trigger warp or despawn.
    in.distance_m = 4607.7f;
    ev = nax::sj::evaluate_spouse_catchup_warp(in);
    REQUIRE(!ev.is_far && !ev.should_warp);

    in.distance_m = 11319.8f;
    ev = nax::sj::evaluate_spouse_catchup_warp(in);
    REQUIRE(!ev.is_far && !ev.should_warp);

    // Real cross-region fast travel unloads the client actor (spouse_client_loaded == false), which triggers catch-up cleanly.
    in.spouse_client_loaded = false;
    in.distance_m = -1.0f;
    ev = nax::sj::evaluate_spouse_catchup_warp(in);
    REQUIRE(ev.is_far && ev.should_warp);
    in.spouse_client_loaded = true;

    // Loaded client actor with uninitialized negative sentinel distance (-1.0m) must also be ignored.
    in.distance_m = -1.0f;
    ev = nax::sj::evaluate_spouse_catchup_warp(in);
    REQUIRE(!ev.is_far && !ev.should_warp);
}

TEST_CASE(normalize_sector_world_offset_wraps_1000m_sector_boundaries_cleanly) {
    float ox = 0.0f, oy = 0.0f, oz = 0.0f;
    int16_t osx = 0, osz = 0;

    // Same-sector small offset stays inside sector 5.
    nax::sj::normalize_sector_world_offset(250.0f, 12.0f, -40.0f, 5, -3, 1.4f, 0.15f, -0.5f, ox, oy, oz, osx, osz);
    REQUIRE(osx == 5 && osz == -3);
    REQUIRE(std::fabs(ox - 251.4f) < 1e-3f && std::fabs(oy - 12.15f) < 1e-3f && std::fabs(oz - (-40.5f)) < 1e-3f);

    // Crossing +1000m boundary increments sector_x cleanly and wraps local X.
    nax::sj::normalize_sector_world_offset(999.2f, 10.0f, -999.4f, 4, -2, 1.4f, 0.0f, -1.2f, ox, oy, oz, osx, osz);
    REQUIRE(osx == 5 && osz == -3);
    REQUIRE(std::fabs(ox - 0.6f) < 1e-3f && std::fabs(oz - (-0.6f)) < 1e-3f);
}

TEST_CASE(live_spell_target_update_rejects_dead_actor_origin_reset_and_huge_jumps) {
    // Normal enemy movement (3m) is accepted.
    REQUIRE(nax::sj::should_accept_live_spell_target_update(5120.0f, 34.0f, -8120.0f, 5122.5f, 34.2f, -8121.0f));
    // Dead-actor (0, 1.15, 0) origin reset from 9.6km away is rejected.
    REQUIRE(!nax::sj::should_accept_live_spell_target_update(5120.0f, 34.0f, -8120.0f, 0.0f, 1.15f, 0.0f));
    // Sudden 60m teleport jump mid-flight is rejected.
    REQUIRE(!nax::sj::should_accept_live_spell_target_update(5120.0f, 34.0f, -8120.0f, 5185.0f, 34.0f, -8120.0f));
    // Non-finite coordinates are rejected.
    REQUIRE(!nax::sj::should_accept_live_spell_target_update(10.0f, 1.0f, 10.0f, std::numeric_limits<float>::quiet_NaN(), 1.0f, 10.0f));
}

TEST_CASE(witch_cast_anim_all_styles_two_handed_in_front_of_chest) {
    const nax::sj::WitchCastStyle styles[] = {
        nax::sj::WitchCastStyle::ArcaneLance,
        nax::sj::WitchCastStyle::TempestNova,
        nax::sj::WitchCastStyle::SkyCall,
        nax::sj::WitchCastStyle::DualBarrage,
        nax::sj::WitchCastStyle::RadiantBlessing,
    };
    const uint64_t t0 = 50000ull;
    const uint32_t dur_ms = 2000u;
    for (const auto style : styles) {
        // Sample across the full active Prepare + Release window (t = 0.16..0.78) without idle stance lock.
        for (uint32_t elapsed = 320u; elapsed <= 1560u; elapsed += 80u) {
            const auto w = nax::sj::evaluate_witch_combat_anim(
                false, 0ull, 0ull, true, t0, dur_ms, t0 + elapsed, style, 800u);
            REQUIRE(w.cast_env > 0.99f);
            REQUIRE(w.l_arm_w >= 0.90f && w.r_arm_w >= 0.90f);
            REQUIRE(w.l_hand_fwd >= 0.20f && w.r_hand_fwd >= 0.20f);
        }
    }
    // Verify SkyCall levitates & raises BOTH palms overhead during Prepare and slams downward-forward on Release.
    const auto sky_prep = nax::sj::evaluate_witch_combat_anim(
        false, 0ull, 0ull, true, t0, dur_ms, t0 + 450u, nax::sj::WitchCastStyle::SkyCall, 800u);
    REQUIRE(sky_prep.root_up_m >= 0.20f);
    REQUIRE(sky_prep.l_hand_up >= 0.50f && sky_prep.r_hand_up >= 0.50f);
    REQUIRE(sky_prep.l_hand_fwd >= 0.22f && sky_prep.r_hand_fwd >= 0.22f);
    const auto sky_rel = nax::sj::evaluate_witch_combat_anim(
        false, 0ull, 0ull, true, t0, dur_ms, t0 + 1100u, nax::sj::WitchCastStyle::SkyCall, 800u);
    REQUIRE(sky_rel.l_hand_fwd >= 0.50f && sky_rel.r_hand_fwd >= 0.50f);
    REQUIRE(sky_rel.root_up_m < 0.0f);

    // Verify TempestNova levitates on radial burst Release.
    const auto nova_rel = nax::sj::evaluate_witch_combat_anim(
        false, 0ull, 0ull, true, t0, dur_ms, t0 + 1100u, nax::sj::WitchCastStyle::TempestNova, 800u);
    REQUIRE(nova_rel.root_up_m >= 0.20f);
    REQUIRE(nova_rel.l_hand_lat >= 0.35f && nova_rel.r_hand_lat <= -0.35f);

    // Verify ArcaneLance coils in front of chest during Prepare and lunges forward on Release.
    const auto lance_prep = nax::sj::evaluate_witch_combat_anim(
        false, 0ull, 0ull, true, t0, dur_ms, t0 + 450u, nax::sj::WitchCastStyle::ArcaneLance, 800u);
    REQUIRE(lance_prep.l_hand_fwd >= 0.22f && lance_prep.r_hand_fwd >= 0.22f);
    const auto lance_rel = nax::sj::evaluate_witch_combat_anim(
        false, 0ull, 0ull, true, t0, dur_ms, t0 + 1000u, nax::sj::WitchCastStyle::ArcaneLance, 800u);
    REQUIRE(lance_rel.l_hand_fwd >= 0.50f && lance_rel.r_hand_fwd >= 0.50f);
    REQUIRE(lance_rel.root_fwd_m >= 0.10f);
}

TEST_CASE(witch_combat_swap_full_lifecycle_across_ticks_and_5s_out_of_combat_restore) {
    nax::sj::WitchCombatSwapState st{};
    nax::sj::WitchCombatSwapInput in{};
    in.feature_enabled = true;
    in.is_married_witch = true;
    in.combat_enabled = true;
    in.fight_mode = true;
    in.spouse_following = true;
    in.lt_spouse_spawned = true;
    in.enemies_engaged = false;
    in.now_ms = 10000u;

    // Out of combat -> stays Idle.
    auto step = nax::sj::step_witch_combat_swap(st, in);
    REQUIRE(st.phase == nax::sj::WitchCombatSwapPhase::Idle);
    REQUIRE(step.action == nax::sj::WitchCombatSwapAction::None);

    // Enemies engage -> tick 1 despawns LivingTogether and mirrors appearance.
    in.enemies_engaged = true;
    in.now_ms = 11000u;
    step = nax::sj::step_witch_combat_swap(st, in);
    REQUIRE(st.phase == nax::sj::WitchCombatSwapPhase::DespawningSpouse);
    REQUIRE(step.action == nax::sj::WitchCombatSwapAction::DespawnLivingTogether);
    REQUIRE(step.should_mirror_appearance);

    // Next tick once LivingTogether is despawned -> spawns SpawnType=1 combat Witch.
    in.lt_spouse_spawned = false;
    in.now_ms = 11200u;
    step = nax::sj::step_witch_combat_swap(st, in);
    REQUIRE(st.phase == nax::sj::WitchCombatSwapPhase::SpawningAlly);
    REQUIRE(step.action == nax::sj::WitchCombatSwapAction::SpawnCombatWitch);
    REQUIRE(step.should_mirror_appearance);

    // Server feedback supplies combat_ally_key -> transitions to CombatActive.
    st.combat_ally_key = 0xB0200042u;
    in.combat_ally_alive = true;
    in.now_ms = 11400u;
    step = nax::sj::step_witch_combat_swap(st, in);
    REQUIRE(st.phase == nax::sj::WitchCombatSwapPhase::CombatActive);
    REQUIRE(step.action == nax::sj::WitchCombatSwapAction::None);

    // Combat ends; stays active for < 5000ms.
    in.enemies_engaged = false;
    in.now_ms = 16399u;
    step = nax::sj::step_witch_combat_swap(st, in);
    REQUIRE(st.phase == nax::sj::WitchCombatSwapPhase::CombatActive);
    REQUIRE(step.action == nax::sj::WitchCombatSwapAction::None);

    // At 5000ms out of combat -> despawns combat Witch (mode 2) and restores CharacterInfo +0x8E.
    in.now_ms = 16400u;
    step = nax::sj::step_witch_combat_swap(st, in);
    REQUIRE(st.phase == nax::sj::WitchCombatSwapPhase::DespawningAlly);
    REQUIRE(step.action == nax::sj::WitchCombatSwapAction::DespawnCombatWitch);
    REQUIRE(step.should_restore_appearance);

    // Ally despawned -> next tick restores LivingTogether.
    st.combat_ally_key = 0u;
    in.combat_ally_alive = false;
    in.now_ms = 16600u;
    step = nax::sj::step_witch_combat_swap(st, in);
    REQUIRE(st.phase == nax::sj::WitchCombatSwapPhase::RestoringSpouse);
    REQUIRE(step.action == nax::sj::WitchCombatSwapAction::RestoreLivingTogether);

    // LivingTogether back -> returns to Idle.
    in.lt_spouse_spawned = true;
    in.now_ms = 16900u;
    step = nax::sj::step_witch_combat_swap(st, in);
    REQUIRE(st.phase == nax::sj::WitchCombatSwapPhase::Idle);
    REQUIRE(step.action == nax::sj::WitchCombatSwapAction::None);
}

TEST_CASE(witch_combat_swap_immediate_force_exit_and_logout_never_touch_server_actors) {
    // Immediate force_exit (Passive, Kiss, Shop, Workshop, Mount, Cutscene) despawns combat Witch immediately.
    nax::sj::WitchCombatSwapState st{};
    st.phase = nax::sj::WitchCombatSwapPhase::CombatActive;
    st.combat_ally_key = 0xB0200099u;
    st.phase_entered_ms = 20000u;
    st.last_combat_ms = 20500u;

    nax::sj::WitchCombatSwapInput in{};
    in.feature_enabled = true;
    in.is_married_witch = true;
    in.combat_enabled = true;
    in.fight_mode = true;
    in.enemies_engaged = true;
    in.combat_ally_alive = true;
    in.force_exit = true;
    in.now_ms = 20600u;

    auto step = nax::sj::step_witch_combat_swap(st, in);
    REQUIRE(st.phase == nax::sj::WitchCombatSwapPhase::DespawningAlly);
    REQUIRE(step.action == nax::sj::WitchCombatSwapAction::DespawnCombatWitch);
    REQUIRE(step.should_restore_appearance);

    // Logout / world exit / shutdown must never emit a server action (touch_server_actors = false) and must restore +0x8E.
    st.phase = nax::sj::WitchCombatSwapPhase::CombatActive;
    st.combat_ally_key = 0xB02000AAu;
    in.force_exit = false;
    in.logout_or_shutdown = true;
    in.now_ms = 21000u;
    step = nax::sj::step_witch_combat_swap(st, in);
    REQUIRE(st.phase == nax::sj::WitchCombatSwapPhase::Idle);
    REQUIRE(st.combat_ally_key == 0u);
    REQUIRE(step.action == nax::sj::WitchCombatSwapAction::None);
    REQUIRE(step.should_restore_appearance);
}

TEST_CASE(witch_ranged_ai_faces_casts_recovers_and_cancels_cleanly) {
    nax::sj::WitchRangedAiState st{};
    nax::sj::WitchRangedAiInput in{};
    in.feature_enabled = true;
    in.is_married_witch = true;
    in.combat_enabled = true;
    in.fight_mode = true;
    in.spouse_spawned = true;
    in.enemies_engaged = true;
    in.cast_cd_ready = true;
    in.abs_yaw_error_rad = 1.2f; // Facing away from enemy -> must FaceTarget before casting
    in.now_ms = 1000u;

    auto step = nax::sj::step_witch_ranged_ai(st, in);
    REQUIRE(st.phase == nax::sj::WitchRangedAiPhase::Facing);
    REQUIRE(step.action == nax::sj::WitchRangedAiAction::FaceTarget);
    REQUIRE(step.in_combat_stance);

    // Before settle window expires and still off-axis -> wait cleanly without double-facing.
    in.now_ms = 1100u;
    step = nax::sj::step_witch_ranged_ai(st, in);
    REQUIRE(st.phase == nax::sj::WitchRangedAiPhase::Facing);
    REQUIRE(step.action == nax::sj::WitchRangedAiAction::None);

    // Once aligned (or settle window elapsed) -> StartCast.
    in.abs_yaw_error_rad = 0.05f;
    in.now_ms = 1250u;
    step = nax::sj::step_witch_ranged_ai(st, in);
    REQUIRE(st.phase == nax::sj::WitchRangedAiPhase::Casting);
    REQUIRE(step.action == nax::sj::WitchRangedAiAction::StartCast);

    // While cast_in_progress is true -> stay in Casting, never emit FaceTarget mid-cast.
    in.cast_in_progress = true;
    in.abs_yaw_error_rad = 1.5f;
    in.now_ms = 1600u;
    step = nax::sj::step_witch_ranged_ai(st, in);
    REQUIRE(st.phase == nax::sj::WitchRangedAiPhase::Casting);
    REQUIRE(step.action == nax::sj::WitchRangedAiAction::None);

    // Cast finishes -> Recovering -> Engaging after recovery delay.
    in.cast_in_progress = false;
    in.now_ms = 2200u;
    step = nax::sj::step_witch_ranged_ai(st, in);
    REQUIRE(st.phase == nax::sj::WitchRangedAiPhase::Recovering);
    REQUIRE(step.action == nax::sj::WitchRangedAiAction::None);

    in.now_ms = 2700u;
    step = nax::sj::step_witch_ranged_ai(st, in);
    REQUIRE(st.phase == nax::sj::WitchRangedAiPhase::Engaging);

    // Force cancel (Passive/Kiss/Shop/Mount/Logout) mid-cast -> immediate CancelCast and Idle.
    in.cast_in_progress = true;
    in.force_cancel = true;
    in.now_ms = 3000u;
    step = nax::sj::step_witch_ranged_ai(st, in);
    REQUIRE(st.phase == nax::sj::WitchRangedAiPhase::Idle);
    REQUIRE(step.action == nax::sj::WitchRangedAiAction::CancelCast);
    REQUIRE(!step.in_combat_stance);
}

TEST_CASE(witch_anim_workflow_holds_combat_stance_locomotion_and_exits_smoothly) {
    nax::sj::WitchAnimWorkflowState st{};
    nax::sj::WitchAnimWorkflowInput in{};
    in.in_combat_stance = true;
    in.now_ms = 1000u;

    // Entering combat plays to0101nor transition clip first.
    auto step = nax::sj::step_witch_anim_workflow(st, in);
    REQUIRE(st.mode == nax::sj::WitchAnimMode::EnteringCombat);
    REQUIRE(step.play_clip && step.clip_idx == nax::sj::kWitchClipEnterCombat && !step.loop);

    // After enter transition finishes, blends into looping CombatIdle.
    in.now_ms = 1500u;
    step = nax::sj::step_witch_anim_workflow(st, in);
    REQUIRE(st.mode == nax::sj::WitchAnimMode::CombatIdle);
    REQUIRE(step.play_clip && step.clip_idx == nax::sj::kWitchClipCombatIdle && step.loop);

    // Moving at walk / run speed switches smoothly to CombatWalk / CombatRun.
    in.move_speed_mps = 1.0f;
    in.now_ms = 1700u;
    step = nax::sj::step_witch_anim_workflow(st, in);
    REQUIRE(st.mode == nax::sj::WitchAnimMode::CombatWalk);
    REQUIRE(step.play_clip && step.clip_idx == nax::sj::kWitchClipCombatWalk && step.loop);

    in.move_speed_mps = 3.0f;
    in.now_ms = 1900u;
    step = nax::sj::step_witch_anim_workflow(st, in);
    REQUIRE(st.mode == nax::sj::WitchAnimMode::CombatRun);
    REQUIRE(step.play_clip && step.clip_idx == nax::sj::kWitchClipCombatRun && step.loop);

    // During active cast, yields channel 0 to spell choreography.
    in.cast_in_progress = true;
    in.move_speed_mps = 0.0f;
    in.now_ms = 2100u;
    step = nax::sj::step_witch_anim_workflow(st, in);
    REQUIRE(st.mode == nax::sj::WitchAnimMode::Casting);
    REQUIRE(!step.play_clip);

    // Immediately after cast ends while still in combat, reclaims CombatIdle (zero cowering frames).
    in.cast_in_progress = false;
    in.now_ms = 2500u;
    step = nax::sj::step_witch_anim_workflow(st, in);
    REQUIRE(st.mode == nax::sj::WitchAnimMode::CombatIdle);
    REQUIRE(step.play_clip && step.clip_idx == nax::sj::kWitchClipCombatIdle && step.loop);

    // Out of combat -> plays to0001nor exit transition and settles to Relaxed.
    in.in_combat_stance = false;
    in.now_ms = 7000u;
    step = nax::sj::step_witch_anim_workflow(st, in);
    REQUIRE(st.mode == nax::sj::WitchAnimMode::ExitingCombat);
    REQUIRE(step.play_clip && step.clip_idx == nax::sj::kWitchClipExitCombat && !step.loop);

    in.now_ms = 7600u;
    step = nax::sj::step_witch_anim_workflow(st, in);
    REQUIRE(st.mode == nax::sj::WitchAnimMode::Relaxed);
    REQUIRE(!step.play_clip);
}

TEST_CASE(witch_anim_workflow_hysteresis_prevents_locomotion_flicker_and_idle_twitch) {
    nax::sj::WitchAnimWorkflowState st{};
    nax::sj::WitchAnimWorkflowInput in{};
    in.in_combat_stance = true;
    in.now_ms = 1000u;

    (void)nax::sj::step_witch_anim_workflow(st, in);
    in.now_ms = 1400u;
    auto step = nax::sj::step_witch_anim_workflow(st, in);
    REQUIRE(st.mode == nax::sj::WitchAnimMode::CombatIdle);
    REQUIRE(step.play_clip);

    // Small speed jitter below 0.65 m/s must not flicker out of CombatIdle, and 1000 ms must not reassert idle.
    in.move_speed_mps = 0.50f;
    in.now_ms = 2400u;
    step = nax::sj::step_witch_anim_workflow(st, in);
    REQUIRE(st.mode == nax::sj::WitchAnimMode::CombatIdle);
    REQUIRE(!step.play_clip);

    // Reassert occurs only after kWitchAnimReassertMs (2600 ms).
    in.move_speed_mps = 0.0f;
    in.now_ms = 4000u;
    step = nax::sj::step_witch_anim_workflow(st, in);
    REQUIRE(st.mode == nax::sj::WitchAnimMode::CombatIdle);
    REQUIRE(step.play_clip && step.clip_idx == nax::sj::kWitchClipCombatIdle);

    // Once in CombatRun (>= 2.50 m/s), a dip to 2.00 m/s stays in CombatRun without flickering to CombatWalk.
    in.move_speed_mps = 2.60f;
    in.now_ms = 4200u;
    step = nax::sj::step_witch_anim_workflow(st, in);
    REQUIRE(st.mode == nax::sj::WitchAnimMode::CombatRun);
    REQUIRE(step.play_clip && step.clip_idx == nax::sj::kWitchClipCombatRun);

    in.move_speed_mps = 2.00f;
    in.now_ms = 4400u;
    step = nax::sj::step_witch_anim_workflow(st, in);
    REQUIRE(st.mode == nax::sj::WitchAnimMode::CombatRun);
    REQUIRE(!step.play_clip);
}

TEST_CASE(witch_void_vortex_choreography_and_phase_step_kiting_behave_cleanly) {
    // 1. VoidVortex produces bounded, finite, in-front-of-chest gather and release with torso/clavicle/wrist/finger motion.
    const auto g = nax::sj::evaluate_witch_combat_anim(
        true, 1000u, 0u, true, 2000u, 1800u, 2400u, nax::sj::WitchCastStyle::VoidVortex, 820u);
    REQUIRE(g.cast_env > 0.8f);
    REQUIRE(g.l_hand_fwd >= 0.20f && g.r_hand_fwd >= 0.20f);
    REQUIRE(std::fabs(g.clav_l_lift_rad) > 0.05f && std::fabs(g.l_finger_angle) > 0.1f);

    const auto r = nax::sj::evaluate_witch_combat_anim(
        true, 1000u, 0u, true, 2000u, 1800u, 3050u, nax::sj::WitchCastStyle::VoidVortex, 820u);
    REQUIRE(r.release > 0.8f);
    REQUIRE(r.l_hand_fwd > g.l_hand_fwd && r.r_hand_fwd > g.r_hand_fwd);
    REQUIRE(r.l_wrist_flare > 0.3f && r.r_wrist_flare > 0.3f);

    // 2. PhaseStep triggers when an enemy closes under 5.5m and respects the 5.5s cooldown.
    nax::sj::WitchRangedAiState ai{};
    nax::sj::WitchRangedAiInput in{};
    in.feature_enabled = true;
    in.is_married_witch = true;
    in.combat_enabled = true;
    in.fight_mode = true;
    in.spouse_spawned = true;
    in.enemies_engaged = true;
    in.cast_cd_ready = false;
    in.nearest_enemy_dist_m = 3.2f;
    in.now_ms = 10000u;

    auto step = nax::sj::step_witch_ranged_ai(ai, in);
    REQUIRE(step.action == nax::sj::WitchRangedAiAction::PhaseStep);
    REQUIRE(step.in_combat_stance);

    // Immediately after PhaseStep, cooldown blocks repeat blink until 5500ms have elapsed.
    in.now_ms = 12000u;
    step = nax::sj::step_witch_ranged_ai(ai, in);
    REQUIRE(step.action == nax::sj::WitchRangedAiAction::None);

    in.now_ms = 15600u;
    step = nax::sj::step_witch_ranged_ai(ai, in);
    REQUIRE(step.action == nax::sj::WitchRangedAiAction::PhaseStep);
}

TEST_CASE(lip_kiss_all_six_variants_produce_distinct_bounded_choreography_and_hand_targets) {
    nax::sj::KissActorTelemetry p{};
    p.valid = true;
    p.pelvis_world = {0.0f, 1.00f, 0.0f};
    p.chest_world = {0.0f, 1.45f, 0.0f};
    p.head_world = {0.0f, 1.72f, 0.0f};
    p.lip_world = {0.0f, 1.66f, -0.10f};
    p.head_fwd_world = {0.0f, 0.0f, -1.0f};

    nax::sj::KissActorTelemetry s{};
    s.valid = true;
    s.pelvis_world = {0.0f, 0.96f, -0.52f};
    s.chest_world = {0.0f, 1.38f, -0.52f};
    s.head_world = {0.0f, 1.63f, -0.52f};
    s.lip_world = {0.0f, 1.57f, -0.42f};
    s.head_fwd_world = {0.0f, 0.0f, 1.0f};

    const auto anchor = nax::sj::compute_kiss_anchor(p, s, 13.0f);
    REQUIRE(anchor.valid);

    for (uint8_t vi = 0u; vi < static_cast<uint8_t>(nax::sj::KissVariant::Count); ++vi) {
        const auto var = static_cast<nax::sj::KissVariant>(vi);
        REQUIRE(nax::sj::kiss_variant_name(var) != nullptr);
        for (float t : {0.5f, 1.8f, 3.4f, 5.2f, 6.4f}) {
            const auto w = nax::sj::evaluate_kiss_phase(t, 7.0f, nax::sj::KissSequenceMode::DirectEmbrace, -1.0f, 0.35f, var);
            REQUIRE(!w.finished);
            REQUIRE(w.body_w >= 0.0f && w.body_w <= 1.0f);
            REQUIRE(w.kiss_w >= 0.0f && w.kiss_w <= 1.0f);
            REQUIRE(w.eye_w >= 0.0f && w.eye_w <= 1.0f);
            REQUIRE(std::isfinite(w.lip_gap_m) && std::isfinite(w.tilt_scale) && std::isfinite(w.body_sway_m));
        }
        nax::sj::Vec3 lh{}, rh{}, lp{}, rp{};
        nax::sj::compute_embrace_hand_targets(anchor, true, s, lh, rh, lp, rp, 0.8f, 0.4f, var);
        REQUIRE(nax::sj::is_finite_vec3(lh) && nax::sj::is_finite_vec3(rh));
        nax::sj::compute_embrace_hand_targets(anchor, false, p, lh, rh, lp, rp, 0.8f, 0.4f, var);
        REQUIRE(nax::sj::is_finite_vec3(lh) && nax::sj::is_finite_vec3(rh));
    }

    // Verify all active lip-to-lip kiss variants keep dead-center mouth contact (zero forehead/cheek miss).
    const auto cl = nax::sj::evaluate_kiss_phase(3.2f, 7.0f, nax::sj::KissSequenceMode::DirectEmbrace, -1.0f, 0.35f, nax::sj::KissVariant::ClassicEmbrace);
    const auto pa = nax::sj::evaluate_kiss_phase(2.0f, 7.0f, nax::sj::KissSequenceMode::DirectEmbrace, -1.0f, 0.35f, nax::sj::KissVariant::PassionatePullIn);
    const auto pk = nax::sj::evaluate_kiss_phase(2.4f, 7.0f, nax::sj::KissSequenceMode::DirectEmbrace, -1.0f, 0.35f, nax::sj::KissVariant::PlayfulDoublePeck);
    const auto se = nax::sj::evaluate_kiss_phase(4.8f, 7.0f, nax::sj::KissSequenceMode::DirectEmbrace, -1.0f, 0.35f, nax::sj::KissVariant::SensualEmbrace);
    REQUIRE(cl.contact_side_m == 0.0f && cl.player_lip_y_off_m == 0.0f);
    REQUIRE(pa.contact_side_m == 0.0f && pa.player_lip_y_off_m == 0.0f && pa.lip_gap_m < 0.002f);
    REQUIRE(pk.lip_gap_m > 0.015f && pk.contact_side_m == 0.0f);
    REQUIRE(se.pelvis_pull_m < -0.030f && se.tilt_scale < -1.2f && se.lip_gap_m < 0.0f && se.contact_side_m == 0.0f);
}

TEST_CASE(companion_loadout_catalog_icons_unique_and_slot_matched) {
    size_t count = 0u;
    const auto* items = nax::sj::all_loadout_items(count);
    REQUIRE(items != nullptr && count == 80u);
    std::array<size_t, nax::sj::kLoadoutSlotCount> per_slot{};
    std::array<std::string, nax::sj::kLoadoutSlotCount> prev_name{};
    for (size_t i = 0u; i < count; ++i) {
        const auto& it = items[i];
        REQUIRE(it.item_id != 0u);
        REQUIRE(it.name != nullptr && it.name[0] != '\0');
        REQUIRE(it.short_stats != nullptr && it.short_stats[0] != '\0');
        REQUIRE(it.icon_key != nullptr && std::strncmp(it.icon_key, "itemicon_", 9) == 0);
        for (const char* p = it.icon_key; *p != '\0'; ++p) {
            REQUIRE(*p < 'A' || *p > 'Z');
        }
        REQUIRE(nax::sj::find_loadout_item(it.item_id) == &it);
        REQUIRE(nax::sj::find_loadout_item_for_slot(it.slot, it.item_id) == &it);
        const size_t si = static_cast<size_t>(it.slot);
        if (!prev_name[si].empty()) {
            REQUIRE(prev_name[si] < std::string(it.name));
        }
        prev_name[si] = it.name;
        ++per_slot[si];
        for (size_t j = i + 1u; j < count; ++j) {
            REQUIRE(it.item_id != items[j].item_id);
        }
    }
    for (size_t s = 0u; s < nax::sj::kLoadoutSlotCount; ++s) {
        REQUIRE(per_slot[s] == 20u);
    }
}

TEST_CASE(companion_loadout_stats_scale_power_haste_wards_and_preserve_native_spellset) {
    auto cfg = nax::sj::default_config();
    cfg.witch_magic_cooldown_seconds = 8u;
    cfg.witch_divine_power_percent = 160u;

    const auto base = nax::sj::compute_companion_loadout_stats(cfg, nax::sj::WitchSchool::Wisdom);
    REQUIRE(base.native_school == nax::sj::WitchSchool::Wisdom);
    REQUIRE(base.spell_power_pct == 160u && base.cast_speed_pct == 130u);
    REQUIRE(base.bonus_elemental_pulses == 1u && base.max_aoe_targets == 6u);
    REQUIRE(base.effective_cooldown_ms < 8000u && base.effective_cooldown_ms >= 2000u);
    REQUIRE(base.active_ward == nax::sj::LoadoutWardKind::FrostWard);
    REQUIRE(!base.has_party_rush_aura && !base.has_regen_aura);

    // Equip high-power Emberbound Flameblade + Active Abyss Artifact + Abyssal Reaper Raiment + Hexe Marie's Signet:
    // Elowen's native Wisdom (Frost/Lightning) spellset must remain unchanged.
    nax::sj::set_config_loadout_id(cfg, nax::sj::LoadoutSlot::Focus, 102u);
    nax::sj::set_config_loadout_id(cfg, nax::sj::LoadoutSlot::Relic, 202u);
    nax::sj::set_config_loadout_id(cfg, nax::sj::LoadoutSlot::Vestment, 304u);
    nax::sj::set_config_loadout_id(cfg, nax::sj::LoadoutSlot::Talisman, 404u);

    const auto built = nax::sj::compute_companion_loadout_stats(cfg, nax::sj::WitchSchool::Wisdom);
    REQUIRE(built.native_school == nax::sj::WitchSchool::Wisdom);
    REQUIRE(built.spell_power_pct == 280u);
    REQUIRE(built.bonus_elemental_pulses == 3u);
    REQUIRE(built.cast_speed_pct == 170u);
    REQUIRE(built.effective_cooldown_ms < 5000u && built.effective_cooldown_ms >= 2000u);
    REQUIRE(built.max_aoe_targets == 7u);
    REQUIRE(built.active_ward == nax::sj::LoadoutWardKind::VoidWard);
    REQUIRE(built.has_party_rush_aura);
    REQUIRE(built.vfx_impact_scale_mult > 1.15f && built.vfx_impact_scale_mult <= 1.25f);
    REQUIRE(nax::sj::scale_witch_prepare_ms(820u, built.cast_speed_pct) < 820u);
    REQUIRE(nax::sj::scale_witch_prepare_ms(820u, 220u) >= 520u);
    REQUIRE(nax::sj::scale_witch_prepare_ms(400u, 150u) <= 400u);

    // Innate school-matched auras activate automatically when no Vestment overrides them.
    auto def_cfg = nax::sj::default_config();
    REQUIRE(nax::sj::compute_companion_loadout_stats(def_cfg, nax::sj::WitchSchool::Power).active_ward == nax::sj::LoadoutWardKind::FlameWard);
    REQUIRE(nax::sj::compute_companion_loadout_stats(def_cfg, nax::sj::WitchSchool::Wisdom).active_ward == nax::sj::LoadoutWardKind::FrostWard);
    REQUIRE(nax::sj::compute_companion_loadout_stats(def_cfg, nax::sj::WitchSchool::Goodness).active_ward == nax::sj::LoadoutWardKind::StormAura);
    REQUIRE(nax::sj::compute_companion_loadout_stats(def_cfg, nax::sj::WitchSchool::Modesty).active_ward == nax::sj::LoadoutWardKind::VoidWard);

    // Switch to Legendary Hexe Earring and verify both Party Rush + Regen auras while preserving native school.
    nax::sj::set_config_loadout_id(cfg, nax::sj::LoadoutSlot::Focus, 104u);
    nax::sj::set_config_loadout_id(cfg, nax::sj::LoadoutSlot::Talisman, 412u);
    const auto sup = nax::sj::compute_companion_loadout_stats(cfg, nax::sj::WitchSchool::Wisdom);
    REQUIRE(sup.native_school == nax::sj::WitchSchool::Wisdom);
    REQUIRE(sup.has_party_rush_aura && sup.has_regen_aura);
    REQUIRE(sup.heal_threshold_pct == 84u);
}

TEST_CASE(companion_loadout_ignores_legacy_raw_item_keys_and_cross_slot_ids) {
    auto cfg = nax::sj::default_config();
    cfg.spouse_weapon_item_key = 260013u;   // Legacy raw ItemInfo key
    cfg.spouse_offhand_item_key = 102u;     // Wrong slot (Focus ID in Relic slot)
    cfg.spouse_armor_item_key = 999999u;    // Unknown ID
    cfg.spouse_accessory_item_key = 301u;   // Wrong slot (Vestment ID in Talisman slot)

    const auto stats = nax::sj::compute_companion_loadout_stats(cfg, nax::sj::WitchSchool::Power);
    REQUIRE(stats.native_school == nax::sj::WitchSchool::Power);
    REQUIRE(stats.spell_power_pct == 160u);
    REQUIRE(stats.cast_speed_pct == 130u);
    REQUIRE(stats.active_ward == nax::sj::LoadoutWardKind::FlameWard);
    REQUIRE(!stats.has_party_rush_aura && !stats.has_regen_aura);
    for (size_t s = 0u; s < nax::sj::kLoadoutSlotCount; ++s) {
        REQUIRE(stats.equipped_ids[s] == 0u);
    }
}

TEST_CASE(witch_daemoness_personality_never_retreats_and_triggers_jealousy_calmed_by_kiss) {
    REQUIRE(nax::sj::default_personality_for_school(nax::sj::WitchSchool::Power) == nax::sj::SpousePersonality::Daemoness);
    REQUIRE(nax::sj::default_personality_for_school(nax::sj::WitchSchool::Wisdom) == nax::sj::SpousePersonality::Daemoness);
    REQUIRE(nax::sj::default_personality_for_school(nax::sj::WitchSchool::Goodness) == nax::sj::SpousePersonality::Daemoness);
    REQUIRE(nax::sj::default_personality_for_school(nax::sj::WitchSchool::Modesty) == nax::sj::SpousePersonality::Daemoness);
    REQUIRE(nax::sj::default_personality_for_school(nax::sj::WitchSchool::None) == nax::sj::SpousePersonality::Balanced);

    nax::sj::SpouseMindEngine eng;
    const uint16_t witch_idx = 3096u;
    auto& st = eng.get_or_create(witch_idx, nax::sj::WitchSchool::Wisdom);
    REQUIRE(st.personality == nax::sj::SpousePersonality::Daemoness);

    // Never retreats (HoldBackCombat) even at critical HP.
    nax::sj::MindSensorInput combat_in{};
    combat_in.now_ms = 100000u;
    combat_in.spouse_char_idx = witch_idx;
    combat_in.witch_school = nax::sj::WitchSchool::Wisdom;
    combat_in.spouse_present = true;
    combat_in.is_following = true;
    combat_in.dist_to_player_m = 4.0f;
    combat_in.enemy_count = 3u;
    combat_in.player_hp_ratio = 0.90f;
    combat_in.spouse_hp_ratio = 0.10f;
    const auto cr = eng.tick(combat_in);
    REQUIRE(cr.decision.kind != nax::sj::AutonomousDecisionKind::HoldBackCombat);

    // Jealousy triggers after >= 3.5s linger near another female NPC and calms on kiss.
    nax::sj::SpouseMindEngine j_eng;
    auto& j_st = j_eng.get_or_create(witch_idx, nax::sj::WitchSchool::Wisdom);
    nax::sj::MindSensorInput j_in{};
    j_in.now_ms = 200000u;
    j_in.spouse_char_idx = witch_idx;
    j_in.witch_school = nax::sj::WitchSchool::Wisdom;
    j_in.spouse_present = true;
    j_in.is_following = true;
    j_in.dist_to_player_m = 2.0f;
    j_in.enable_jealousy = true;
    j_in.other_female_near_player = true;
    j_in.jealousy_cooldown_sec = 45u;
    bool jealousy_fired = false;
    for (int step = 0; step < 6; ++step) {
        const auto jr = j_eng.tick(j_in);
        if (jr.reaction.triggered && jr.reaction.event == nax::sj::MindEvent::Jealousy) {
            jealousy_fired = true;
            break;
        }
        j_in.now_ms += 1000u;
    }
    REQUIRE(jealousy_fired);
    REQUIRE(j_st.jealousy >= 0.35f);

    const float before_kiss = j_st.jealousy;
    j_eng.record_event(witch_idx, nax::sj::WitchSchool::Wisdom, nax::sj::MindEvent::Kiss, j_in.now_ms + 1000u);
    REQUIRE(j_st.jealousy < before_kiss);
}

TEST_CASE(witch_void_embrace_stays_grounded_exposes_whisper_window_and_banter_has_jealousy_and_whispers) {
    bool saw_whisper = false;
    float max_levitate = 0.0f;
    for (int i = 0; i <= 74; ++i) {
        const auto w = nax::sj::evaluate_kiss_phase(
            static_cast<float>(i) * 0.1f, 7.4f, nax::sj::KissSequenceMode::CheekKissOverride,
            -1.0f, 0.35f, nax::sj::KissVariant::VoidEmbrace);
        if (w.whisper_window) {
            saw_whisper = true;
        }
        if (w.levitate_m > max_levitate) {
            max_levitate = w.levitate_m;
        }
    }
    REQUIRE(max_levitate == 0.0f);
    REQUIRE(saw_whisper);

    const auto pack = nax::sj::build_default_banter_pack();
    const auto it = pack.sections.find("witch");
    REQUIRE(it != pack.sections.end());
    REQUIRE(it->second.lines[static_cast<size_t>(nax::sj::BanterEvent::Jealousy)].size() >= 6u);
    REQUIRE(it->second.lines[static_cast<size_t>(nax::sj::BanterEvent::KissWhisper)].size() >= 6u);

    auto cfg = nax::sj::default_config();
    REQUIRE(cfg.enable_witch_jealousy);
    REQUIRE(cfg.witch_jealousy_radius_m == 4u);
    REQUIRE(cfg.witch_jealousy_cooldown_seconds == 45u);
    REQUIRE(cfg.enable_kiss_whispers);
    cfg.enable_witch_jealousy = false;
    cfg.witch_jealousy_radius_m = 7u;
    cfg.enable_kiss_whispers = false;
    const auto rt = nax::sj::parse_config_text(nax::sj::serialize_config(cfg));
    REQUIRE(!rt.enable_witch_jealousy);
    REQUIRE(rt.witch_jealousy_radius_m == 7u);
    REQUIRE(!rt.enable_kiss_whispers);
}

TEST_CASE(witch_aura_defaults_combat_only_toggles_and_strips_projectile_orbs) {
    auto cfg = nax::sj::default_config();
    REQUIRE(!cfg.witch_ambient_aura_idle);
    REQUIRE(nax::sj::apply_hub_toggle_field(cfg, 31));
    REQUIRE(cfg.witch_ambient_aura_idle);
    const auto rt = nax::sj::parse_config_text(nax::sj::serialize_config(cfg));
    REQUIRE(rt.witch_ambient_aura_idle);
    REQUIRE(nax::sj::apply_hub_toggle_field(cfg, 31));
    REQUIRE(!cfg.witch_ambient_aura_idle);

    for (const auto school : {nax::sj::WitchSchool::Power, nax::sj::WitchSchool::Wisdom,
                              nax::sj::WitchSchool::Goodness, nax::sj::WitchSchool::Modesty}) {
        for (const auto kind : {nax::sj::WitchSpellKind::SingleTarget, nax::sj::WitchSpellKind::AoE,
                                nax::sj::WitchSpellKind::Heal, nax::sj::WitchSpellKind::Buff}) {
            for (uint32_t v = 0u; v < 2u; ++v) {
                const auto vfx = nax::sj::select_witch_vfx_keys_for_school(school, kind, v);
                auto check_no_banned = [](uint32_t k) {
                    REQUIRE(k != 1001369u && k != 1001368u && k != 1001353u && k != 1001054u && k != 1000097u);
                };
                check_no_banned(vfx.conjure_key);
                check_no_banned(vfx.conjure_secondary_key);
                check_no_banned(vfx.projectile_key);
                check_no_banned(vfx.impact_key);
                check_no_banned(vfx.impact_secondary_key);
            }
        }
    }
}

} // namespace

TEST_CASE(spouse_beauty_companion_detection_enables_beauty_wardrobe_labels) {
    nax::sj::set_spouse_beauty_outfits_detected(false);
    const std::string vanilla_top = nax::sj::format_part_prefab_label("cd_phw_00_ub_00_0184_u", nax::sj::WardrobeSlot::UpperBody);
    REQUIRE(vanilla_top.find("[Beauty]") == std::string::npos);

    nax::sj::set_spouse_beauty_outfits_detected(true);
    REQUIRE(nax::sj::format_part_prefab_label("cd_phw_00_ub_00_0204_u", nax::sj::WardrobeSlot::UpperBody) == "Crimson Corset Dress [Beauty]");
    REQUIRE(nax::sj::format_part_prefab_label("cd_phw_00_ub_00_0184_u", nax::sj::WardrobeSlot::UpperBody) == "Obsidian Two-Piece [Beauty]");
    REQUIRE(nax::sj::format_part_prefab_label("cd_phw_00_ub_00_0191_u", nax::sj::WardrobeSlot::UpperBody) == "Crimson Two-Piece [Beauty]");
    REQUIRE(nax::sj::format_part_prefab_label("cd_phw_00_ub_00_0170_u", nax::sj::WardrobeSlot::UpperBody) == "Obsidian Battlemage [Beauty]");
    REQUIRE(nax::sj::format_part_prefab_label("cd_phw_00_foot_00_0181", nax::sj::WardrobeSlot::Boots) == "Stiletto Boots Gold [Beauty]");
    REQUIRE(nax::sj::format_part_prefab_label("cd_phw_00_foot_00_0182", nax::sj::WardrobeSlot::Boots) == "Stiletto Boots Obsidian [Beauty]");
    nax::sj::set_spouse_beauty_outfits_detected(false);
}

TEST_CASE(witch_school_override_and_voice_profile_config_roundtrip_and_hub_steppers) {
    auto cfg = nax::sj::default_config();
    REQUIRE(cfg.witch_school_override == nax::sj::WitchSchoolOverride::Auto);
    REQUIRE(cfg.witch_voice_profile == nax::sj::WitchVoiceProfile::Auto);

    // Stepper 9 wraps across Auto -> Power -> Wisdom -> Goodness -> Modesty -> Auto.
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 9, +1));
    REQUIRE(cfg.witch_school_override == nax::sj::WitchSchoolOverride::Power);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 9, +1));
    REQUIRE(cfg.witch_school_override == nax::sj::WitchSchoolOverride::Wisdom);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 9, -1));
    REQUIRE(cfg.witch_school_override == nax::sj::WitchSchoolOverride::Power);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 9, -1));
    REQUIRE(cfg.witch_school_override == nax::sj::WitchSchoolOverride::Auto);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 9, -1));
    REQUIRE(cfg.witch_school_override == nax::sj::WitchSchoolOverride::Modesty);

    // Stepper 10 wraps across Auto -> Witch -> Areciel -> Elowen -> Bari -> Lyseleah -> Auto.
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 10, +1));
    REQUIRE(cfg.witch_voice_profile == nax::sj::WitchVoiceProfile::Witch);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 10, +1));
    REQUIRE(cfg.witch_voice_profile == nax::sj::WitchVoiceProfile::Areciel);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 10, +1));
    REQUIRE(cfg.witch_voice_profile == nax::sj::WitchVoiceProfile::Elowen);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 10, -1));
    REQUIRE(cfg.witch_voice_profile == nax::sj::WitchVoiceProfile::Areciel);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 10, -1));
    REQUIRE(cfg.witch_voice_profile == nax::sj::WitchVoiceProfile::Witch);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 10, -1));
    REQUIRE(cfg.witch_voice_profile == nax::sj::WitchVoiceProfile::Auto);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 10, -1));
    REQUIRE(cfg.witch_voice_profile == nax::sj::WitchVoiceProfile::Lyseleah);

    // Serialize and parse round-trip preserves both overrides cleanly.
    const std::string ini = nax::sj::serialize_config(cfg);
    REQUIRE(ini.find("WitchSchoolOverride=Modesty") != std::string::npos);
    REQUIRE(ini.find("WitchVoiceProfile=Lyseleah") != std::string::npos);
    const auto parsed = nax::sj::parse_config_text(ini);
    REQUIRE(parsed.witch_school_override == nax::sj::WitchSchoolOverride::Modesty);
    REQUIRE(parsed.witch_voice_profile == nax::sj::WitchVoiceProfile::Lyseleah);

    // Friendly aliases also parse cleanly.
    const auto alias_cfg = nax::sj::parse_config_text(
        "[Combat]\nWitchSchoolOverride=Frost\n[Banter]\nWitchVoiceProfile=Elowen\n");
    REQUIRE(alias_cfg.witch_school_override == nax::sj::WitchSchoolOverride::Wisdom);
    REQUIRE(alias_cfg.witch_voice_profile == nax::sj::WitchVoiceProfile::Elowen);
}

TEST_CASE(effective_witch_school_preserves_native_witch_and_grants_non_witch_override) {
    // Non-Witch spouse gets None on Auto, and the chosen school on override.
    REQUIRE(nax::sj::resolve_effective_witch_school(nax::sj::WitchSchool::None, nax::sj::WitchSchoolOverride::Auto) == nax::sj::WitchSchool::None);
    REQUIRE(nax::sj::resolve_effective_witch_school(nax::sj::WitchSchool::None, nax::sj::WitchSchoolOverride::Power) == nax::sj::WitchSchool::Power);
    REQUIRE(nax::sj::resolve_effective_witch_school(nax::sj::WitchSchool::None, nax::sj::WitchSchoolOverride::Wisdom) == nax::sj::WitchSchool::Wisdom);
    REQUIRE(nax::sj::resolve_effective_witch_school(nax::sj::WitchSchool::None, nax::sj::WitchSchoolOverride::Goodness) == nax::sj::WitchSchool::Goodness);
    REQUIRE(nax::sj::resolve_effective_witch_school(nax::sj::WitchSchool::None, nax::sj::WitchSchoolOverride::Modesty) == nax::sj::WitchSchool::Modesty);

    // Real Witch spouse always preserves her canonical elemental school.
    REQUIRE(nax::sj::resolve_effective_witch_school(nax::sj::WitchSchool::Wisdom, nax::sj::WitchSchoolOverride::Power) == nax::sj::WitchSchool::Wisdom);
    REQUIRE(nax::sj::resolve_effective_witch_school(nax::sj::WitchSchool::Power, nax::sj::WitchSchoolOverride::Modesty) == nax::sj::WitchSchool::Power);
    // Skill_JiJeongTa_Lightning emits a friendly-fire shock field that stuns Kliff in melee; must be excluded.
    REQUIRE(!nax::sj::is_safe_witch_combat_skill_name("Skill_JiJeongTa_Lightning"));
    REQUIRE(nax::sj::score_witch_offense_skill(nax::sj::WitchSchool::Wisdom, "Skill_JiJeongTa_Lightning") == 0);
    REQUIRE(nax::sj::score_witch_offense_skill(nax::sj::WitchSchool::Wisdom, "Damage_Lightning") > 0);
}

TEST_CASE(witch_voice_profile_overrides_banter_pool_and_voice_folder_priority) {
    REQUIRE(!nax::sj::effective_witch_banter_enabled(false, nax::sj::WitchVoiceProfile::Auto));
    REQUIRE(nax::sj::effective_witch_banter_enabled(true, nax::sj::WitchVoiceProfile::Auto));
    REQUIRE(nax::sj::effective_witch_banter_enabled(false, nax::sj::WitchVoiceProfile::Witch));
    REQUIRE(nax::sj::effective_witch_banter_enabled(false, nax::sj::WitchVoiceProfile::Elowen));

    REQUIRE(nax::sj::witch_voice_profile_folder(nax::sj::WitchVoiceProfile::Auto) == nullptr);
    REQUIRE(std::wstring(nax::sj::witch_voice_profile_folder(nax::sj::WitchVoiceProfile::Witch)) == L"Witch");
    REQUIRE(std::wstring(nax::sj::witch_voice_profile_folder(nax::sj::WitchVoiceProfile::Areciel)) == L"Character_Areciel");
    REQUIRE(std::wstring(nax::sj::witch_voice_profile_folder(nax::sj::WitchVoiceProfile::Elowen)) == L"Character_Elowen");
    REQUIRE(std::wstring(nax::sj::witch_voice_profile_folder(nax::sj::WitchVoiceProfile::Bari)) == L"Character_Bari");
    REQUIRE(std::wstring(nax::sj::witch_voice_profile_folder(nax::sj::WitchVoiceProfile::Lyseleah)) == L"Character_Lyseleah");

    // Verify forced voice folder wins over the spouse's own Character_ folder and Default, and falls back to Witch.
    wchar_t tmp_root[MAX_PATH]{};
    const DWORD n = GetTempPathW(MAX_PATH, tmp_root);
    REQUIRE(n > 0 && n < MAX_PATH);
    const std::wstring base = std::wstring(tmp_root) + L"nax_sj_voice_override_test_" + std::to_wstring(GetCurrentProcessId());
    const std::wstring dir_elowen = base + L"\\Character_Elowen";
    const std::wstring dir_witch = base + L"\\Witch";
    const std::wstring dir_villager = base + L"\\Character_Anna";
    const std::wstring dir_default = base + L"\\Default";
    CreateDirectoryW(base.c_str(), nullptr);
    CreateDirectoryW(dir_elowen.c_str(), nullptr);
    CreateDirectoryW(dir_witch.c_str(), nullptr);
    CreateDirectoryW(dir_villager.c_str(), nullptr);
    CreateDirectoryW(dir_default.c_str(), nullptr);

    const std::wstring f_elowen = dir_elowen + L"\\Summon_01.wav";
    const std::wstring f_witch = dir_witch + L"\\CombatStart_01.wav";
    const std::wstring f_villager_sum = dir_villager + L"\\Summon_01.wav";
    const std::wstring f_villager_cbt = dir_villager + L"\\CombatStart_01.wav";
    const std::wstring f_default_greet = dir_default + L"\\Greeting_01.wav";
    {
        std::ofstream(f_elowen, std::ios::binary) << "RIFF";
        std::ofstream(f_witch, std::ios::binary) << "RIFF";
        std::ofstream(f_villager_sum, std::ios::binary) << "RIFF";
        std::ofstream(f_villager_cbt, std::ios::binary) << "RIFF";
        std::ofstream(f_default_greet, std::ios::binary) << "RIFF";
    }

    const std::wstring hit_elowen = nax::sj::resolve_banter_voice_wav_path(
        base, nax::sj::BanterEvent::Summon, 0u, "Some line", 1234u, "Anna", true, false, nullptr, L"Character_Elowen");
    REQUIRE(hit_elowen == f_elowen);

    // Slot index 7 (> available clips in v2.2.0 VoicePack) wraps cleanly into available clips in the forced Witch folder.
    const std::wstring hit_elowen_wrap = nax::sj::resolve_banter_voice_wav_path(
        base, nax::sj::BanterEvent::Summon, 7u, "Expanded line 8", 1234u, "Anna", true, false, nullptr, L"Character_Elowen");
    REQUIRE(hit_elowen_wrap == f_elowen);

    const std::wstring hit_witch_fallback = nax::sj::resolve_banter_voice_wav_path(
        base, nax::sj::BanterEvent::CombatStart, 0u, "Another line", 1234u, "Anna", true, false, nullptr, L"Character_Elowen");
    REQUIRE(hit_witch_fallback == f_witch);

    // Explicit forced Witch voice folder must never silently fall back to Default when missing.
    const std::wstring miss_no_default = nax::sj::resolve_banter_voice_wav_path(
        base, nax::sj::BanterEvent::Greeting, 0u, "Hello", 1234u, "Anna", true, false, nullptr, L"Character_Elowen");
    REQUIRE(miss_no_default.empty());

    DeleteFileW(f_elowen.c_str());
    DeleteFileW(f_witch.c_str());
    DeleteFileW(f_villager_sum.c_str());
    DeleteFileW(f_villager_cbt.c_str());
    DeleteFileW(f_default_greet.c_str());
    RemoveDirectoryW(dir_elowen.c_str());
    RemoveDirectoryW(dir_witch.c_str());
    RemoveDirectoryW(dir_villager.c_str());
    RemoveDirectoryW(dir_default.c_str());
    RemoveDirectoryW(base.c_str());
}

TEST_CASE(ally_faction_match_prefers_live_override_and_rejects_invalid_ids) {
    // Both live factions unset -> falls back to static Graymane faction (1).
    REQUIRE(nax::sj::is_ally_faction_match(0u, 1u, 0u, 1u));
    REQUIRE(nax::sj::is_ally_faction_match(0xFFFFu, 1u, 0xFFFFu, 1u));
    // Candidate live faction matches player static faction.
    REQUIRE(nax::sj::is_ally_faction_match(0u, 1u, 1u, 0xFFFFu));
    // Candidate live faction overrides static faction to hostile (e.g. duel/betrayal).
    REQUIRE(!nax::sj::is_ally_faction_match(0u, 1u, 5u, 1u));
    // Different static factions with no live override.
    REQUIRE(!nax::sj::is_ally_faction_match(0u, 1u, 0u, 4u));
    // Invalid/unset faction IDs (0 or 0xFFFF) never match each other.
    REQUIRE(!nax::sj::is_ally_faction_match(0u, 0u, 0u, 0u));
    REQUIRE(!nax::sj::is_ally_faction_match(0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu));
    REQUIRE(!nax::sj::is_ally_faction_match(0u, 1u, 0u, 0xFFFFu));
}

TEST_CASE(protected_ally_actor_blocks_party_buff_faction_and_marriageable_npcs) {
    nax::sj::AllyTargetCheck enemy{};
    REQUIRE(!nax::sj::is_protected_ally_actor(enemy));

    nax::sj::AllyTargetCheck party_ally{};
    party_ally.is_player_party_member = true;
    REQUIRE(nax::sj::is_protected_ally_actor(party_ally));

    nax::sj::AllyTargetCheck buff_ally{};
    buff_ally.has_player_ally_buff = true;
    REQUIRE(nax::sj::is_protected_ally_actor(buff_ally));

    nax::sj::AllyTargetCheck faction_ally{};
    faction_ally.shares_player_faction = true;
    REQUIRE(nax::sj::is_protected_ally_actor(faction_ally));

    nax::sj::AllyTargetCheck marriageable{};
    marriageable.is_marriageable_npc = true;
    REQUIRE(nax::sj::is_protected_ally_actor(marriageable));

    nax::sj::AllyTargetCheck engine_ally{};
    engine_ally.is_engine_ally = true;
    REQUIRE(nax::sj::is_protected_ally_actor(engine_ally));
}

TEST_CASE(hostile_combat_target_requires_direct_aggro_and_excludes_allies_and_dead) {
    // Alive monster/bandit actively aggroed on Kliff or spouse is accepted.
    nax::sj::HostileTargetCheck hostile{};
    hostile.actor_type = 3u;
    hostile.is_dead = false;
    hostile.is_protected_ally = false;
    hostile.has_direct_aggro_on_pair = true;
    REQUIRE(nax::sj::should_accept_hostile_combat_target(hostile));

    // Engine-confirmed Enemy within 22m is accepted even before aggro_comp populates.
    nax::sj::HostileTargetCheck nearby_enemy{};
    nearby_enemy.actor_type = 3u;
    nearby_enemy.is_engine_enemy = true;
    nearby_enemy.distance_meters = 18.0f;
    REQUIRE(nax::sj::should_accept_hostile_combat_target(nearby_enemy));

    // Engine-confirmed Enemy at 25m is accepted when damaged or combat is already active, rejected when idle.
    nax::sj::HostileTargetCheck mid_enemy = nearby_enemy;
    mid_enemy.distance_meters = 25.0f;
    REQUIRE(!nax::sj::should_accept_hostile_combat_target(mid_enemy));
    mid_enemy.target_damaged = true;
    REQUIRE(nax::sj::should_accept_hostile_combat_target(mid_enemy));
    mid_enemy.target_damaged = false;
    mid_enemy.combat_already_active = true;
    REQUIRE(nax::sj::should_accept_hostile_combat_target(mid_enemy));

    // Nearby neutral/allied fighter without direct aggro and not engine-Enemy is rejected even when injured.
    nax::sj::HostileTargetCheck nearby_ally_fighter{};
    nearby_ally_fighter.actor_type = 3u;
    nearby_ally_fighter.is_engine_enemy = false;
    nearby_ally_fighter.distance_meters = 8.0f;
    nearby_ally_fighter.target_damaged = true;
    nearby_ally_fighter.combat_already_active = true;
    REQUIRE(!nax::sj::should_accept_hostile_combat_target(nearby_ally_fighter));

    // Protected ally is rejected even if it briefly has aggro or engine-enemy flag.
    nax::sj::HostileTargetCheck grazed_ally = hostile;
    grazed_ally.is_protected_ally = true;
    grazed_ally.is_engine_enemy = true;
    grazed_ally.distance_meters = 5.0f;
    REQUIRE(!nax::sj::should_accept_hostile_combat_target(grazed_ally));

    // Dead actors, player type (1), and gimmick type (7) are rejected.
    nax::sj::HostileTargetCheck dead_enemy = hostile;
    dead_enemy.is_dead = true;
    REQUIRE(!nax::sj::should_accept_hostile_combat_target(dead_enemy));

    nax::sj::HostileTargetCheck player_actor = hostile;
    player_actor.actor_type = 1u;
    REQUIRE(!nax::sj::should_accept_hostile_combat_target(player_actor));

    nax::sj::HostileTargetCheck gimmick_actor = hostile;
    gimmick_actor.actor_type = 7u;
    REQUIRE(!nax::sj::should_accept_hostile_combat_target(gimmick_actor));
}

TEST_CASE(aura_default_profiles_low_anchored_distinct_and_blacklist_clean) {
    const auto profiles = nax::sj::default_aura_profiles();
    const std::vector<uint32_t> empty_bl{};
    for (int s = 0; s < static_cast<int>(nax::sj::kAuraSchoolCount); ++s) {
        const auto school = nax::sj::aura_index_to_witch_school(s);
        const auto& prof = profiles[static_cast<size_t>(s)];
        // Layer 1: Hem / Ground (0.05..0.15m total Y)
        const float y1 = nax::sj::aura_anchor_base_y(prof.layers[0].anchor) + prof.layers[0].offset_y;
        REQUIRE(prof.layers[0].anchor == nax::sj::AuraAnchor::Ground);
        REQUIRE(y1 >= 0.05f && y1 <= 0.15f);
        // Layer 2: Rising Ambient (0.25..0.50m total Y)
        const float y2 = nax::sj::aura_anchor_base_y(prof.layers[1].anchor) + prof.layers[1].offset_y;
        REQUIRE(prof.layers[1].anchor == nax::sj::AuraAnchor::LowerSpine);
        REQUIRE(y2 >= 0.25f && y2 <= 0.50f);
        // Layer 3: GroundSigil default (0.02..0.05m total Y, actor-attached, zero floating leaks)
        const float y3 = nax::sj::aura_anchor_base_y(prof.layers[2].anchor) + prof.layers[2].offset_y;
        REQUIRE(prof.layers[2].anchor == nax::sj::AuraAnchor::GroundSigil);
        REQUIRE(!nax::sj::is_hand_aura_anchor(prof.layers[2].anchor));
        REQUIRE(y3 >= 0.02f && y3 <= 0.05f);
        // Layer 1 defaults to 1000905 (Soul Knight Aura) with each school's signature target RGB color;
        // Layers 2 and 3 default disabled (0) so only the clean Soul Knight aura renders out of the box.
        REQUIRE(prof.layers[0].effect_key == 1000905u);
        REQUIRE(prof.layers[0].tint_rgb != nax::sj::kAuraTintNative);
        REQUIRE(prof.layers[1].effect_key == 0u);
        REQUIRE(prof.layers[2].effect_key == 0u);
        for (size_t l = 0; l < nax::sj::kAuraLayerCount; ++l) {
            REQUIRE(!nax::sj::is_aura_effect_blacklisted(prof.layers[l].effect_key, empty_bl));
        }
        // Curated candidate tables also never contain built-in blacklisted keys.
        size_t cnt = 0;
        const auto* cands = nax::sj::aura_candidates_for_school(school, cnt);
        REQUIRE(cands != nullptr && cnt >= 5u);
        REQUIRE(cands[0].effect_key == 1000905u);
        for (size_t i = 0; i < cnt; ++i) {
            REQUIRE(!nax::sj::is_builtin_blacklisted_aura_key(cands[i].effect_key));
        }
    }
    // Engulfing burn fireballs must be permanently blacklisted.
    REQUIRE(nax::sj::is_builtin_blacklisted_aura_key(1000028u));
    REQUIRE(nax::sj::is_builtin_blacklisted_aura_key(1000023u));
    // All four Witch schools must carry distinct default target RGB colors.
    for (size_t a = 0; a < nax::sj::kAuraSchoolCount; ++a) {
        for (size_t b = a + 1u; b < nax::sj::kAuraSchoolCount; ++b) {
            REQUIRE(profiles[a].layers[0].tint_rgb != profiles[b].layers[0].tint_rgb);
        }
    }
}

TEST_CASE(aura_config_ini_roundtrip_and_legacy_key_compatibility) {
    auto cfg = nax::sj::default_config();
    REQUIRE(cfg.aura_mode == nax::sj::AuraMode::CombatOnly);
    REQUIRE(cfg.aura_scale_percent == 100u);
    REQUIRE(cfg.aura_hand_pulse_ms == 900u);

    // Hub steppers 11 (AuraMode), 12 (AuraScalePercent), 13 (AuraHandPulseMs).
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 11, +1));
    REQUIRE(cfg.aura_mode == nax::sj::AuraMode::Off);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 11, +1));
    REQUIRE(cfg.aura_mode == nax::sj::AuraMode::AlwaysOn);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 12, +1));
    REQUIRE(cfg.aura_scale_percent == 105u);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 13, -1));
    REQUIRE(cfg.aura_hand_pulse_ms == 800u);

    // Customize a layer (including custom RGB tint) and blacklist a bad key, then verify exact INI round-trip.
    cfg.aura_profiles[1].layers[2].effect_key = 1000846u;
    cfg.aura_profiles[1].layers[2].anchor = nax::sj::AuraAnchor::LeftHand;
    cfg.aura_profiles[1].layers[2].offset_x = 0.14f;
    cfg.aura_profiles[1].layers[2].offset_y = -0.04f;
    cfg.aura_profiles[1].layers[2].offset_z = 0.06f;
    cfg.aura_profiles[1].layers[2].scale_pct = 35u;
    cfg.aura_profiles[1].layers[2].tint_rgb = 0xC82896u;
    REQUIRE(nax::sj::add_unique_aura_blacklist_key(cfg.aura_blacklisted_keys, 1000999u));

    const std::string ini = nax::sj::serialize_config(cfg);
    REQUIRE(ini.find("[Aura]") != std::string::npos);
    REQUIRE(ini.find("AuraMode=AlwaysOn") != std::string::npos);
    REQUIRE(ini.find("AuraWisdomL3Key=1000846") != std::string::npos);
    REQUIRE(ini.find("AuraWisdomL3Anchor=LeftHand") != std::string::npos);
    REQUIRE(ini.find("AuraWisdomL3Tint=C82896") != std::string::npos);
    REQUIRE(ini.find("AuraBlacklistedKeys=1000999") != std::string::npos);

    const auto rt = nax::sj::parse_config_text(ini);
    REQUIRE(rt.aura_mode == nax::sj::AuraMode::AlwaysOn);
    REQUIRE(rt.aura_scale_percent == 105u);
    REQUIRE(rt.aura_hand_pulse_ms == 800u);
    REQUIRE(rt.aura_profiles[1].layers[2] == cfg.aura_profiles[1].layers[2]);
    REQUIRE(nax::sj::is_aura_effect_blacklisted(1000999u, rt.aura_blacklisted_keys));

    // Legacy INI migration: WitchAmbientAuraIdle=1 maps to AlwaysOn when AuraMode is absent,
    // and legacy WitchAmbientAuraKey=1000846 never crashes or overwrites user-tuned 3-layer keys.
    const auto legacy_only = nax::sj::parse_config_text(
        "[Combat]\nWitchAmbientAuraIdle=1\nWitchAmbientAuraKey=1000846\nWitchAmbientAuraScale=35\n");
    REQUIRE(legacy_only.aura_mode == nax::sj::AuraMode::AlwaysOn);
    REQUIRE(legacy_only.witch_ambient_aura_key == 1000846u);
    REQUIRE(legacy_only.aura_profiles[0].layers[0].effect_key == nax::sj::default_aura_layer_config(nax::sj::WitchSchool::Power, 0u).effect_key);

    const auto mixed = nax::sj::parse_config_text(
        "[Combat]\nWitchAmbientAuraIdle=1\nWitchAmbientAuraKey=1000846\n"
        "[Aura]\nAuraMode=Off\nAuraPowerL1Key=1002031\n");
    REQUIRE(mixed.aura_mode == nax::sj::AuraMode::Off);
    REQUIRE(!mixed.witch_ambient_aura_idle);
    REQUIRE(mixed.aura_profiles[0].layers[0].effect_key == 1002031u);

    const auto always_only = nax::sj::parse_config_text("[Aura]\nAuraMode=AlwaysOn\n");
    REQUIRE(always_only.aura_mode == nax::sj::AuraMode::AlwaysOn);
    REQUIRE(always_only.witch_ambient_aura_idle);
}

TEST_CASE(aura_layer_plan_enforces_modes_school_resolution_and_all_suppressions) {
    nax::sj::AuraEvalInput in{};
    in.mod_enabled = true;
    in.spouse_present = true;
    in.effective_school = nax::sj::WitchSchool::Wisdom;
    // Enable all 3 layers on Wisdom explicitly to exercise full 3-layer gating logic.
    in.profiles[1].layers[1].effect_key = 1001509u;
    in.profiles[1].layers[2].effect_key = 1000592u;
    in.mode = nax::sj::AuraMode::Off;
    {
        const auto p = nax::sj::evaluate_aura_layer_plan(in);
        REQUIRE(!p.any_active);
        REQUIRE(!p.layers[0].want_active && !p.layers[1].want_active && !p.layers[2].want_active);
    }

    // CombatOnly: off while exploring, active in combat.
    in.mode = nax::sj::AuraMode::CombatOnly;
    in.in_combat = false;
    REQUIRE(!nax::sj::evaluate_aura_layer_plan(in).any_active);
    in.in_combat = true;
    {
        const auto p = nax::sj::evaluate_aura_layer_plan(in);
        REQUIRE(p.any_active);
        REQUIRE(p.layers[0].want_active && p.layers[1].want_active && p.layers[2].want_active);
    }

    // AlwaysOn while running (not stationary, not in combat): L1 + L2 active, L3 suppressed.
    in.mode = nax::sj::AuraMode::AlwaysOn;
    in.in_combat = false;
    in.is_casting = false;
    in.is_stationary_idle = false;
    {
        const auto p = nax::sj::evaluate_aura_layer_plan(in);
        REQUIRE(p.layers[0].want_active && p.layers[1].want_active && !p.layers[2].want_active);
    }
    // Stationary idle enables Layer 3 accent.
    in.is_stationary_idle = true;
    REQUIRE(nax::sj::evaluate_aura_layer_plan(in).layers[2].want_active);

    // Optional LeftHand/RightHand anchors on ANY layer (L1/L2/L3) must stay off while moving in combat.
    in.profiles[1].layers[0].anchor = nax::sj::AuraAnchor::RightHand;
    in.profiles[1].layers[2].anchor = nax::sj::AuraAnchor::LeftHand;
    in.is_stationary_idle = false;
    in.in_combat = true;
    in.is_casting = false;
    {
        const auto p = nax::sj::evaluate_aura_layer_plan(in);
        REQUIRE(!p.layers[0].want_active);
        REQUIRE(!p.layers[2].want_active);
    }
    in.is_casting = true;
    {
        const auto p = nax::sj::evaluate_aura_layer_plan(in);
        REQUIRE(p.layers[0].want_active && p.layers[0].is_hand_oneshot);
        REQUIRE(p.layers[2].want_active && p.layers[2].is_hand_oneshot);
    }
    // Low scale floor (5% layer scale at 50% global scale) clamps cleanly to 0.05f.
    in.global_scale_pct = 50u;
    in.profiles[1].layers[1].scale_pct = 5u;
    REQUIRE(nax::sj::evaluate_aura_layer_plan(in).layers[1].effective_scale >= 0.049f);
    REQUIRE(nax::sj::evaluate_aura_layer_plan(in).layers[1].effective_scale <= 0.051f);

    // Every hard suppression flag must disable all 3 layers cleanly (even during Tuner preview).
    in.tuner_preview_active = true;
    in.tuner_school = nax::sj::WitchSchool::Power;
    in.tuner_layer_idx = 0u;
    REQUIRE(nax::sj::evaluate_aura_layer_plan(in).layers[0].want_active);
    REQUIRE(!nax::sj::evaluate_aura_layer_plan(in).layers[1].want_active); // isolated preview

    auto check_suppressed = [&](auto mutator) {
        auto copy = in;
        mutator(copy);
        const auto p = nax::sj::evaluate_aura_layer_plan(copy);
        REQUIRE(!p.any_active);
        REQUIRE(!p.layers[0].want_active && !p.layers[1].want_active && !p.layers[2].want_active);
    };
    check_suppressed([](auto& x) { x.suppressed_cutscene = true; });
    check_suppressed([](auto& x) { x.suppressed_riding = true; });
    check_suppressed([](auto& x) { x.suppressed_romance = true; });
    check_suppressed([](auto& x) { x.suppressed_wardrobe = true; });
    check_suppressed([](auto& x) { x.spouse_present = false; });
    check_suppressed([](auto& x) { x.mod_enabled = false; });
}

TEST_CASE(aura_sync_ops_detaches_old_key_first_and_reattaches_shared_surviving_layers) {
    // Scenario 1: Layer 1 and Layer 2 share key 1000343; Layer 1 switches to 1002031.
    // Engine FnClientRemoveEffect removes all matching key 1000343 entries, so Layer 2 MUST re-attach.
    std::array<nax::sj::AuraAttachedLayerState, nax::sj::kAuraLayerCount> cur{};
    cur[0] = {true, 1000343u, nax::sj::AuraAnchor::Ground, 0.0f, 0.08f, 0.0f, 0.22f};
    cur[1] = {true, 1000343u, nax::sj::AuraAnchor::LowerSpine, 0.0f, 0.35f, 0.0f, 0.18f};
    cur[2] = {true, 1000463u, nax::sj::AuraAnchor::GroundSigil, 0.0f, 0.03f, 0.0f, 0.20f};

    nax::sj::AuraLayerPlan plan{};
    plan.any_active = true;
    plan.layers[0] = {true, 1002031u, nax::sj::AuraAnchor::Ground, 0.0f, 0.08f, 0.0f, 0.22f, nax::sj::kAuraTintNative, false};
    plan.layers[1] = {true, 1000343u, nax::sj::AuraAnchor::LowerSpine, 0.0f, 0.35f, 0.0f, 0.18f, nax::sj::kAuraTintNative, false};
    plan.layers[2] = {true, 1000463u, nax::sj::AuraAnchor::GroundSigil, 0.0f, 0.03f, 0.0f, 0.20f, nax::sj::kAuraTintNative, false};

    const auto ops = nax::sj::compute_aura_sync_ops(0x1111u, 0x1111u, cur, plan);
    REQUIRE(!ops.host_changed);
    REQUIRE(ops.remove_count == 1u);
    REQUIRE(ops.remove_keys[0] == 1000343u);
    REQUIRE(ops.detach_state_layer[0] && ops.attach_layer[0]);
    REQUIRE(ops.detach_state_layer[1] && ops.attach_layer[1]);  // shared-key surviving layer re-attached!
    REQUIRE(!ops.detach_state_layer[2] && !ops.attach_layer[2]); // untouched layer stays live!

    // Scenario 2: Full suppression detaches all distinct keys once.
    nax::sj::AuraLayerPlan empty_plan{};
    const auto off_ops = nax::sj::compute_aura_sync_ops(0x1111u, 0x1111u, cur, empty_plan);
    REQUIRE(off_ops.remove_count == 2u); // 1000343 deduplicated + 1000463
    REQUIRE(off_ops.detach_state_layer[0] && off_ops.detach_state_layer[1] && off_ops.detach_state_layer[2]);
    REQUIRE(!off_ops.attach_layer[0] && !off_ops.attach_layer[1] && !off_ops.attach_layer[2]);

    // Scenario 3: Host actor despawned/swapped clears state without removing against stale host.
    const auto swap_ops = nax::sj::compute_aura_sync_ops(0x1111u, 0x2222u, cur, plan);
    REQUIRE(swap_ops.host_changed);
    REQUIRE(swap_ops.remove_count == 0u);
    REQUIRE(swap_ops.detach_state_layer[0] && swap_ops.detach_state_layer[1] && swap_ops.detach_state_layer[2]);
    REQUIRE(swap_ops.attach_layer[0] && swap_ops.attach_layer[1] && swap_ops.attach_layer[2]);
}

TEST_CASE(aura_candidate_and_valid_key_steppers_skip_blacklisted_keys) {
    const std::vector<uint32_t> sorted_valid = {1000097u, 1000100u, 1000200u, 1001054u, 1001353u, 1002000u, 1002397u};
    const std::vector<uint32_t> user_bl = {1000200u};

    // Forward from 1000100 skips user-blacklisted 1000200 and built-in 1001054/1001353 -> lands on 1002000.
    REQUIRE(nax::sj::step_valid_effect_key(sorted_valid, 1000100u, +1, user_bl) == 1002000u);
    // Forward from 1002000 skips built-in 1002397 and 1000097 -> wraps to 1000100.
    REQUIRE(nax::sj::step_valid_effect_key(sorted_valid, 1002000u, +1, user_bl) == 1000100u);
    // Backward from 1000100 wraps cleanly to 1002000.
    REQUIRE(nax::sj::step_valid_effect_key(sorted_valid, 1000100u, -1, user_bl) == 1002000u);

    // Candidate stepper skips user-blacklisted candidate cleanly and exposes real engine asset names.
    const std::vector<uint32_t> cand_bl = {1002162u};
    REQUIRE(nax::sj::step_aura_candidate_key(nax::sj::WitchSchool::Power, 1000905u, +1, cand_bl) == 1000196u);
    REQUIRE(std::string(nax::sj::find_aura_engine_name(1000905u)) == "pafx_soulknight_aura_switch_02");
    REQUIRE(std::string(nax::sj::find_aura_engine_name(1002162u)) == "fx_fire_c_tpl_fire1");
    REQUIRE(std::string(nax::sj::find_aura_engine_name(1001610u)) == "fx_lightning_spark_loop_medium");
    REQUIRE(std::string(nax::sj::find_aura_engine_name(0u)).empty());
}

TEST_CASE(aura_tint_hex_presets_and_sync_ops_reattach_on_color_change) {
    REQUIRE(nax::sj::format_aura_tint_hex(nax::sj::kAuraTintNative) == "Native");
    REQUIRE(nax::sj::format_aura_tint_hex(0xDC1C14u) == "DC1C14");
    REQUIRE(nax::sj::parse_aura_tint_hex("Native", 0x112233u) == nax::sj::kAuraTintNative);
    REQUIRE(nax::sj::parse_aura_tint_hex("#38b8ff", 0u) == 0x38B8FFu);
    REQUIRE(nax::sj::parse_aura_tint_hex("0x9B2CE8", 0u) == 0x9B2CE8u);
    REQUIRE(nax::sj::parse_aura_tint_hex("invalid", 0xDC1C14u) == 0xDC1C14u);

    // Preset cycling advances cleanly from Native -> Crimson Fire -> Ice Frost Blue and back.
    const uint32_t first = nax::sj::step_aura_tint_preset(nax::sj::kAuraTintNative, +1);
    REQUIRE(first == 0xDC1C14u);
    const uint32_t second = nax::sj::step_aura_tint_preset(first, +1);
    REQUIRE(second == 0x38B8FFu);
    REQUIRE(nax::sj::step_aura_tint_preset(second, -1) == 0xDC1C14u);

    // Changing ONLY tint_rgb on an attached layer updates target material color live in-place
    // when live tint override is available, and falls back to detach + re-attach otherwise.
    std::array<nax::sj::AuraAttachedLayerState, nax::sj::kAuraLayerCount> cur{};
    cur[0] = {true, 1000905u, nax::sj::AuraAnchor::Ground, 0.0f, 0.06f, -0.02f, 0.55f, 0x38B8FFu};
    nax::sj::AuraLayerPlan plan{};
    plan.any_active = true;
    plan.layers[0] = {true, 1000905u, nax::sj::AuraAnchor::Ground, 0.0f, 0.06f, -0.02f, 0.55f, 0xDC1C14u, false};

    const auto ops = nax::sj::compute_aura_sync_ops(0x2222u, 0x2222u, cur, plan, true);
    REQUIRE(ops.remove_count == 0u);
    REQUIRE(!ops.detach_state_layer[0] && !ops.attach_layer[0]);
    REQUIRE(ops.update_tint_layer[0]);

    const auto ops_fb = nax::sj::compute_aura_sync_ops(0x2222u, 0x2222u, cur, plan, false);
    REQUIRE(ops_fb.remove_count == 1u && ops_fb.remove_keys[0] == 1000905u);
    REQUIRE(ops_fb.detach_state_layer[0] && ops_fb.attach_layer[0] && !ops_fb.update_tint_layer[0]);

    // Pass 2 shared-key promotion must clear update_tint_layer so flags stay mutually exclusive.
    cur[1] = {true, 1000905u, nax::sj::AuraAnchor::LowerSpine, 0.0f, 0.33f, 0.0f, 0.45f, 0x38B8FFu};
    plan.layers[0].effect_key = 1002162u;
    plan.layers[1] = {true, 1000905u, nax::sj::AuraAnchor::LowerSpine, 0.0f, 0.33f, 0.0f, 0.45f, 0xDC1C14u, false};
    const auto ops_shared = nax::sj::compute_aura_sync_ops(0x2222u, 0x2222u, cur, plan, true);
    REQUIRE(ops_shared.remove_count == 1u && ops_shared.remove_keys[0] == 1000905u);
    REQUIRE(ops_shared.detach_state_layer[1] && ops_shared.attach_layer[1] && !ops_shared.update_tint_layer[1]);
}

TEST_CASE(aura_ini_auto_upgrades_blacklisted_flare_keys_without_clobbering_custom_keys) {
    // Legacy/v1 test INI containing lens-flare/water/bug keys must auto-upgrade those slots
    // to verified flare-free defaults while preserving valid non-blacklisted user keys.
    const auto cfg = nax::sj::parse_config_text(
        "[Aura]\n"
        "AuraMode=AlwaysOn\n"
        "AuraPowerL1Key=1000343\n"   // blacklisted lens flare -> key upgraded, custom scale preserved
        "AuraPowerL1Scale=72\n"
        "AuraWisdomL1Key=1000578\n"  // blacklisted flare -> upgraded
        "AuraWisdomL2Key=1000399\n"  // blacklisted ground water -> upgraded
        "AuraModestyL2Key=1000416\n" // blacklisted leaf bug -> upgraded
        "AuraGoodnessL1Key=1000533\n" // valid user-tuned aura -> preserved!
        "AuraGoodnessL1Scale=64\n");

    REQUIRE(cfg.aura_profiles[0].layers[0].effect_key == nax::sj::default_aura_layer_config(nax::sj::WitchSchool::Power, 0u).effect_key);
    REQUIRE(cfg.aura_profiles[0].layers[0].scale_pct == 72u);
    REQUIRE(cfg.aura_profiles[1].layers[0].effect_key == nax::sj::default_aura_layer_config(nax::sj::WitchSchool::Wisdom, 0u).effect_key);
    REQUIRE(cfg.aura_profiles[1].layers[1].effect_key == nax::sj::default_aura_layer_config(nax::sj::WitchSchool::Wisdom, 1u).effect_key);
    REQUIRE(cfg.aura_profiles[3].layers[1].effect_key == nax::sj::default_aura_layer_config(nax::sj::WitchSchool::Modesty, 1u).effect_key);
    REQUIRE(cfg.aura_profiles[2].layers[0].effect_key == 1000533u);
    REQUIRE(cfg.aura_profiles[2].layers[0].scale_pct == 64u);
}

TEST_CASE(civilian_fear_recovery_never_spams_calm_follow_when_peaceful_out_of_combat) {
    // Peaceful standing Elowen: enemies=0, calm reaction, s1=0xEA57D1F4 or 0xFD1310D9, spAct=2.
    // Must NEVER trigger ClearDetectTarget or OnPartyJoinFollow resets out of combat.
    const auto calm_ea = nax::sj::evaluate_civilian_fear_recovery(false, true, 0xEA57D1F4u, 2u, false);
    REQUIRE(!calm_ea.clear_detect_target && !calm_ea.send_calm_follow);

    const auto calm_fd = nax::sj::evaluate_civilian_fear_recovery(false, true, 0xFD1310D9u, 2u, false);
    REQUIRE(!calm_fd.clear_detect_target && !calm_fd.send_calm_follow);

    // During active combat, spAct=2 or 0xFD1310D9 triggers stuck-draw-stance/panic recovery.
    const auto combat_sp2 = nax::sj::evaluate_civilian_fear_recovery(false, true, 0xEA57D1F4u, 2u, true);
    REQUIRE(combat_sp2.clear_detect_target && combat_sp2.send_calm_follow);

    const auto combat_fd = nax::sj::evaluate_civilian_fear_recovery(false, true, 0xFD1310D9u, 0u, true);
    REQUIRE(combat_fd.clear_detect_target && combat_fd.send_calm_follow);

    // Active fear detect reaction clears detect target cleanly even if enemies==0; strict panic states always recover.
    const auto fear_react = nax::sj::evaluate_civilian_fear_recovery(true, true, 0xEA57D1F4u, 0u, false);
    REQUIRE(fear_react.clear_detect_target && !fear_react.send_calm_follow);

    const auto strict_cower = nax::sj::evaluate_civilian_fear_recovery(false, true, 0xCFFF126Bu, 0u, false);
    REQUIRE(strict_cower.clear_detect_target && strict_cower.send_calm_follow);
}

TEST_CASE(format_spouse_speaker_name_respects_gender_display_name_and_witch_names) {
    // Canonical Witches always resolve to their proper names.
    REQUIRE(nax::sj::format_spouse_speaker_name("NHW_Unique_Witch_Wisdom_Store", "Elowen (Wisdom Witch)", nax::sj::NpcGender::Female, true) == "Elowen");
    REQUIRE(nax::sj::format_spouse_speaker_name("NHW_Unique_Witch_Power_Store", "", nax::sj::NpcGender::Female, true) == "Areciel");

    // Non-Witch male spouse with a cleaned display name strips trailing numeric IDs and _Store/_Shop tags (never "Wife").
    REQUIRE(nax::sj::format_spouse_speaker_name("NHM_Island_Merchant_01", "NHM_Island_Merchant_Store", nax::sj::NpcGender::Male, false) == "Island Merchant");
    REQUIRE(nax::sj::clean_npc_display_name("NHM_Unique_Turnuli_200010254") == "Turnuli");
    REQUIRE(nax::sj::format_spouse_speaker_name("NHM_Unique_Turnuli_200010254", "Turnuli 200010254", nax::sj::NpcGender::Male, false) == "Turnuli");
    REQUIRE(nax::sj::clean_npc_display_name("NHM_Hernand_Blacksmith_Store_200010254") == "Hernand Blacksmith");

    // Non-Witch male spouse with only raw internal underscore token falls back to "Husband", never "Wife".
    REQUIRE(nax::sj::format_spouse_speaker_name("NHM_Generic_01", "", nax::sj::NpcGender::Male, false) == "Husband");
    REQUIRE(nax::sj::format_spouse_speaker_name("NHM_Generic_01", "Married Spouse", nax::sj::NpcGender::Male, false) == "Husband");

    // Female and unknown gender fallbacks stay accurate.
    REQUIRE(nax::sj::format_spouse_speaker_name("NHW_Generic_01", "", nax::sj::NpcGender::Female, false) == "Wife");
    REQUIRE(nax::sj::format_spouse_speaker_name("NPC_Generic_01", "", nax::sj::NpcGender::Unknown, false) == "Spouse");
}

TEST_CASE(compute_effective_ui_scale_handles_auto_dldsr_4k_and_manual_clamping) {
    // Auto at 1080p @ 96 DPI stays 1.0x.
    REQUIRE(std::fabs(nax::sj::compute_effective_ui_scale(0u, 96, 1080) - 1.0f) < 1e-3f);

    // Auto on 2K (1440p) @ 96 DPI scales up gently (~1.167x).
    const float sc_1440 = nax::sj::compute_effective_ui_scale(0u, 96, 1440);
    REQUIRE(sc_1440 > 1.10f && sc_1440 < 1.25f);

    // Auto on 2K + 2.25x DLDSR (2160p) @ 96 DPI scales up to 1.50x so Hub text is clearly readable.
    const float sc_2160 = nax::sj::compute_effective_ui_scale(0u, 96, 2160);
    REQUIRE(std::fabs(sc_2160 - 1.50f) < 1e-3f);

    // Manual override honors exact percentage and clamps into [75%, 200%].
    REQUIRE(std::fabs(nax::sj::compute_effective_ui_scale(150u, 96, 1080) - 1.50f) < 1e-3f);
    REQUIRE(std::fabs(nax::sj::compute_effective_ui_scale(40u, 96, 1080) - 0.75f) < 1e-3f);
    REQUIRE(std::fabs(nax::sj::compute_effective_ui_scale(300u, 96, 1080) - 2.00f) < 1e-3f);
}

TEST_CASE(config_ui_scale_percent_round_trips_and_steps_cleanly) {
    auto cfg = nax::sj::default_config();
    REQUIRE(cfg.ui_scale_percent == 0u);

    // Stepping forward from Auto (0) hits 75%, then 85%, then 100%, and stepping backward wraps to 200%.
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 14, +1));
    REQUIRE(cfg.ui_scale_percent == 75u);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 14, +1));
    REQUIRE(cfg.ui_scale_percent == 85u);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 14, -1));
    REQUIRE(cfg.ui_scale_percent == 75u);
    REQUIRE(nax::sj::apply_hub_step_field(cfg, 14, -1));
    REQUIRE(cfg.ui_scale_percent == 0u);

    cfg.ui_scale_percent = 140u;
    const std::string ini = nax::sj::serialize_config(cfg);
    REQUIRE(ini.find("UiScalePercent=140") != std::string::npos);
    const auto parsed = nax::sj::parse_config_text(ini);
    REQUIRE(parsed.ui_scale_percent == 140u);

    const auto parsed_auto = nax::sj::parse_config_text("[General]\nUiScalePercent=Auto\n");
    REQUIRE(parsed_auto.ui_scale_percent == 0u);
}

TEST_CASE(hub_lang_table_parses_utf8_bom_cjk_placeholders_and_falls_back_cleanly) {
    nax::sj::HubLangTable tbl{};
    const std::string bom_ini =
        "\xEF\xBB\xBF"
        "; comment line\n"
        "[Header]\n"
        "Tab_Companion = \xE4\xBC\xB4\xE4\xBE\xA3\n" // 伴侣 (UTF-8)
        "set_auto_pct = \xE8\x87\xAA\xE5\x8A\xA8 ({0}%)\n" // 自动 ({0}%)
        "empty_key =   \n";
    tbl.parse_utf8_text(bom_ini);

    REQUIRE(std::wstring(tbl.tr("tab_companion", L"Companion")) == L"\u4F34\u4FA3");
    REQUIRE(tbl.format1("set_auto_pct", L"Auto ({0}%)", L"150") == L"\u81EA\u52A8 (150%)");
    // Empty and missing keys always fall back to English cleanly.
    REQUIRE(std::wstring(tbl.tr("empty_key", L"Fallback")) == L"Fallback");
    REQUIRE(std::wstring(tbl.tr("nonexistent_key", L"English Default")) == L"English Default");

    // Default template parses cleanly with full coverage of core Hub keys.
    nax::sj::HubLangTable def_tbl{};
    def_tbl.parse_utf8_text(nax::sj::build_hub_lang_template_ini());
    REQUIRE(def_tbl.entry_count() >= 100u);
    REQUIRE(std::wstring(def_tbl.tr("tab_settings", L"")) == L"Settings");
    REQUIRE(std::wstring(def_tbl.tr("set_ui_scale", L"")) == L"UI & Subtitle Scale (DLDSR / 4K)");

    // Built-in German ("de") and external Simplified Chinese ("zh-cn") packs parse cleanly and cover core keys.
    nax::sj::HubLangTable de_tbl{};
    de_tbl.load_builtin("de");
    REQUIRE(de_tbl.entry_count() >= 100u);
    REQUIRE(std::wstring(de_tbl.tr("tab_settings", L"")) == L"Einstellungen");
    REQUIRE(std::wstring(de_tbl.tr("set_language", L"")) == L"Hub-Sprache");

    nax::sj::HubLangTable zh_tbl{};
    zh_tbl.parse_utf8_text(nax::sj::external_chinese_lang_ini_text());
    REQUIRE(zh_tbl.entry_count() >= 100u);
    REQUIRE(std::wstring(zh_tbl.tr("tab_settings", L"")) == L"\u8BBE\u7F6E");
    REQUIRE(std::wstring(zh_tbl.tr("set_language", L"")) == L"\u754C\u9762\u8BED\u8A00");

    // Language code normalization and config round-trip (built-in en/de and external codes like zh-cn, pt-br).
    auto lcfg = nax::sj::default_config();
    REQUIRE(lcfg.language_code == "en");
    lcfg.language_code = "zh_CN";
    const std::string lini = nax::sj::serialize_config(lcfg);
    REQUIRE(lini.find("Language=zh-cn") != std::string::npos);
    REQUIRE(nax::sj::parse_config_text(lini).language_code == "zh-cn");
    REQUIRE(nax::sj::parse_config_text("[General]\nLanguage=de\n").language_code == "de");
    REQUIRE(nax::sj::parse_config_text("[General]\nLanguage=pt-BR\n").language_code == "pt-br");
    REQUIRE(nax::sj::parse_config_text("[General]\nLanguage=../bad\n").language_code == "en");
}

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
    if (argc == 3 && std::strcmp(argv[1], "--write-lang-template") == 0) {
        std::ofstream out(argv[2], std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            std::fprintf(stderr, "Failed to open output lang template path: %s\n", argv[2]);
            return 2;
        }
        const std::string content = nax::sj::build_hub_lang_template_ini();
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!out.good()) {
            std::fprintf(stderr, "Failed to write output lang template path: %s\n", argv[2]);
            return 2;
        }
        return 0;
    }
    if (argc == 3 && std::strcmp(argv[1], "--write-lang-zh") == 0) {
        std::ofstream out(argv[2], std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            std::fprintf(stderr, "Failed to open output zh lang path: %s\n", argv[2]);
            return 2;
        }
        const std::string content = nax::sj::external_chinese_lang_ini_text();
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!out.good()) {
            std::fprintf(stderr, "Failed to write output zh lang path: %s\n", argv[2]);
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
