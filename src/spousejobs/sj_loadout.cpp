#include "sj_loadout.h"

#include <algorithm>

namespace nax::sj {

namespace {

// Every icon_key below is a verified lowercase DDS stem present in Crimson Desert's 0012/0.pamt (ui/texture/icon).
// Loadout items enhance a Witch's own canonical school without ever overriding her signature spellset.
// Items within each slot are kept in strict alphabetical order by name.
constexpr CompanionLoadoutItem kLoadoutCatalog[] = {
    // =========================================================================
    // Slot 0: Focus / Staff (20 items, IDs 101..120, sorted A-Z)
    // =========================================================================
    { 105u, LoadoutSlot::Focus, "Abyssal Hexe Scepter",      "+40% Power  +5% Haste  +1 AoE  +15% Def",        "itemicon_hexe_life_onehandsword",              LoadoutWardKind::None, 40u,  5u,  0u, 15u, 1u, false, false },
    { 113u, LoadoutSlot::Focus, "Archaia War Scepter",       "+30% Power  +10% Haste  +20% Def",               "itemicon_archaia_twohandmace",                 LoadoutWardKind::None, 30u, 10u,  0u, 20u, 0u, false, false },
    { 111u, LoadoutSlot::Focus, "Awakened Caliburn Focus",   "+45% Power  +15% Haste  +1 AoE",                 "itemicon_awaken_caliburn_twohandsword",        LoadoutWardKind::None, 45u, 15u,  0u,  0u, 1u, false, false },
    { 114u, LoadoutSlot::Focus, "Brandion Rift Cleaver",     "+35% Power  +2 AoE Targets",                     "itemicon_brandion_twohandgiantaxe",            LoadoutWardKind::None, 35u,  0u,  0u,  0u, 2u, false, false },
    { 115u, LoadoutSlot::Focus, "Caliburn Sovereign Blade",  "+35% Power  +15% Haste  +10% Support",           "itemicon_caliburn_twohandsword",               LoadoutWardKind::None, 35u, 15u, 10u,  0u, 0u, false, false },
    { 110u, LoadoutSlot::Focus, "Crowman Shadow Fang",       "+30% Power  +30% Haste",                         "itemicon_legendary_crowman_onehanddagger",     LoadoutWardKind::None, 30u, 30u,  0u,  0u, 0u, false, false },
    { 116u, LoadoutSlot::Focus, "Cursed Ritual Flail",       "+40% Power  +15% Haste  +1 AoE",                 "itemicon_cursed_twohandflail",                 LoadoutWardKind::None, 40u, 15u,  0u,  0u, 1u, false, false },
    { 101u, LoadoutSlot::Focus, "Cypress Witch Staff",       "+15% Power  +15% Haste  +10% Support",           "itemicon_old_cypress_wood_staff",              LoadoutWardKind::None, 15u, 15u, 10u,  0u, 0u, false, false },
    { 117u, LoadoutSlot::Focus, "Darkleader Void Blade",     "+35% Power  +20% Haste  +10% Def",               "itemicon_darkleader_onehandsword",             LoadoutWardKind::None, 35u, 20u,  0u, 10u, 0u, false, false },
    { 118u, LoadoutSlot::Focus, "Dragon Jawbone Staff",      "+45% Power  +10% Def  +1 AoE",                   "itemicon_dragon_jawbone_twohandmace",          LoadoutWardKind::None, 45u,  0u,  0u, 10u, 1u, false, false },
    { 119u, LoadoutSlot::Focus, "Durion Astral Spear",       "+25% Power  +25% Haste  +15% Support  +1 AoE",   "itemicon_durion_twohandspear",                 LoadoutWardKind::None, 25u, 25u, 15u,  0u, 1u, false, false },
    { 102u, LoadoutSlot::Focus, "Emberbound Flameblade",     "+35% Power  +10% Haste",                         "itemicon_flame_onehandsword",                  LoadoutWardKind::None, 35u, 10u,  0u,  0u, 0u, false, false },
    { 112u, LoadoutSlot::Focus, "Eternal Cursed Flail",      "+50% Power  +2 AoE Targets",                     "itemicon_legendary_foreverfire_twohandflail",  LoadoutWardKind::None, 50u,  0u,  0u,  0u, 2u, false, false },
    { 108u, LoadoutSlot::Focus, "Frostbite Crystal Blade",   "+30% Power  +15% Haste  +15% Def",               "itemicon_icy_onehandsword",                    LoadoutWardKind::None, 30u, 15u,  0u, 15u, 0u, false, false },
    { 104u, LoadoutSlot::Focus, "Galewarden Tartis Staff",   "+10% Power  +20% Haste  +35% Support  +10% Def", "itemicon_tartis_twohandstaff",                 LoadoutWardKind::None, 10u, 20u, 35u, 10u, 0u, false, false },
    { 120u, LoadoutSlot::Focus, "Legendary Flameknight Edge","+45% Power  +20% Haste",                         "itemicon_legendary_flameknight_onehandsword",  LoadoutWardKind::None, 45u, 20u,  0u,  0u, 0u, false, false },
    { 106u, LoadoutSlot::Focus, "Picts Chieftain Staff",     "+20% Power  +15% Haste  +1 AoE  +15% Def",       "itemicon_picts_chieftain_twohandstaff",        LoadoutWardKind::None, 20u, 15u,  0u, 15u, 1u, false, false },
    { 109u, LoadoutSlot::Focus, "Soulknight Spirit Blade",   "+20% Power  +20% Haste  +25% Support  +1 AoE",   "itemicon_soulknight_sprit_onehandsword",       LoadoutWardKind::None, 20u, 20u, 25u,  0u, 1u, false, false },
    { 103u, LoadoutSlot::Focus, "Tempest Lightning Spire",   "+25% Power  +25% Haste  +1 AoE",                 "itemicon_crafting_lightningtree_onehandsword", LoadoutWardKind::None, 25u, 25u,  0u,  0u, 1u, false, false },
    { 107u, LoadoutSlot::Focus, "Wiseman's Runeblade",       "+25% Power  +20% Haste  +20% Support",           "itemicon_noname_wiseman_onehandsword",         LoadoutWardKind::None, 25u, 20u, 20u,  0u, 0u, false, false },

    // =========================================================================
    // Slot 1: Grimoire / Relic (20 items, IDs 201..220, sorted A-Z)
    // =========================================================================
    { 208u, LoadoutSlot::Relic, "Abyssal Disc Frame",        "+30% Power  +2 AoE Targets",                     "itemicon_abyss_disc_frame",                    LoadoutWardKind::None, 30u,  0u,  0u,  0u, 2u, false, false },
    { 213u, LoadoutSlot::Relic, "Abyssal Disc Shard I",      "+20% Power  +15% Haste  +1 AoE",                 "itemicon_abyss_disc_piece_i",                  LoadoutWardKind::None, 20u, 15u,  0u,  0u, 1u, false, false },
    { 214u, LoadoutSlot::Relic, "Abyssal Disc Shard II",     "+25% Power  +15% Haste  +10% Def",               "itemicon_abyss_disc_piece_ii",                 LoadoutWardKind::None, 25u, 15u,  0u, 10u, 0u, false, false },
    { 215u, LoadoutSlot::Relic, "Abyssal Disc Shard III",    "+30% Power  +10% Haste  +1 AoE  +10% Def",       "itemicon_abyss_disc_piece_iii",                LoadoutWardKind::None, 30u, 10u,  0u, 10u, 1u, false, false },
    { 202u, LoadoutSlot::Relic, "Active Abyss Artifact",     "+35% Power  +5% Haste  +1 AoE Target",           "itemicon_abyss_artifact_active_diamond_i",     LoadoutWardKind::None, 35u,  5u,  0u,  0u, 1u, false, false },
    { 201u, LoadoutSlot::Relic, "Ancient Alchemy Grimoire",  "+10% Power  +20% Haste  +10% Support  +1 AoE",   "itemicon_alchemy_ancient_book",                LoadoutWardKind::None, 10u, 20u, 10u,  0u, 1u, false, false },
    { 205u, LoadoutSlot::Relic, "Apprentice Alchemy Tome",   "+15% Power  +15% Haste  +15% Support",           "itemicon_alchemy_book",                        LoadoutWardKind::None, 15u, 15u, 15u,  0u, 0u, false, false },
    { 216u, LoadoutSlot::Relic, "Awakened Abyss Core",       "+45% Power  +10% Haste  +1 AoE",                 "itemicon_actived_abyss_artifact",              LoadoutWardKind::None, 45u, 10u,  0u,  0u, 1u, false, false },
    { 217u, LoadoutSlot::Relic, "Brojo's Arcane Folio",      "+15% Power  +25% Haste  +20% Support",           "itemicon_brojo_art_book",                      LoadoutWardKind::None, 15u, 25u, 20u,  0u, 0u, false, false },
    { 218u, LoadoutSlot::Relic, "Calm Essence Elixir",       "Regen Aura  +20% Haste  +25% Support",           "itemicon_calm_potion",                         LoadoutWardKind::None,  0u, 20u, 25u,  0u, 0u, false, true  },
    { 210u, LoadoutSlot::Relic, "Crimson Ruby Catalyst",     "+40% Power  +10% Haste",                         "itemicon_gemstone_red_01",                     LoadoutWardKind::None, 40u, 10u,  0u,  0u, 0u, false, false },
    { 219u, LoadoutSlot::Relic, "Deerking Spirit Lantern",   "Party Rush Aura  +20% Power  +20% Support",      "itemicon_deerking_lantern_on",                 LoadoutWardKind::None, 20u,  5u, 20u, 10u, 0u, true,  false },
    { 209u, LoadoutSlot::Relic, "Dormant Abyss Artifact",    "+25% Power  +10% Haste  +20% Def",               "itemicon_abyss_artifact",                      LoadoutWardKind::None, 25u, 10u,  0u, 20u, 0u, false, false },
    { 220u, LoadoutSlot::Relic, "Emerald Verdant Stone",     "Regen Aura  +15% Power  +25% Support  +15% Def", "itemicon_gemstone_green_01",                   LoadoutWardKind::None, 15u,  0u, 25u, 15u, 0u, false, true  },
    { 207u, LoadoutSlot::Relic, "Ent Spirit Lantern",        "Regen Aura  +15% Haste  +30% Support  +15% Def", "itemicon_abyssreward_ent_lantern_on",          LoadoutWardKind::None,  0u, 15u, 30u, 15u, 0u, false, true  },
    { 203u, LoadoutSlot::Relic, "Master's Arcane Scroll",    "+5% Power  +30% Haste  +20% Support",            "itemicon_masterdoo_scroll",                    LoadoutWardKind::None,  5u, 30u, 20u,  0u, 0u, false, false },
    { 211u, LoadoutSlot::Relic, "Sapphire Conduit Gem",      "+15% Power  +35% Haste  +1 AoE",                 "itemicon_gemstone_blue_01",                    LoadoutWardKind::None, 15u, 35u,  0u,  0u, 1u, false, false },
    { 206u, LoadoutSlot::Relic, "Shakatu's Forbidden Scroll","+25% Power  +25% Haste  +1 AoE",                 "itemicon_shakatu_scroll",                      LoadoutWardKind::None, 25u, 25u,  0u,  0u, 1u, false, false },
    { 212u, LoadoutSlot::Relic, "Violet Void Crystal",       "+35% Power  +15% Haste  +15% Def  +1 AoE",       "itemicon_gemstone_violet_01",                  LoadoutWardKind::None, 35u, 15u,  0u, 15u, 1u, false, false },
    { 204u, LoadoutSlot::Relic, "Witch's Enchanted Trinket", "+20% Power  +10% Haste  +25% Support  +15% Def", "itemicon_witch_trinket",                       LoadoutWardKind::None, 20u, 10u, 25u, 15u, 0u, false, false },

    // =========================================================================
    // Slot 2: Enchanted Vestment (20 items, IDs 301..320, sorted A-Z; never alters Wardrobe visuals)
    // =========================================================================
    { 311u, LoadoutSlot::Vestment, "Abyssal Darkness Gloves",   "Void Ward  +35% Power  +15% Haste  +15% Def", "itemicon_abyss_darknessgloves",                        LoadoutWardKind::VoidWard,  35u, 15u,  0u, 15u, 0u, false, false },
    { 304u, LoadoutSlot::Vestment, "Abyssal Reaper Raiment",    "Void Ward  +30% Power  +5% Haste  +30% Def",  "itemicon_abyss_surreal_reaper_fabric_armor",           LoadoutWardKind::VoidWard,  30u,  5u,  0u, 30u, 0u, false, false },
    { 305u, LoadoutSlot::Vestment, "Akalinonne Silk Tunic",     "Frost Ward  +15% Haste  +25% Support  +15% Def","itemicon_akalinonne_fabric_armor",                   LoadoutWardKind::FrostWard,  0u, 15u, 25u, 15u, 0u, false, false },
    { 306u, LoadoutSlot::Vestment, "Alton Woven Robe",          "Storm Aura  +15% Power  +20% Haste  +15% Def","itemicon_alton_fabric_armor",                          LoadoutWardKind::StormAura, 15u, 20u,  0u, 15u, 0u, false, false },
    { 313u, LoadoutSlot::Vestment, "Ardoniss Velvet Coat",      "Flame Ward  +25% Power  +15% Haste  +20% Def","itemicon_ardoniss_fabric_armor",                       LoadoutWardKind::FlameWard, 25u, 15u,  0u, 20u, 0u, false, false },
    { 314u, LoadoutSlot::Vestment, "Arhroon Mystic Tunic",      "Frost Ward  +20% Power  +15% Support  +20% Def","itemicon_arhroon_fabric_armor",                      LoadoutWardKind::FrostWard, 20u,  0u, 15u, 20u, 0u, false, false },
    { 315u, LoadoutSlot::Vestment, "Astti Starlight Robe",      "Storm Aura  +20% Power  +25% Haste  +15% Def","itemicon_astti_fabric_armor",                          LoadoutWardKind::StormAura, 20u, 25u,  0u, 15u, 0u, false, false },
    { 316u, LoadoutSlot::Vestment, "Badalmahn Shadow Shroud",   "Void Ward  +30% Power  +20% Haste  +15% Def", "itemicon_badalmahn_fabric_armor",                      LoadoutWardKind::VoidWard,  30u, 20u,  0u, 15u, 0u, false, false },
    { 317u, LoadoutSlot::Vestment, "Baldborn Ritual Vestment",  "Flame Ward  +20% Power  +25% Support  +20% Def","itemicon_baldborn_fabric_armor",                     LoadoutWardKind::FlameWard, 20u,  0u, 25u, 20u, 0u, false, false },
    { 318u, LoadoutSlot::Vestment, "Bastian Arcane Coat",       "Frost Ward  +15% Power  +25% Haste  +20% Def","itemicon_bastian_fabric_armor",                        LoadoutWardKind::FrostWard, 15u, 25u,  0u, 20u, 0u, false, false },
    { 319u, LoadoutSlot::Vestment, "Bawraith Dusk Robe",        "Void Ward  +40% Power  +20% Def",             "itemicon_bawraith_fabric_armor",                       LoadoutWardKind::VoidWard,  40u,  0u,  0u, 20u, 0u, false, false },
    { 309u, LoadoutSlot::Vestment, "Consensus Warden Cloak",    "Frost Ward  +10% Power  +35% Def  +15% Support","itemicon_abyssreward_animal_consensus_fabric_cloak", LoadoutWardKind::FrostWard, 10u,  0u, 15u, 35u, 0u, false, false },
    { 301u, LoadoutSlot::Vestment, "East Witch Silk Vestment",  "Frost Ward  +5% Power  +15% Haste  +25% Def", "itemicon_abyssreward_eastwitch_fabric_armor",          LoadoutWardKind::FrostWard,  5u, 15u, 10u, 25u, 0u, false, false },
    { 308u, LoadoutSlot::Vestment, "Gale-Ward Woven Cloth",     "Frost Ward  +20% Haste  +30% Support  +20% Def","itemicon_optionary_protect_wind_cloth",              LoadoutWardKind::FrostWard,  0u, 20u, 30u, 20u, 0u, false, false },
    { 310u, LoadoutSlot::Vestment, "Kavour Mystic Cloak",       "Flame Ward  +20% Power  +20% Haste  +15% Def","itemicon_kavour_fabric_cloak",                         LoadoutWardKind::FlameWard, 20u, 20u,  0u, 15u, 0u, false, false },
    { 303u, LoadoutSlot::Vestment, "Pyre-Ward Embroidered Robe","Flame Ward  +25% Power  +5% Haste  +25% Def", "itemicon_armor_optionary_protect_lowfire_armor",       LoadoutWardKind::FlameWard, 25u,  5u,  0u, 25u, 0u, false, false },
    { 312u, LoadoutSlot::Vestment, "Skyfall Ward Vestment",     "Frost Ward  +15% Power  +15% Haste  +40% Def","itemicon_abyssreward_falldeathresistance_fabric_armor",LoadoutWardKind::FrostWard, 15u, 15u, 10u, 40u, 0u, false, false },
    { 320u, LoadoutSlot::Vestment, "Stormguard Leather Coat",   "Storm Aura  +15% Power  +25% Haste  +25% Def","itemicon_abyssreward_protect_electric_leather_armor",  LoadoutWardKind::StormAura, 15u, 25u,  0u, 25u, 0u, false, false },
    { 302u, LoadoutSlot::Vestment, "Wind Sorcerer Mantle",      "Storm Aura  +10% Power  +25% Haste  +15% Def","itemicon_wind_sorcerer_leader_fabric_armor",           LoadoutWardKind::StormAura, 10u, 25u, 10u, 15u, 0u, false, false },
    { 307u, LoadoutSlot::Vestment, "Wind Sorcerer Robe",        "Storm Aura  +30% Haste  +15% Def",            "itemicon_wind_sorcerer_fabric_armor_i",                LoadoutWardKind::StormAura,  0u, 30u,  5u, 15u, 0u, false, false },

    // =========================================================================
    // Slot 3: Talisman / Ring (20 items, IDs 401..420, sorted A-Z)
    // =========================================================================
    { 413u, LoadoutSlot::Talisman, "Bondkeeper Amulet",            "Party Rush + Regen  +15% Haste  +20% Support",   "itemicon_cd_pet_bond_amulet",                       LoadoutWardKind::None,  0u, 15u, 20u, 10u, 0u, true,  true  },
    { 414u, LoadoutSlot::Talisman, "Braveheart War Amulet",        "Party Rush Aura  +30% Power  +15% Def",          "itemicon_cd_pet_brave_amulet",                      LoadoutWardKind::None, 30u,  0u,  0u, 15u, 0u, true,  false },
    { 405u, LoadoutSlot::Talisman, "Bronze Arcane Band",           "+15% Power  +10% Haste  +10% Def",               "itemicon_accessory_bronze_ring",                    LoadoutWardKind::None, 15u, 10u,  0u, 10u, 0u, false, false },
    { 411u, LoadoutSlot::Talisman, "Crimson Heart Necklace",       "Regen Aura  +25% Power  +20% Support  +15% Def", "itemicon_accessory_red_necklace",                   LoadoutWardKind::None, 25u,  0u, 20u, 15u, 0u, false, true  },
    { 415u, LoadoutSlot::Talisman, "Crimson Ruby Ring",            "+30% Power  +15% Haste  +1 AoE Target",          "itemicon_accessory_red_ring",                       LoadoutWardKind::None, 30u, 15u,  0u,  0u, 1u, false, false },
    { 410u, LoadoutSlot::Talisman, "Diamond Pattern Earring",      "+20% Power  +25% Haste  +15% Def",               "itemicon_accessory_pattern_diamond_earring",        LoadoutWardKind::None, 20u, 25u,  0u, 15u, 0u, false, false },
    { 401u, LoadoutSlot::Talisman, "East Witch Band",              "Party Rush Aura  +15% Power  +15% Haste",        "itemicon_accessory_abyssreward_eastwitch_ring",     LoadoutWardKind::None, 15u, 15u, 10u,  5u, 0u, true,  false },
    { 409u, LoadoutSlot::Talisman, "Folorin Whisper Earring",      "Regen Aura  +20% Haste  +25% Support",           "itemicon_accessory_folorin_earring",                LoadoutWardKind::None,  5u, 20u, 25u,  0u, 0u, false, true  },
    { 406u, LoadoutSlot::Talisman, "Gilded Filigree Ring",         "+20% Power  +20% Haste  +10% Support",           "itemicon_accessory_detail_gold_ring",               LoadoutWardKind::None, 20u, 20u, 10u,  0u, 0u, false, false },
    { 416u, LoadoutSlot::Talisman, "Gold Filigree Necklace",       "+25% Power  +15% Haste  +20% Support",           "itemicon_accessory_pattern_gold_necklace",          LoadoutWardKind::None, 25u, 15u, 20u,  0u, 0u, false, false },
    { 404u, LoadoutSlot::Talisman, "Hexe Marie's Signet",          "Party Rush Aura  +35% Power  +20% Haste",        "itemicon_accessory_hexemarie_leftring",             LoadoutWardKind::None, 35u, 20u,  0u,  5u, 0u, true,  false },
    { 412u, LoadoutSlot::Talisman, "Legendary Hexe Earring",       "Party Rush + Regen  +30% Power  +20% Haste",     "itemicon_accessory_legendary_hexemarie_earring",    LoadoutWardKind::None, 30u, 20u, 15u, 10u, 0u, true,  true  },
    { 417u, LoadoutSlot::Talisman, "Legendary Ogre Ring",          "+45% Power  +15% Def",                           "itemicon_accessory_legendary_ogre_ring",            LoadoutWardKind::None, 45u,  0u,  0u, 15u, 0u, false, false },
    { 418u, LoadoutSlot::Talisman, "Legendary Titan Ring",         "+35% Power  +10% Haste  +25% Def",               "itemicon_accessory_legendary_titan_ring",           LoadoutWardKind::None, 35u, 10u,  0u, 25u, 0u, false, false },
    { 419u, LoadoutSlot::Talisman, "Phoenix Rebirth Amulet",       "Regen Aura  +25% Power  +30% Support  +15% Def", "itemicon_cd_pet_phoenix_amulet",                    LoadoutWardKind::None, 25u,  0u, 30u, 15u, 0u, false, true  },
    { 403u, LoadoutSlot::Talisman, "Purifying Sanctuary Necklace", "Regen Aura  +10% Haste  +30% Support  +15% Def", "itemicon_accessory_purify_necklace",                LoadoutWardKind::None,  0u, 10u, 30u, 15u, 0u, false, true  },
    { 420u, LoadoutSlot::Talisman, "Silver Pattern Ring",          "+15% Power  +25% Haste  +15% Support",           "itemicon_accessory_pattern_silver_ring",            LoadoutWardKind::None, 15u, 25u, 15u,  0u, 0u, false, false },
    { 402u, LoadoutSlot::Talisman, "Stormcaller Ring",             "+10% Power  +30% Haste  +1 AoE Target",          "itemicon_accessory_lightning_ring",                 LoadoutWardKind::None, 10u, 30u,  0u,  0u, 1u, false, false },
    { 408u, LoadoutSlot::Talisman, "Tower Ascendant Ring",         "+25% Power  +20% Haste  +1 AoE Target",          "itemicon_accessory_abyssreward_towerclimbing_ring", LoadoutWardKind::None, 25u, 20u,  0u,  0u, 1u, false, false },
    { 407u, LoadoutSlot::Talisman, "Whitehorn Crest Ring",         "Party Rush Aura  +25% Power  +15% Def",          "itemicon_accessory_abyssreward_whitehorn_ring",     LoadoutWardKind::None, 25u,  5u,  0u, 15u, 0u, true,  false },
};

} // namespace

const char* loadout_slot_name(LoadoutSlot slot) noexcept {
    switch (slot) {
        case LoadoutSlot::Focus: return "Focus";
        case LoadoutSlot::Relic: return "Relic";
        case LoadoutSlot::Vestment: return "Vestment";
        case LoadoutSlot::Talisman: return "Talisman";
    }
    return "Focus";
}

const char* loadout_ward_name(LoadoutWardKind ward) noexcept {
    switch (ward) {
        case LoadoutWardKind::None: return "None";
        case LoadoutWardKind::FrostWard: return "Frost Ward";
        case LoadoutWardKind::StormAura: return "Storm Aura";
        case LoadoutWardKind::FlameWard: return "Flame Ward";
        case LoadoutWardKind::VoidWard: return "Void Ward";
    }
    return "None";
}

const CompanionLoadoutItem* all_loadout_items(size_t& out_count) noexcept {
    out_count = sizeof(kLoadoutCatalog) / sizeof(kLoadoutCatalog[0]);
    return kLoadoutCatalog;
}

const CompanionLoadoutItem* find_loadout_item(uint32_t item_id) noexcept {
    if (item_id == 0u) {
        return nullptr;
    }
    for (const auto& item : kLoadoutCatalog) {
        if (item.item_id == item_id) {
            return &item;
        }
    }
    return nullptr;
}

const CompanionLoadoutItem* find_loadout_item_for_slot(LoadoutSlot slot, uint32_t item_id) noexcept {
    const CompanionLoadoutItem* item = find_loadout_item(item_id);
    if (!item || item->slot != slot) {
        return nullptr;
    }
    return item;
}

uint32_t get_config_loadout_id(const SpouseJobsConfig& cfg, LoadoutSlot slot) noexcept {
    switch (slot) {
        case LoadoutSlot::Focus: return cfg.spouse_weapon_item_key;
        case LoadoutSlot::Relic: return cfg.spouse_offhand_item_key;
        case LoadoutSlot::Vestment: return cfg.spouse_armor_item_key;
        case LoadoutSlot::Talisman: return cfg.spouse_accessory_item_key;
    }
    return 0u;
}

void set_config_loadout_id(SpouseJobsConfig& cfg, LoadoutSlot slot, uint32_t item_id) noexcept {
    switch (slot) {
        case LoadoutSlot::Focus: cfg.spouse_weapon_item_key = item_id; break;
        case LoadoutSlot::Relic: cfg.spouse_offhand_item_key = item_id; break;
        case LoadoutSlot::Vestment: cfg.spouse_armor_item_key = item_id; break;
        case LoadoutSlot::Talisman: cfg.spouse_accessory_item_key = item_id; break;
    }
}

CompanionLoadoutStats compute_companion_loadout_stats(
    const SpouseJobsConfig& cfg,
    WitchSchool native_school) noexcept {
    CompanionLoadoutStats stats{};
    stats.native_school = native_school;

    const bool is_witch = (native_school != WitchSchool::None);
    const uint32_t divine_base = is_witch ? std::clamp(cfg.witch_divine_power_percent, 100u, 250u) : 100u;
    uint32_t power = divine_base;
    uint32_t haste = is_witch ? (100u + (divine_base - 100u) / 2u) : 100u;
    uint32_t support = is_witch ? (100u + (divine_base - 100u) / 3u) : 100u;
    uint32_t defense = is_witch ? 115u : 100u;
    uint32_t extra_aoe = is_witch ? ((divine_base >= 140u) ? 2u : 1u) : 0u;

    for (size_t s = 0; s < kLoadoutSlotCount; ++s) {
        const auto slot = static_cast<LoadoutSlot>(s);
        const uint32_t id = get_config_loadout_id(cfg, slot);
        const CompanionLoadoutItem* item = find_loadout_item_for_slot(slot, id);
        if (!item) {
            stats.equipped_ids[s] = 0u;
            continue;
        }
        stats.equipped_ids[s] = item->item_id;
        power += item->spell_power_bonus_pct;
        haste += item->cast_speed_bonus_pct;
        support += item->support_bonus_pct;
        defense += item->defense_bonus_pct;
        extra_aoe += item->bonus_aoe_targets;
        if (item->ward_kind != LoadoutWardKind::None) {
            stats.active_ward = item->ward_kind;
        }
        if (item->party_rush_aura) {
            stats.has_party_rush_aura = true;
        }
        if (item->regen_aura) {
            stats.has_regen_aura = true;
        }
    }

    stats.spell_power_pct = std::clamp(power, 100u, 280u);
    stats.cast_speed_pct = std::clamp(haste, 100u, 240u);
    stats.support_power_pct = std::clamp(support, 100u, 240u);
    stats.defense_pct = std::clamp(defense, 100u, 240u);
    if (stats.active_ward == LoadoutWardKind::None) {
        if (native_school == WitchSchool::Power) {
            stats.active_ward = LoadoutWardKind::FlameWard;
        } else if (native_school == WitchSchool::Wisdom) {
            stats.active_ward = LoadoutWardKind::FrostWard;
        } else if (native_school == WitchSchool::Goodness) {
            stats.active_ward = LoadoutWardKind::StormAura;
        } else if (native_school == WitchSchool::Modesty) {
            stats.active_ward = LoadoutWardKind::VoidWard;
        } else if (stats.defense_pct >= 115u) {
            stats.active_ward = LoadoutWardKind::FrostWard;
        }
    }
    stats.max_aoe_targets = static_cast<uint8_t>(std::clamp(4u + extra_aoe, 4u, 10u));
    if (stats.spell_power_pct >= 210u) {
        stats.bonus_elemental_pulses = 3u;
    } else if (stats.spell_power_pct >= 165u) {
        stats.bonus_elemental_pulses = 2u;
    } else if (stats.spell_power_pct >= 130u) {
        stats.bonus_elemental_pulses = 1u;
    } else {
        stats.bonus_elemental_pulses = 0u;
    }

    const uint32_t base_cd_ms = std::clamp(cfg.witch_magic_cooldown_seconds, 3u, 60u) * 1000u;
    const uint32_t scaled_cd_ms = (base_cd_ms * 100u) / stats.cast_speed_pct;
    stats.effective_cooldown_ms = std::clamp(scaled_cd_ms, 2000u, base_cd_ms);

    uint32_t heal_thresh = 72u;
    if (stats.support_power_pct >= 130u) {
        heal_thresh += 6u;
    }
    if (stats.has_regen_aura) {
        heal_thresh += 6u;
    }
    stats.heal_threshold_pct = std::clamp(heal_thresh, 72u, 84u);

    const float power_bonus_frac = static_cast<float>(stats.spell_power_pct - 100u) / 150.0f;
    stats.vfx_impact_scale_mult = std::clamp(1.0f + power_bonus_frac * 0.25f, 1.0f, 1.25f);
    return stats;
}

uint32_t scale_witch_prepare_ms(uint32_t base_prepare_ms, uint32_t cast_speed_pct) noexcept {
    const uint32_t clamped_haste = std::clamp(cast_speed_pct, 100u, 220u);
    const uint32_t scaled = (base_prepare_ms * 100u) / clamped_haste;
    const uint32_t floor_ms = std::min(520u, base_prepare_ms);
    return std::clamp(scaled, floor_ms, base_prepare_ms);
}

} // namespace nax::sj
