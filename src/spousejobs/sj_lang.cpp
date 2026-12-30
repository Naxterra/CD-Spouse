#include "sj_lang.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace nax::sj {

namespace {

std::string trim_ascii(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) {
        ++b;
    }
    size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) {
        --e;
    }
    return s.substr(b, e - b);
}

std::string lower_ascii(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

std::wstring utf8_to_wide_lang(const std::string& s) {
    if (s.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

std::string unescape_value(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 1 < raw.size()) {
            const char nx = raw[i + 1];
            if (nx == 'n') {
                out.push_back('\n');
                ++i;
                continue;
            }
            if (nx == 't') {
                out.push_back('\t');
                ++i;
                continue;
            }
            if (nx == '\\') {
                out.push_back('\\');
                ++i;
                continue;
            }
        }
        out.push_back(raw[i]);
    }
    return out;
}

std::wstring replace_placeholder(std::wstring tpl, const wchar_t* token, const std::wstring& val) {
    const size_t tlen = std::char_traits<wchar_t>::length(token);
    if (tlen == 0) {
        return tpl;
    }
    size_t pos = 0;
    while ((pos = tpl.find(token, pos)) != std::wstring::npos) {
        tpl.replace(pos, tlen, val);
        pos += val.size();
    }
    return tpl;
}

} // namespace

void HubLangTable::load_builtin(const std::string& code) {
    const std::string norm = normalize_language_code(code);
    if (norm == "de") {
        parse_utf8_text(builtin_german_lang_ini_text());
    } else {
        entries_.clear();
    }
}

void HubLangTable::parse_utf8_text(const std::string& utf8_text) {
    entries_.clear();
    size_t start = 0;
    // Strip UTF-8 BOM if present.
    if (utf8_text.size() >= 3 &&
        static_cast<unsigned char>(utf8_text[0]) == 0xEFu &&
        static_cast<unsigned char>(utf8_text[1]) == 0xBBu &&
        static_cast<unsigned char>(utf8_text[2]) == 0xBFu) {
        start = 3;
    }

    size_t pos = start;
    while (pos < utf8_text.size()) {
        size_t eol = utf8_text.find('\n', pos);
        if (eol == std::string::npos) {
            eol = utf8_text.size();
        }
        std::string line = utf8_text.substr(pos, eol - pos);
        pos = (eol < utf8_text.size()) ? (eol + 1) : eol;

        const std::string trimmed = trim_ascii(line);
        if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#' || trimmed[0] == '[') {
            continue;
        }
        const size_t eq = trimmed.find('=');
        if (eq == std::string::npos || eq == 0) {
            continue;
        }
        const std::string key = lower_ascii(trim_ascii(trimmed.substr(0, eq)));
        if (key.empty()) {
            continue;
        }
        const std::string val_utf8 = unescape_value(trim_ascii(trimmed.substr(eq + 1)));
        if (val_utf8.empty()) {
            continue;
        }
        std::wstring val_w = utf8_to_wide_lang(val_utf8);
        if (!val_w.empty()) {
            entries_[key] = std::move(val_w);
        }
    }
}

const wchar_t* HubLangTable::tr(const char* key, const wchar_t* fallback) const noexcept {
    if (!key || key[0] == '\0' || entries_.empty()) {
        return fallback ? fallback : L"";
    }
    try {
        const auto it = entries_.find(lower_ascii(key));
        if (it != entries_.end() && !it->second.empty()) {
            return it->second.c_str();
        }
    } catch (...) {
    }
    return fallback ? fallback : L"";
}

std::wstring HubLangTable::format1(
    const char* key,
    const wchar_t* fallback_tpl,
    const std::wstring& arg0) const {
    return replace_placeholder(std::wstring(tr(key, fallback_tpl)), L"{0}", arg0);
}

std::wstring HubLangTable::format2(
    const char* key,
    const wchar_t* fallback_tpl,
    const std::wstring& arg0,
    const std::wstring& arg1) const {
    std::wstring s = replace_placeholder(std::wstring(tr(key, fallback_tpl)), L"{0}", arg0);
    return replace_placeholder(std::move(s), L"{1}", arg1);
}

std::string build_hub_lang_template_ini() {
    std::ostringstream out;
    out << "; Nax-SpouseJobs Translation Template (UTF-8)\n";
    out << ";\n";
    out << "; How to create a standalone translation:\n";
    out << ";   1. Copy this file to: NaxSpouseJobs_lang\\<code>.ini  (for example: NaxSpouseJobs_lang\\zh-cn.ini or NaxSpouseJobs_lang\\pt-br.ini)\n";
    out << ";   2. Save the file as UTF-8 (with or without BOM).\n";
    out << ";   3. Translate the text on the right side of '='. Keep {0} and {1} placeholders intact.\n";
    out << ";   4. Any missing or blank key automatically falls back to English.\n";
    out << ";   5. Reopen the in-game Ctrl+F2 Hub -> Settings -> Hub Language and cycle to your language,\n";
    out << ";      or set Language=pt-br in NaxSpouseJobs.ini.\n\n";
    out << "[Meta]\n";
    out << "; Optional display name shown in the Hub Language selector (e.g. Deutsch, 中文, Português (BR)).\n";
    out << "lang_name=English\n\n";

    out << "[Header]\n";
    out << "status_paused=Paused\n";
    out << "status_away=Spouse Away\n";
    out << "status_following=Following\n";
    out << "status_nearby=Nearby\n";
    out << "tab_companion=Companion\n";
    out << "tab_wardrobe=Wardrobe\n";
    out << "tab_loadout=Loadout\n";
    out << "tab_settings=Settings\n";
    out << "tab_hotkeys=Hotkeys\n";
    out << "footer_legend=[{0}] Toggle   |   [ESC] Close   |   Drag header to move   |   Nax-SpouseJobs v2.4.4\n\n";

    out << "[Companion]\n";
    out << "mind_autonomy_on=Autonomous mind active\n";
    out << "mind_autonomy_off=Reactive mind active (autonomy paused)\n";
    out << "mind_last_choice=Last choice: {0}\n";
    out << "act_summon_title=Summon to Me\n";
    out << "act_summon_sub=Warp your married spouse beside you anywhere\n";
    out << "act_summon_badge_near=Nearby\n";
    out << "act_summon_badge_away=Summon\n";
    out << "act_witch_shop_title=Witch Shop & Workshop\n";
    out << "act_merchant_shop_title=Spouse Merchant Shop\n";
    out << "act_witch_shop_sub=Buy / Sell goods, embed & extract Abyss Gears\n";
    out << "act_merchant_shop_sub=Buy or sell items directly with your married merchant spouse\n";
    out << "btn_buy_shop=Buy Shop\n";
    out << "btn_sell=Sell\n";
    out << "btn_sell_items=Sell Items\n";
    out << "btn_embed=Embed\n";
    out << "btn_extract=Extract\n";
    out << "act_no_shop_title=Spouse Shop\n";
    out << "act_no_shop_sub=Current spouse has no shop or workshop inventory\n";
    out << "badge_no_shop=No Shop\n";
    out << "badge_away=Away\n";
    out << "act_follow_stop=Stop Following\n";
    out << "act_follow_start=Follow Me\n";
    out << "act_follow_sub=Travel and fight together in your party\n";
    out << "badge_following=Following\n";
    out << "badge_idle=Idle\n";
    out << "act_combat_title=Combat Stance\n";
    out << "act_combat_sub_passive=Stays safely out of fights\n";
    out << "act_combat_sub_fight=Fights beside you (Witches cast elemental magic)\n";
    out << "badge_passive=Passive\n";
    out << "badge_fight=Fight\n";
    out << "act_ride_title=Ride Together\n";
    out << "act_ride_sub=Mount or dismount your Horse or Wyvern together\n";
    out << "badge_auto=Auto\n";
    out << "badge_manual=Manual\n";
    out << "act_banter_title=Speak Banter\n";
    out << "act_banter_sub=Play a voiced spouse bark or custom subtitle line\n";
    out << "badge_play=Play\n";
    out << "act_wardrobe_title=Customize Outfit\n";
    out << "act_wardrobe_sub=Browse visual outfit thumbnails and hairstyles live\n";
    out << "badge_wardrobe=Wardrobe  >\n";
    out << "btn_equip_weapon=Equip Saved Weapon\n";
    out << "btn_save_diag=Save Diagnostic Log\n\n";

    out << "[Wardrobe]\n";
    out << "slot_top=Top\n";
    out << "slot_legs=Legs\n";
    out << "slot_gloves=Gloves\n";
    out << "slot_boots=Boots\n";
    out << "slot_head=Head\n";
    out << "slot_cloak=Cloak\n";
    out << "slot_jacket=Jacket\n";
    out << "slot_vest=Vest\n";
    out << "slot_shoulder=Shldr\n";
    out << "slot_belt=Belt\n";
    out << "slot_mask=Mask\n";
    out << "slot_acc=Acc\n";
    out << "slot_ear=Ear\n";
    out << "slot_under=Under\n";
    out << "slot_hair=Hair\n";
    out << "slot_part=Part\n";
    out << "wardrobe_summon_btn=Summon Spouse\n";
    out << "wardrobe_search_hint=Search by name or style (e.g. Black, Witch, Hood)...\n";
    out << "wardrobe_previews_only=Previews Only\n";
    out << "wardrobe_all_npc=All (+NPC)\n";
    out << "wardrobe_random=Random\n";
    out << "wardrobe_hide_slot=Hide Slot\n";
    out << "wardrobe_reset_slot=Reset Slot\n";
    out << "wardrobe_reset_all=Reset All\n";
    out << "wardrobe_empty_slot=No outfits loaded for this slot.\n";
    out << "wardrobe_empty_preview_search=No preview outfits match - click 'Previews Only' to search NPC outfits too.\n";
    out << "wardrobe_empty_search=No outfits match your search.\n";
    out << "wardrobe_empty_preview=No 2D preview icons match - click 'Previews Only' to include NPC-only outfits.\n";
    out << "wardrobe_wearing=Wearing: {0}\n";
    out << "wardrobe_slot_hidden=Slot Hidden\n";
    out << "wardrobe_default=Default: {0}\n";
    out << "wardrobe_hint_live=Click any tile to equip live\n";
    out << "wardrobe_hint_away=Approach or summon your spouse to customize\n\n";

    out << "[Loadout]\n";
    out << "loadout_cat_focus=Focus\n";
    out << "loadout_cat_relic=Relic\n";
    out << "loadout_cat_vestment=Vestment\n";
    out << "loadout_cat_talisman=Talisman\n";
    out << "loadout_search_hint=Filter loadout items by name or stat...\n";
    out << "loadout_clear_slot=Clear Slot\n";
    out << "loadout_equipped_badge=EQUIPPED\n";
    out << "loadout_none=None\n";
    out << "loadout_native=Native\n";
    out << "loadout_aura_both=Party Rush + Regen\n";
    out << "loadout_aura_rush=Party Rush\n";
    out << "loadout_aura_regen=Regen\n";
    out << "loadout_footer=Wardrobe owns visuals; Loadout boosts her native spellset with power, haste, wards & auras.\n\n";

    out << "[Settings]\n";
    out << "set_auto_pct=Auto ({0}%)\n";
    out << "set_enabled=Mod Enabled (Master Switch)\n";
    out << "set_language=Hub Language\n";
    out << "set_ui_scale=UI & Subtitle Scale (DLDSR / 4K)\n";
    out << "set_preserve_witches=Keep Witch Shops After Marriage\n";
    out << "set_preserve_all_jobs=Keep All Job NPC Services\n";
    out << "set_live_guard=Live Married Interaction Guard\n";
    out << "set_romance=Spouse Romance (Hug & Kiss)\n";
    out << "set_real_lip_kiss=Real Lip-to-Lip Kiss (Replaces Cheek Kiss)\n";
    out << "set_relabel_kiss=Relabel 'Cheek Kiss' Prompt to 'Kiss'\n";
    out << "set_companion_orders=Companion Follow Radial Orders\n";
    out << "set_auto_follow=Auto-Follow When Summoned\n";
    out << "set_affection_buff=Affection Buff on Hug / Kiss\n";
    out << "set_fix_pronouns=Fix NPC Chat Pronouns (he / she)\n";
    out << "set_banter=Spouse Banter & Greetings\n";
    out << "set_native_barks=Voiced Vanilla Spouse Barks\n";
    out << "set_subtitle_bar=Subtitle Banter Bar\n";
    out << "set_custom_voices=Custom Voiced Banter Packs (.wav)\n";
    out << "set_witch_voice_profile=Witch Banter & Voice Pack\n";
    out << "set_spouse_combat=Spouse Combat Stance Control\n";
    out << "set_sync_aggro=Assist Player Targets in Combat\n";
    out << "set_witch_magic=Witch Elemental Combat Magic\n";
    out << "set_witch_school_override=Witch Elemental School (Non-Witch)\n";
    out << "set_witch_blessing=Witch Elemental Player Blessing\n";
    out << "set_aura_mode=Witch Elemental Aura Mode\n";
    out << "set_aura_scale=Witch Elemental Aura Scale\n";
    out << "set_aura_pulse=Aura Hand Accent Pulse Interval\n";
    out << "set_auto_equip_weapon=Auto-Equip Saved Spouse Weapon\n";
    out << "set_ride_together=Ride Together (Horse & Wyvern)\n";
    out << "set_auto_mount=Auto-Mount With Player\n";
    out << "set_wardrobe=Spouse Wardrobe Customization\n";
    out << "set_remember_outfit=Remember Outfit Across Loads\n";
    out << "set_mind=Companion Mind (Emotions & Memory)\n";
    out << "set_mind_expressions=Continuous Procedural Facial Expressions\n";
    out << "set_mind_reactions=World, Combat, HP & Weather Reactions\n";
    out << "set_mind_autonomy=Autonomous Utility AI Decisions\n";
    out << "set_mind_auto_combat=Autonomous Combat & Blessing Choices\n";
    out << "set_mind_auto_affection=Autonomous Spontaneous Affection\n";
    out << "set_audio_feedback=Menu Click Sound Effects\n";
    out << "set_kiss_duration=Direct Kiss Duration\n";
    out << "set_kiss_tilt=Kiss Head Tilt Angle\n";
    out << "set_voice_volume=Custom Voice Volume\n";
    out << "set_autonomy_cd=Autonomy Decision Cooldown\n";
    out << "set_expr_strength=Facial Expression Strength\n";
    out << "set_banter_cd=Banter Cooldown\n";
    out << "set_idle_banter=Idle Banter Interval\n";
    out << "set_affection_cd=Affection Buff Cooldown\n";
    out << "set_witch_magic_cd=Witch Magic Cooldown\n\n";

    out << "[Hotkeys]\n";
    out << "hk_hint=CLICK ANY ROW TO REBIND  |  ESC = CANCEL  |  BACKSPACE = CLEAR\n";
    out << "hk_open_hub=Open Spouse Hub\n";
    out << "hk_open_wardrobe=Open Wardrobe Directly\n";
    out << "hk_summon=Summon Spouse to Me\n";
    out << "hk_kiss=Kiss Spouse (Lip-to-Lip)\n";
    out << "hk_open_shop=Open Spouse Workshop / Shop\n";
    out << "hk_toggle_follow=Toggle Spouse Follow\n";
    out << "hk_toggle_combat=Toggle Combat Stance\n";
    out << "hk_toggle_ride=Toggle Ride Together\n";
    out << "hk_banter=Speak Spouse Banter\n";
    out << "hk_equip_weapon=Equip Spouse Weapon\n";
    out << "hk_toggle_mod=Toggle Mod Enabled\n";
    out << "hk_save_diag=Save Diagnostic Log\n";
    out << "hk_btn_reset=Reset\n";
    out << "hk_btn_clear=Clear\n\n";

    out << "[Toasts]\n";
    out << "toast_equipped=Equipped {0}\n";
    out << "toast_need_spouse=Stand near your spouse or click Summon to Me first\n";
    out << "toast_cleared_loadout=Cleared loadout slot (reverted to native defaults)\n";
    out << "toast_hidden_slot=Hidden {0}\n";
    out << "toast_reset_slot=Reset {0} to default\n";
    out << "toast_reset_all=Restored full default outfit\n";
    out << "toast_mod_paused=Mod is paused - turn on Mod Enabled in Settings\n";
    out << "toast_summoning=Summoning your spouse to your location...\n";
    out << "toast_no_shop=Current spouse has no shop inventory\n";
    out << "toast_open_buy=Opening spouse shop (Buy)...\n";
    out << "toast_open_sell=Opening spouse shop (Sell)...\n";
    out << "toast_witch_only=Only Witch spouses offer the Abyss Gear Workshop\n";
    out << "toast_open_socket=Opening Witch Workshop (Create Socket)...\n";
    out << "toast_open_embed=Opening Witch Workshop (Embed Abyss Gear)...\n";
    out << "toast_open_extract=Opening Witch Workshop (Extract Abyss Gear)...\n";
    out << "toast_follow_updated=Updated spouse follow state\n";
    out << "toast_enable_combat_first=Enable Combat Stance Control in Settings first\n";
    out << "toast_combat_switched=Switched spouse combat stance\n";
    out << "toast_enable_ride_first=Enable Ride Together in Settings first\n";
    out << "toast_ride_updated=Updated riding together state\n";
    out << "toast_enable_banter_first=Enable Spouse Banter in Settings first\n";
    out << "toast_playing_banter=Playing spouse banter\n";
    out << "toast_equipping_weapon=Equipping spouse weapon\n";
    out << "toast_saved_diag=Saved diagnostics to NaxSpouseJobs.log\n";
    out << "toast_enable_kiss_first=Enable Real Lip-to-Lip Kiss in Settings first\n";
    out << "toast_kissing=Kissing your spouse...\n";
    return out.str();
}

std::string builtin_german_lang_ini_text() {
    return
        "status_paused=Pausiert\n"
        "status_away=Partner fern\n"
        "status_following=Folgt dir\n"
        "status_nearby=In der Nähe\n"
        "tab_companion=Begleiter\n"
        "tab_wardrobe=Garderobe\n"
        "tab_loadout=Ausrüstung\n"
        "tab_settings=Einstellungen\n"
        "tab_hotkeys=Tasten\n"
        "footer_legend=[{0}] Umschalten   |   [ESC] Schließen   |   Kopfzeile ziehen   |   Nax-SpouseJobs v2.4.4\n"
        "mind_autonomy_on=Autonomer Geist aktiv\n"
        "mind_autonomy_off=Reaktiver Geist aktiv (Autonomie pausiert)\n"
        "mind_last_choice=Letzte Entscheidung: {0}\n"
        "act_summon_title=Zu mir rufen\n"
        "act_summon_sub=Teleportiert deinen Partner überall direkt neben dich\n"
        "act_summon_badge_near=Nah\n"
        "act_summon_badge_away=Rufen\n"
        "act_witch_shop_title=Hexen-Laden & Werkstatt\n"
        "act_merchant_shop_title=Partner-Händlerladen\n"
        "act_witch_shop_sub=Waren kaufen/verkaufen, Abyss-Ausrüstung einsetzen & entfernen\n"
        "act_merchant_shop_sub=Direkt bei deinem verheirateten Händler kaufen oder verkaufen\n"
        "btn_buy_shop=Kaufen\n"
        "btn_sell=Verkaufen\n"
        "btn_sell_items=Verkaufen\n"
        "btn_embed=Einsetzen\n"
        "btn_extract=Entfernen\n"
        "act_no_shop_title=Partner-Laden\n"
        "act_no_shop_sub=Aktueller Partner hat keinen Laden oder keine Werkstatt\n"
        "badge_no_shop=Kein Laden\n"
        "badge_away=Fern\n"
        "act_follow_stop=Nicht mehr folgen\n"
        "act_follow_start=Folge mir\n"
        "act_follow_sub=Gemeinsam reisen und in deiner Gruppe kämpfen\n"
        "badge_following=Folgt\n"
        "badge_idle=Bereit\n"
        "act_combat_title=Kampfhaltung\n"
        "act_combat_sub_passive=Hält sich sicher aus Kämpfen heraus\n"
        "act_combat_sub_fight=Kämpft an deiner Seite (Hexen wirken Elementarmagie)\n"
        "badge_passive=Passiv\n"
        "badge_fight=Kampf\n"
        "act_ride_title=Gemeinsam reiten\n"
        "act_ride_sub=Gemeinsam auf Pferd oder Wyvern auf- oder absteigen\n"
        "badge_auto=Auto\n"
        "badge_manual=Manuell\n"
        "act_banter_title=Dialog abspielen\n"
        "act_banter_sub=Spielt eine Sprachzeile oder einen Untertitel ab\n"
        "badge_play=Start\n"
        "act_wardrobe_title=Outfit anpassen\n"
        "act_wardrobe_sub=Outfits und Frisuren live mit Vorschaubildern wechseln\n"
        "badge_wardrobe=Garderobe >\n"
        "btn_equip_weapon=Gespeicherte Waffe anlegen\n"
        "btn_save_diag=Diagnose-Log speichern\n"
        "slot_top=Oberteil\n"
        "slot_legs=Beine\n"
        "slot_gloves=Hände\n"
        "slot_boots=Stiefel\n"
        "slot_head=Kopf\n"
        "slot_cloak=Umhang\n"
        "slot_jacket=Jacke\n"
        "slot_vest=Weste\n"
        "slot_shoulder=Schulter\n"
        "slot_belt=Gürtel\n"
        "slot_mask=Maske\n"
        "slot_acc=Schmuck\n"
        "slot_ear=Ohrring\n"
        "slot_under=Unterw.\n"
        "slot_hair=Haare\n"
        "slot_part=Teil\n"
        "wardrobe_summon_btn=Partner rufen\n"
        "wardrobe_search_hint=Nach Name oder Stil suchen (z. B. Black, Witch, Hood)...\n"
        "wardrobe_previews_only=Nur Vorschau\n"
        "wardrobe_all_npc=Alle (+NPC)\n"
        "wardrobe_random=Zufall\n"
        "wardrobe_hide_slot=Ausblenden\n"
        "wardrobe_reset_slot=Slot Reset\n"
        "wardrobe_reset_all=Alles Reset\n"
        "wardrobe_empty_slot=Keine Outfits für diesen Slot geladen.\n"
        "wardrobe_empty_preview_search=Keine Treffer - klicke 'Nur Vorschau' für NPC-Outfits.\n"
        "wardrobe_empty_search=Keine Outfits für deine Suche gefunden.\n"
        "wardrobe_empty_preview=Keine 2D-Vorschauen - klicke 'Nur Vorschau' für alle Outfits.\n"
        "wardrobe_wearing=Angelegt: {0}\n"
        "wardrobe_slot_hidden=Slot ausgeblendet\n"
        "wardrobe_default=Standard: {0}\n"
        "wardrobe_hint_live=Kachel anklicken zum sofortigen Anlegen\n"
        "wardrobe_hint_away=Nähere dich deinem Partner oder rufe ihn herbei\n"
        "loadout_cat_focus=Fokus\n"
        "loadout_cat_relic=Relikt\n"
        "loadout_cat_vestment=Gewand\n"
        "loadout_cat_talisman=Talisman\n"
        "loadout_search_hint=Ausrüstung nach Name oder Wert filtern...\n"
        "loadout_clear_slot=Leeren\n"
        "loadout_equipped_badge=ANGELEGT\n"
        "loadout_none=Keine\n"
        "loadout_native=Standard\n"
        "loadout_aura_both=Gruppen-Eile + Regen\n"
        "loadout_aura_rush=Gruppen-Eile\n"
        "loadout_aura_regen=Regeneration\n"
        "loadout_footer=Garderobe steuert Optik; Ausrüstung stärkt Zauber, Tempo, Schutz & Auren.\n"
        "set_auto_pct=Auto ({0}%)\n"
        "set_enabled=Mod aktiv (Hauptschalter)\n"
        "set_language=Hub-Sprache\n"
        "set_ui_scale=UI- & Untertitel-Skalierung (DLDSR / 4K)\n"
        "set_preserve_witches=Hexen-Läden nach Heirat erhalten\n"
        "set_preserve_all_jobs=Alle NPC-Dienste nach Heirat erhalten\n"
        "set_live_guard=Live-Schutz für Ehepartner-Interaktionen\n"
        "set_romance=Ehepartner-Romantik (Umarmen & Küssen)\n"
        "set_real_lip_kiss=Echter Lippenkuss (ersetzt Wangenkuss)\n"
        "set_relabel_kiss='Wangenkuss' in 'Kuss' umbenennen\n"
        "set_companion_orders=Begleiter-Befehle im Radialmenü\n"
        "set_auto_follow=Nach Herbeirufen automatisch folgen\n"
        "set_affection_buff=Zuneigungs-Buff bei Umarmung / Kuss\n"
        "set_fix_pronouns=NPC-Pronomen im Dialog korrigieren\n"
        "set_banter=Partner-Dialoge & Begrüßungen\n"
        "set_native_barks=Original-Sprachzeilen des Partners\n"
        "set_subtitle_bar=Untertitel-Leiste für Dialoge\n"
        "set_custom_voices=Eigene Sprachpakete (.wav)\n"
        "set_witch_voice_profile=Hexen-Dialog- & Sprachprofil\n"
        "set_spouse_combat=Kampfhaltungs-Steuerung\n"
        "set_sync_aggro=Ziele des Spielers im Kampf angreifen\n"
        "set_witch_magic=Elementarmagie für Hexen-Partner\n"
        "set_witch_school_override=Hexen-Schule (Nicht-Hexen-Partner)\n"
        "set_witch_blessing=Elementar-Segen für Spieler\n"
        "set_aura_mode=Hexen-Elementaraura Modus\n"
        "set_aura_scale=Hexen-Elementaraura Größe\n"
        "set_aura_pulse=Hand-Aura Impuls-Intervall\n"
        "set_auto_equip_weapon=Gespeicherte Waffe automatisch anlegen\n"
        "set_ride_together=Gemeinsam reiten (Pferd & Wyvern)\n"
        "set_auto_mount=Automatisch mit Spieler aufsteigen\n"
        "set_wardrobe=Partner-Garderobe aktivieren\n"
        "set_remember_outfit=Outfit über Spielstände merken\n"
        "set_mind=Begleiter-Geist (Emotionen & Gedächtnis)\n"
        "set_mind_expressions=Prozedurale Gesichtsausdrücke\n"
        "set_mind_reactions=Welt-, Kampf-, LP- & Wetter-Reaktionen\n"
        "set_mind_autonomy=Autonome KI-Entscheidungen\n"
        "set_mind_auto_combat=Autonome Kampf- & Segenswahl\n"
        "set_mind_auto_affection=Spontane Zuneigung\n"
        "set_audio_feedback=Menü-Klickgeräusche\n"
        "set_kiss_duration=Kuss-Dauer\n"
        "set_kiss_tilt=Kopfneigung beim Kuss\n"
        "set_voice_volume=Lautstärke eigener Sprachpakete\n"
        "set_autonomy_cd=Abklingzeit autonomer Entscheidungen\n"
        "set_expr_strength=Intensität der Mimik\n"
        "set_banter_cd=Dialog-Abklingzeit\n"
        "set_idle_banter=Intervall für Leerlauf-Dialoge\n"
        "set_affection_cd=Abklingzeit Zuneigungs-Buff\n"
        "set_witch_magic_cd=Abklingzeit Hexenmagie\n"
        "hk_hint=ZEILE ANKLICKEN ZUM BELEGEN  |  ESC = ABBRECHEN  |  RÜCKTASTE = LEEREN\n"
        "hk_open_hub=Partner-Hub öffnen\n"
        "hk_open_wardrobe=Garderobe direkt öffnen\n"
        "hk_summon=Partner zu mir rufen\n"
        "hk_kiss=Partner küssen (Lippenkuss)\n"
        "hk_open_shop=Partner-Laden / Werkstatt öffnen\n"
        "hk_toggle_follow=Folgen umschalten\n"
        "hk_toggle_combat=Kampfhaltung umschalten\n"
        "hk_toggle_ride=Gemeinsam reiten umschalten\n"
        "hk_banter=Partner-Dialog abspielen\n"
        "hk_equip_weapon=Partner-Waffe anlegen\n"
        "hk_toggle_mod=Mod ein-/ausschalten\n"
        "hk_save_diag=Diagnose-Log speichern\n"
        "hk_btn_reset=Reset\n"
        "hk_btn_clear=Leeren\n"
        "toast_equipped=Angelegt: {0}\n"
        "toast_need_spouse=Stehe nahe bei deinem Partner oder klicke zuerst 'Zu mir rufen'\n"
        "toast_cleared_loadout=Ausrüstungs-Slot geleert (Standardwerte aktiv)\n"
        "toast_hidden_slot=Ausgeblendet: {0}\n"
        "toast_reset_slot={0} zurückgesetzt\n"
        "toast_reset_all=Standard-Outfit vollständig wiederhergestellt\n"
        "toast_mod_paused=Mod pausiert - aktiviere den Hauptschalter in den Einstellungen\n"
        "toast_summoning=Rufe deinen Partner herbei...\n"
        "toast_no_shop=Aktueller Partner hat kein Laden-Inventar\n"
        "toast_open_buy=Öffne Partner-Laden (Kaufen)...\n"
        "toast_open_sell=Öffne Partner-Laden (Verkaufen)...\n"
        "toast_witch_only=Nur Hexen-Partner bieten die Abyss-Werkstatt an\n"
        "toast_open_socket=Öffne Hexen-Werkstatt (Sockel erstellen)...\n"
        "toast_open_embed=Öffne Hexen-Werkstatt (Abyss-Ausrüstung einsetzen)...\n"
        "toast_open_extract=Öffne Hexen-Werkstatt (Abyss-Ausrüstung entfernen)...\n"
        "toast_follow_updated=Folge-Status aktualisiert\n"
        "toast_enable_combat_first=Aktiviere zuerst 'Kampfhaltungs-Steuerung' in den Einstellungen\n"
        "toast_combat_switched=Kampfhaltung umgeschaltet\n"
        "toast_enable_ride_first=Aktiviere zuerst 'Gemeinsam reiten' in den Einstellungen\n"
        "toast_ride_updated=Reit-Status aktualisiert\n"
        "toast_enable_banter_first=Aktiviere zuerst 'Partner-Dialoge' in den Einstellungen\n"
        "toast_playing_banter=Spiele Partner-Dialog ab\n"
        "toast_equipping_weapon=Lege Partner-Waffe an\n"
        "toast_saved_diag=Diagnose in NaxSpouseJobs.log gespeichert\n"
        "toast_enable_kiss_first=Aktiviere zuerst 'Echter Lippenkuss' in den Einstellungen\n"
        "toast_kissing=Küsse deinen Partner...\n";
}

std::string external_chinese_lang_ini_text() {
    return
        "; Nax-SpouseJobs Simplified Chinese Translation (UTF-8)\n"
        "[Meta]\n"
        "lang_name=中文\n\n"
        "status_paused=已暂停\n"
        "status_away=伴侣不在附近\n"
        "status_following=跟随中\n"
        "status_nearby=在附近\n"
        "tab_companion=伴侣\n"
        "tab_wardrobe=衣柜\n"
        "tab_loadout=配装\n"
        "tab_settings=设置\n"
        "tab_hotkeys=快捷键\n"
        "footer_legend=[{0}] 开关面板   |   [ESC] 关闭   |   拖动标题栏移动   |   Nax-SpouseJobs v2.4.4\n"
        "mind_autonomy_on=自主心智已激活\n"
        "mind_autonomy_off=被动心智模式（自主决策已暂停）\n"
        "mind_last_choice=上次决策：{0}\n"
        "act_summon_title=召唤到身边\n"
        "act_summon_sub=随时随地将已婚伴侣传送到你身旁\n"
        "act_summon_badge_near=在附近\n"
        "act_summon_badge_away=召唤\n"
        "act_witch_shop_title=魔女商店与工坊\n"
        "act_merchant_shop_title=伴侣商人商店\n"
        "act_witch_shop_sub=买卖物品、镶嵌或提取深渊装备\n"
        "act_merchant_shop_sub=直接与你的已婚商人伴侣进行买卖交易\n"
        "btn_buy_shop=购买\n"
        "btn_sell=出售\n"
        "btn_sell_items=出售物品\n"
        "btn_embed=镶嵌\n"
        "btn_extract=提取\n"
        "act_no_shop_title=伴侣商店\n"
        "act_no_shop_sub=当前伴侣没有商店或工坊功能\n"
        "badge_no_shop=无商店\n"
        "badge_away=离开\n"
        "act_follow_stop=停止跟随\n"
        "act_follow_start=跟随我\n"
        "act_follow_sub=加入队伍并与你一同旅行和战斗\n"
        "badge_following=跟随中\n"
        "badge_idle=待命\n"
        "act_combat_title=战斗姿态\n"
        "act_combat_sub_passive=安全避战，不参与战斗\n"
        "act_combat_sub_fight=与你并肩作战（魔女将施放元素魔法）\n"
        "badge_passive=被动\n"
        "badge_fight=战斗\n"
        "act_ride_title=共同骑乘\n"
        "act_ride_sub=与伴侣一同骑乘马匹或飞龙\n"
        "badge_auto=自动\n"
        "badge_manual=手动\n"
        "act_banter_title=触发对话\n"
        "act_banter_sub=播放伴侣语音或自定义情景字幕\n"
        "badge_play=播放\n"
        "act_wardrobe_title=自定义外观\n"
        "act_wardrobe_sub=实时预览并更换伴侣服装与发型\n"
        "badge_wardrobe=衣柜  >\n"
        "btn_equip_weapon=装备已保存武器\n"
        "btn_save_diag=保存诊断日志\n"
        "slot_top=上装\n"
        "slot_legs=下装\n"
        "slot_gloves=手套\n"
        "slot_boots=靴子\n"
        "slot_head=头饰\n"
        "slot_cloak=披风\n"
        "slot_jacket=外套\n"
        "slot_vest=背心\n"
        "slot_shoulder=护肩\n"
        "slot_belt=腰带\n"
        "slot_mask=面具\n"
        "slot_acc=饰品\n"
        "slot_ear=耳饰\n"
        "slot_under=内衣\n"
        "slot_hair=发型\n"
        "slot_part=部位\n"
        "wardrobe_summon_btn=召唤伴侣\n"
        "wardrobe_search_hint=按名称或风格搜索（如 Black、Witch、Hood）...\n"
        "wardrobe_previews_only=仅看预览\n"
        "wardrobe_all_npc=全部(+NPC)\n"
        "wardrobe_random=随机\n"
        "wardrobe_hide_slot=隐藏部位\n"
        "wardrobe_reset_slot=重置部位\n"
        "wardrobe_reset_all=全部重置\n"
        "wardrobe_empty_slot=此部位暂无已加载的外观。\n"
        "wardrobe_empty_preview_search=无匹配预览 - 点击“仅看预览”可搜索 NPC 外观。\n"
        "wardrobe_empty_search=没有匹配搜索结果的外观。\n"
        "wardrobe_empty_preview=无 2D 图标预览 - 点击“仅看预览”显示全部外观。\n"
        "wardrobe_wearing=当前穿着：{0}\n"
        "wardrobe_slot_hidden=部位已隐藏\n"
        "wardrobe_default=默认：{0}\n"
        "wardrobe_hint_live=点击任意图标立即试穿\n"
        "wardrobe_hint_away=请靠近或召唤伴侣后再自定义外观\n"
        "loadout_cat_focus=法器\n"
        "loadout_cat_relic=遗物\n"
        "loadout_cat_vestment=法袍\n"
        "loadout_cat_talisman=护符\n"
        "loadout_search_hint=按名称或属性筛选配装物品...\n"
        "loadout_clear_slot=清空槽位\n"
        "loadout_equipped_badge=已装备\n"
        "loadout_none=无\n"
        "loadout_native=原生\n"
        "loadout_aura_both=队伍加速 + 生命恢复\n"
        "loadout_aura_rush=队伍加速\n"
        "loadout_aura_regen=生命恢复\n"
        "loadout_footer=衣柜控制外观；配装强化伴侣的法术威力、施法速度、护盾与光环。\n"
        "set_auto_pct=自动 ({0}%)\n"
        "set_enabled=启用模组（总开关）\n"
        "set_language=界面语言\n"
        "set_ui_scale=界面与字幕缩放 (DLDSR / 4K)\n"
        "set_preserve_witches=婚后保留魔女商店功能\n"
        "set_preserve_all_jobs=婚后保留所有职业 NPC 服务\n"
        "set_live_guard=已婚伴侣交互实时保护\n"
        "set_romance=伴侣浪漫交互（拥抱与亲吻）\n"
        "set_real_lip_kiss=真实唇吻动画（替换脸颊吻）\n"
        "set_relabel_kiss=将“脸颊吻”提示重命名为“亲吻”\n"
        "set_companion_orders=轮盘菜单显示伴侣跟随指令\n"
        "set_auto_follow=召唤伴侣后自动跟随\n"
        "set_affection_buff=拥抱 / 亲吻时获得好感增益\n"
        "set_fix_pronouns=修正 NPC 对话人称代词\n"
        "set_banter=伴侣情景对话与问候\n"
        "set_native_barks=原版伴侣语音台词\n"
        "set_subtitle_bar=情景对话字幕栏\n"
        "set_custom_voices=自定义语音包 (.wav)\n"
        "set_witch_voice_profile=魔女对话与语音配置\n"
        "set_spouse_combat=伴侣战斗姿态控制\n"
        "set_sync_aggro=战斗中协助攻击玩家目标\n"
        "set_witch_magic=魔女伴侣元素战斗魔法\n"
        "set_witch_school_override=魔女元素流派（非魔女伴侣）\n"
        "set_witch_blessing=魔女元素玩家祝福\n"
        "set_aura_mode=魔女元素光环模式\n"
        "set_aura_scale=魔女元素光环尺寸\n"
        "set_aura_pulse=手部光环脉冲间隔\n"
        "set_auto_equip_weapon=自动装备已保存的伴侣武器\n"
        "set_ride_together=共同骑乘（马匹与飞龙）\n"
        "set_auto_mount=随玩家自动上下坐骑\n"
        "set_wardrobe=伴侣衣柜外观自定义\n"
        "set_remember_outfit=跨读档记住已保存外观\n"
        "set_mind=伴侣心智系统（情绪与记忆）\n"
        "set_mind_expressions=实时程序化面部表情\n"
        "set_mind_reactions=世界、战斗、生命值与天气反应\n"
        "set_mind_autonomy=自主实用 AI 决策\n"
        "set_mind_auto_combat=自主战斗与祝福决策\n"
        "set_mind_auto_affection=自发亲密互动\n"
        "set_audio_feedback=菜单点击音效\n"
        "set_kiss_duration=亲吻持续时间\n"
        "set_kiss_tilt=亲吻头部倾斜角度\n"
        "set_voice_volume=自定义语音音量\n"
        "set_autonomy_cd=自主决策冷却时间\n"
        "set_expr_strength=面部表情强度\n"
        "set_banter_cd=对话冷却时间\n"
        "set_idle_banter=闲置对话间隔\n"
        "set_affection_cd=好感增益冷却时间\n"
        "set_witch_magic_cd=魔女魔法冷却时间\n"
        "hk_hint=点击任意行重新绑定  |  ESC = 取消  |  BACKSPACE = 清除\n"
        "hk_open_hub=打开伴侣控制面板\n"
        "hk_open_wardrobe=直接打开衣柜\n"
        "hk_summon=召唤伴侣到身边\n"
        "hk_kiss=亲吻伴侣（唇吻）\n"
        "hk_open_shop=打开伴侣工坊 / 商店\n"
        "hk_toggle_follow=切换伴侣跟随\n"
        "hk_toggle_combat=切换战斗姿态\n"
        "hk_toggle_ride=切换共同骑乘\n"
        "hk_banter=触发伴侣对话\n"
        "hk_equip_weapon=装备伴侣武器\n"
        "hk_toggle_mod=开关模组\n"
        "hk_save_diag=保存诊断日志\n"
        "hk_btn_reset=重置\n"
        "hk_btn_clear=清除\n"
        "toast_equipped=已装备：{0}\n"
        "toast_need_spouse=请先靠近伴侣或点击“召唤到身边”\n"
        "toast_cleared_loadout=已清空配装槽位（恢复原生默认）\n"
        "toast_hidden_slot=已隐藏：{0}\n"
        "toast_reset_slot=已重置部位：{0}\n"
        "toast_reset_all=已恢复全部默认外观\n"
        "toast_mod_paused=模组已暂停 - 请在设置中开启总开关\n"
        "toast_summoning=正在将伴侣召唤至你身边...\n"
        "toast_no_shop=当前伴侣没有商店物品\n"
        "toast_open_buy=正在打开伴侣商店（购买）...\n"
        "toast_open_sell=正在打开伴侣商店（出售）...\n"
        "toast_witch_only=仅魔女伴侣提供深渊装备工坊\n"
        "toast_open_socket=正在打开魔女工坊（创建插槽）...\n"
        "toast_open_embed=正在打开魔女工坊（镶嵌深渊装备）...\n"
        "toast_open_extract=正在打开魔女工坊（提取深渊装备）...\n"
        "toast_follow_updated=已更新伴侣跟随状态\n"
        "toast_enable_combat_first=请先在设置中启用“伴侣战斗姿态控制”\n"
        "toast_combat_switched=已切换伴侣战斗姿态\n"
        "toast_enable_ride_first=请先在设置中启用“共同骑乘”\n"
        "toast_ride_updated=已更新共同骑乘状态\n"
        "toast_enable_banter_first=请先在设置中启用“伴侣情景对话”\n"
        "toast_playing_banter=正在播放伴侣对话\n"
        "toast_equipping_weapon=正在装备伴侣武器\n"
        "toast_saved_diag=诊断日志已保存至 NaxSpouseJobs.log\n"
        "toast_enable_kiss_first=请先在设置中启用“真实唇吻动画”\n"
        "toast_kissing=正在亲吻伴侣...\n";
}

std::wstring derive_hub_lang_dir_from_ini_path(const std::wstring& ini_path) {
    if (ini_path.empty()) {
        return L"NaxSpouseJobs_lang";
    }
    const size_t sep = ini_path.find_last_of(L"\\/");
    if (sep != std::wstring::npos) {
        return ini_path.substr(0, sep + 1) + L"NaxSpouseJobs_lang";
    }
    return L"NaxSpouseJobs_lang";
}

bool load_hub_lang_file(const std::wstring& path, HubLangTable& out_table) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    out_table.parse_utf8_text(ss.str());
    return true;
}

std::vector<HubLanguageChoice> scan_hub_languages(const std::wstring& lang_dir, bool ensure_template) {
    std::vector<HubLanguageChoice> result;
    result.push_back(HubLanguageChoice{"en", L"English", {}, true});
    result.push_back(HubLanguageChoice{"de", L"Deutsch", {}, true});
    if (lang_dir.empty()) {
        return result;
    }

    if (ensure_template) {
        CreateDirectoryW(lang_dir.c_str(), nullptr);
        const std::wstring tpl_path = lang_dir + L"\\en.ini.template";
        const std::string tpl = build_hub_lang_template_ini();
        bool need_write = true;
        std::ifstream existing(tpl_path, std::ios::binary);
        if (existing.is_open()) {
            std::ostringstream cur;
            cur << existing.rdbuf();
            if (cur.str() == tpl) {
                need_write = false;
            }
        }
        if (need_write) {
            std::ofstream out(tpl_path, std::ios::binary | std::ios::trunc);
            if (out.is_open()) {
                out.write(tpl.data(), static_cast<std::streamsize>(tpl.size()));
            }
        }
    }

    std::vector<HubLanguageChoice> externals;
    WIN32_FIND_DATAW fd{};
    const std::wstring pattern = lang_dir + L"\\*.ini";
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                continue;
            }
            const std::wstring fname = fd.cFileName;
            if (fname.size() <= 4) {
                continue;
            }
            const std::wstring stem_w = fname.substr(0, fname.size() - 4);
            std::string stem_ascii;
            stem_ascii.reserve(stem_w.size());
            bool ascii_ok = true;
            for (wchar_t wc : stem_w) {
                if (wc < 0x20 || wc > 0x7E) {
                    ascii_ok = false;
                    break;
                }
                stem_ascii.push_back(static_cast<char>(wc));
            }
            if (!ascii_ok) {
                continue;
            }
            const std::string code = normalize_language_code(stem_ascii);
            if (code.empty() || code == "en" || code == "de") {
                continue;
            }
            const std::wstring full_path = lang_dir + L"\\" + fname;
            HubLangTable probe{};
            std::wstring label = language_code_display_label(code);
            if (load_hub_lang_file(full_path, probe)) {
                const wchar_t* meta_name = probe.tr("lang_name", L"");
                if (meta_name && meta_name[0] != L'\0') {
                    label = std::wstring(meta_name) + L" (" + utf8_to_wide_lang(code) + L")";
                }
            }
            externals.push_back(HubLanguageChoice{code, std::move(label), full_path, false});
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }

    std::sort(externals.begin(), externals.end(), [](const HubLanguageChoice& a, const HubLanguageChoice& b) {
        return a.code < b.code;
    });
    for (auto& ex : externals) {
        result.push_back(std::move(ex));
    }
    return result;
}

} // namespace nax::sj
