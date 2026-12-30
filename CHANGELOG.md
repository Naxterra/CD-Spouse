# Changelog

All notable changes to `Nax-SpouseJobs` are documented in this file.

## [2.4.8] - 2026-12-30

### Fixed
- Fixed permanent black smoke and floating rock clouds lingering indefinitely after Lyseleah (`Modesty`) combat casts by replacing the infinite looping projectile effect `1001421` (`fx_object_projectile_c_hexe1`) with finite one-shot effects (`1001676` + `1000052` + `1001339`).
- Replaced the only remaining `_projectile_` spell VFX key across all schools (`1000463` `fx_fire_projectile_c_arrow01` on `Power` / Areciel) with finite `1000343` (`fx_fire_cast_a_cast2`), and added both `1001421` and `1000463` to the unit test forbidden looping VFX guard.

## [2.4.7] - 2026-12-30

### Fixed
- Fixed an endless out-of-combat Witch heal and aura loop where `need_post_fight_heal` kept triggering every 10 seconds when a spouse's own HP read below threshold (`Active_Recovery_HP` targets the player while married spouses carry `Passive_Immune_Damage`). Out-of-combat post-fight heals now check only the active player's HP, and `CombatOnly` auras no longer flare on out-of-combat heals.
- Toned down Lyseleah (`Modesty`) and Heal/Buff spell VFX density and scale by replacing `1000135` (`fx_blackhole_exp_a_exp5_big`) with `1001339` (`fx_blackhole_exp_a_exp1`), lowering Modesty/Heal VFX scales, and spacing projectile travel pulses (`220ms` for Heal/Buff, `110ms` for combat bolts).
- Tightened the gamepad shop-exit movement fallback from `400ms / 0.35m` to `250ms / 0.20m` so non-XInput controllers exit spouse shops faster.

## [2.4.6] - 2026-12-30

### Fixed
- Fixed spouse shop menus staying stuck on screen after exiting with a gamepad (`B` / `Circle`), which could also crash the game when summoning a horse while the synthetic store stage bridge remained active. The shop session now closes cleanly when Store UIMode exits, when the player moves more than `0.35m` away, or on XInput `B` / keyboard `ESC`.
- Fixed `spouse_shop_self_actor_key_` using Kliff's actor key instead of the active protagonist's actor key when hiding the store view for Damiane and Oongka.

## [2.4.5] - 2026-12-30

### Fixed
- Stripped trailing internal numeric NPC IDs (such as `200010254`) and `_Store` / `_Shop` tags from both the Hub title and banter speaker labels via a shared `clean_npc_display_name` helper.
- Removed the remaining tornado VFX keys (`1001080`, `1001294`) from Bari (`Goodness`) in favor of verified finite storm/radiant effects (`1001676`, `1000523`, `1000681`, `1000052`), and excluded modded `ElementalImbue_*` skills from `score_witch_offense_skill`.
- Fixed an infinite 3-second Wyvern co-riding retry and `RideStart` banter loop by only resetting `auto_mount_fail_count_` once the client confirms `spouse_veh_key == player_veh_key` (capping failed mount retries at 3 per vehicle).

## [2.4.4] - 2026-12-30

### Fixed
- Kept the Witch `RadiantBlessing` (`Heal` / `Buff`) casting pose grounded with a natural forward blessing gesture instead of levitating 0.52m off the ground with wide outstretched arms.
- Added a 6-second post-spawn settle delay before out-of-combat `need_post_fight_heal` triggers so Witch spouses never launch into a heal cast during initial save load and Wardrobe outfit transitions.

## [2.4.3] - 2026-12-30

### Fixed
- Fixed Damiane and Oongka spouse combat and Witch magic not engaging enemies by routing server aggro snapshots, hostile target filtering, Witch spell targeting, Heal/Buff `skill_comp`, client `seh_collect_nearby_combat_candidates` radius scans, and client HP/ride/position checks through the active controlled protagonist (`(sp + 0xA0)->+0xD8` / `ps.control_player`).
- Fixed the Hub showing `Spouse Away` and `OpenSpouseShop` reporting the spouse hundreds of meters away when playing as Damiane or Oongka by measuring shop distance from `ps.control_player` and decoupling live spouse Hub tracking from Wardrobe enablement and `CharacterPartManager` availability.
- Fixed a crash when opening the spouse shop as Damiane or Oongka by bridging the server store stage on `seh_resolve_server_control_player(sp)` and dispatching `NpcStoreBuyView` and store buy/sell hooks with the active protagonist's actor key.
- Fixed persistent looping skill VFX on Bari (`Goodness`) and Witch Heal/Buff spells by replacing looping aura/charge keys (`1000578`, `1001990`, `1002031`, `1001039`) with finite burst effects, keying `track_client_vfx_entry` on `(host_actor_key, effect_key, tag_id)` so multi-pulse casts never orphan earlier effect handles, and expanding tracked VFX capacity to 64.
- Hardened mount co-riding by verifying the seat occupant after `completeRideOn` in `seh_execute_server_mount_cmd`, retrying `AutoRideWithPlayer` up to 3 times if the spouse is not confirmed seated after 3 seconds, and treating already-dismounted `0x6CA35567` feedback cleanly on dismount.

## [2.4.2] - 2026-12-29

### Fixed
- Eliminated banter subtitle frame stutters by caching the rendered subtitle `HBITMAP` and game `HWND` in `BanterSubtitleOverlay` and skipping redundant 30 Hz `UpdateLayeredWindow` DWM updates during steady-state subtitle display.
- Eliminated per-line Windows audio session churn in `SpouseVoicePlayer` by reusing the open `HWAVEOUT` device handle across matching PCM voice clips (with automatic reopen-and-retry if the audio output device changes).
- Throttled repetitive `AI Fear blocker intercepted` diagnostic log lines to an immediate first-hit entry plus a 60-second summary so high-activity areas no longer trigger continuous 2-second log disk flushes.
- Fixed server spouse warp and kiss alignment (`seh_teleport_spouse_to_player`, `seh_execute_server_align_kiss_cmd`) and client `AutoCatchUp` fallback distance checks to target the active controlled protagonist (`(sp + 0xA0)->+0xD8` / `ps.control_player`) instead of always reading Kliff's primary actor position.

## [2.4.1] - 2026-12-29

### Fixed
- Fixed Witch spouses getting jealous of Damiane herself when playing as Damiane by excluding the active control protagonist (`(actor_mgr + 0x58)->+0xD8`, actor key, and `CharacterInfo` index) from `seh_probe_other_female_near_player`.
- Fixed Bari's (`Goodness`) tornado spell effect lingering indefinitely and following the player after combat by replacing the looping `fx_tornado_cast_a_tornado7` (`1002057`) cast/projectile key with finite wind effects (`1001990` and `1001080`).
- Fixed `AutoCatchUp` misclassifying a loaded post-warp spouse actor with a `>1000m` client sector-desync reading (such as `1569.7m`) as `loaded=0`, eliminating repeated post-warp catch-up stutter loops.
- Fixed `Hug` (`idx=23`) failing its `CheckBuffTag` condition outside the house while following by applying the same reversible `CheckBuffTag`-only bypass already used on `CheekKiss` (preserving marital checks).
- Updated player vehicle detection in `AutoRideWithPlayer` and `AutoCatchUp` to check the active control protagonist (`ps.control_player`) first so Oongka and Damiane mount detection works cleanly.

## [2.4.0] - 2026-12-29

### Added
- Added full support for Oongka and Damiane spouses alongside Kliff by resolving the currently controlled protagonist's `CharacterInfo` index from the active control actor (`(actor_mgr + 0x58)->+0xD8` on the client and `sp->+0xA0->+0xD8` on the server), refreshing Hub and wardrobe state automatically on protagonist switches, and targeting the active protagonist's skeleton for lip-to-lip kiss animations.
- Added Hub and subtitle UI scaling (`UiScalePercent` under `[General]` in `NaxSpouseJobs.ini`, `0` = `Auto` or `75%` to `200%` manual, plus the **UI & Subtitle Scale (DLDSR / 4K)** stepper in Settings) so the Hub and banter subtitles remain crisp and readable on 1440p, 4K, and 2K + 2.25x DLDSR displays.
- Added built-in English (`en`) and German (`de`) Hub localization plus standalone external translation support under `NaxSpouseJobs_lang\<code>.ini` (with auto-generated `NaxSpouseJobs_lang\en.ini.template`, bundled `NaxSpouseJobs_lang\zh-cn.ini` Simplified Chinese pack, automatic CJK DirectWrite font selection, live hot-reload, and an in-Hub **Hub Language** selector).

### Fixed
- Fixed banter subtitle speaker labels showing `"Wife"` for male spouses by using the canonical Witch name, the spouse's cleaned display name (for example, `Island Merchant`), or a gender-accurate fallback (`Husband`, `Wife`, or `Spouse`) based on `CharacterInfo + 0x53`.

## [2.3.8] - 2026-12-26

### Added
- Added a per-school native elemental aura system (`sj_aura.h/.cpp` and `[Aura]` in `NaxSpouseJobs.ini`) anchored to the pulsing Soul Knight body aura (`1000905`) with per-Witch color tinting via native `ApplyEffectModifyParam` (`Power` Crimson Fire `#DC1C14`, `Wisdom` Ice Frost Blue `#38B8FF`, `Goodness` Radiant Gold `#FFD452`, `Modesty` Abyss Violet `#9B2CE8`), `AuraMode` (`Off`, `Combat Only`, `Always On`), and automatic suppression during co-riding, romance choreographies, Wardrobe previews, cutscenes, and fast travel.
- Added the optional reversible in-place `.pae` neutralizer (`tools/patch_aura_white.py`, `--dry-run` / `--apply` / `--restore`) that converts `fx_buff_mon_a__buff6.pae` (`1000905`) to a neutral-white luminance envelope inside `0007/0.paz` without touching `0007/0.pamt`, enabling true crimson red, radiant gold, abyss violet, and ice blue aura tinting.

### Fixed
- Fixed `seh_remove_client_effect` leaving attached aura VFX lingering for several seconds by requesting immediate removal (`r9b=0`) and expiring pending-removal entries in `effect_ctrl + 0xA0` under the owner actor write lock, plus detaching previous-host aura keys on host changes.
- Fixed peaceful out-of-combat idle arm-waving and silent-talk loops on Witch spouses by gating civilian fear recovery strictly to active combat (`evaluate_civilian_fear_recovery`).

## [2.3.7] - 2026-12-25

### Fixed
- Fixed Witch spouses accidentally hitting allied NPCs (causing allies to turn hostile toward Kliff) by replacing the blind proximity and HP enemy-detection fallback with Crimson Desert's native actor-relation check (`ServerAggroActorComponent::vt[+0x160]`, `0x02` Ally and `0x0B` Enemy) plus party, ally-buff, faction, and marriageable-NPC exclusions across every server targeting path.
- Fixed a persistent blue ice dome (`Active_IceShield`) remaining stuck on Wisdom Witches after combat by gating server cast VFX pulses behind `!can_spawn_client_vfx()` across all Loadout Ward branches and removing `Active_IceShield` from fallback bindings.

## [2.3.6] - 2026-12-25

### Added
- Pinned all `Nax-SpouseBeauty` `[Beauty]` custom outfits and stiletto boots directly to the top of the **Top** and **Boots** Wardrobe tabs under **Previews Only** (with automatic dress icon fallback for `Crimson Shadow Sorceress [Beauty]` / `0205_u`), eliminating manual searching or toggling `Previews Only` off.
- Included the full expanded 10-line `[Witch]` and `[Default]` banter pools in `sj_banter.cpp` and `NaxSpouseBanter.ini` (270 `[Witch]` lines and 240 `[Default]` lines matching `VoicePack v2.3.5`).

### Fixed
- Fixed Wardrobe tile label compaction stripping `" Armor"` inside `"Armored"` on `Obsidian Armored Witch [Beauty]` and `Crimson Armored Witch [Beauty]` by enforcing word boundaries.

## [2.3.5] - 2026-12-25

### Added
- Expanded every `[Witch]` mood-variant category (`Summon.Grumpy`, `Summon.Affectionate`, `IdleFollow.Grumpy`, `IdleFollow.Affectionate`, `CombatVictory.FiredUp`, `CombatVictory.Worried`, `AffectionKiss.Affectionate`, and `AffectionKiss.Playful`) and every `[Default]` situation and mood category in `sj_banter.cpp` and `NaxSpouseBanter.ini` to 10 unique lines each (270 `[Witch]` lines and 240 `[Default]` lines total).
- Rebuilt the optional voice pack as `Nax-SpouseJobs-VoicePack-v2.3.5.zip` with 1,590 studio-normalized 24 kHz mono 16-bit PCM `.wav` files (270 each for `Character_Elowen`, `Character_Areciel`, `Character_Bari`, `Character_Lyseleah`, and `Witch` fallback, plus 240 for `Default`), featuring five distinct expressive original synthetic voices with clean leading-hiss trimming, smooth fade-ins, and automatic real-time 50 Hz lip-sync.

### Fixed
- Replaced the oversized opaque black smoke/shard ambient aura (`1002397`) on Wisdom (`FrostWard`) and Modesty (`VoidWard`) Witches with the subtle ethereal body aura (`1000905`) and toned down ambient aura scaling (`0.32` idle / `0.55` combat) so the spouse is never obscured by a giant dark cloud.

## [2.3.4] - 2026-12-25

### Fixed
- Fixed Witch combat spell VFX (especially Modesty Abyss spells) lingering in the world long after combat by removing infinite looping `_wait1`, `_casting`, and `_switch_01` keys (`1001353`, `1001054`, `1000097`) from free-world-space spell VFX, tracking every conjure, projectile, impact, and flank-step effect on `spouse_client`, and passing the engine's verified `r8d = 0` remove argument so expired and post-combat effects clear immediately.
- Fixed spouses failing to remount a Wyvern after an earlier Wyvern dismount by force-dismounting stale vehicle state, clearing stale self-occupants from `veh_ride` seats before calling `rideOn`, using `force = 1` on pre-mount warps, and retrying `AutoRideWithPlayer` up to three times across mount and takeoff transitions.
- Fixed custom `.wav` voice packs not playing when the Subtitle Banter Bar (`EnableCustomBanter`) was turned off by decoupling custom voice playback from subtitle display, preventing forced Witch voice profiles from falling back to `Default`, and wrapping expanded 10-line `[Witch]` pools cleanly across 6-clip VoicePack folders.
- Improved Summon button responsiveness by separating manual Summon cooldown (`350 ms`) from `AutoCatchUp`, force-dismounting seated spouses before warping, passing `force = 1` immediately on manual Summon, and scheduling an automatic 400 ms follow-up warp if a fresh spawn is not yet beside Kliff.
- Improved follow keep-up reliability by trusting valid `<= 1000 m` distances on loaded spouse actors outside the ~30 m proximity list, resetting catch-up warp backoff whenever a warp makes progress instead of stalling for 30 seconds during normal sprinting, and tightening follow thresholds to `22 m` exploring / `18 m` in combat.

## [2.3.3] - 2026-12-25

### Fixed
- Upgraded all four Witch ambient auras to true continuous looping (`_switch`) character aura effects extracted from `effectinfo.staticinfoheader` (`1002397` wispy dark/violet smoke aura for Wisdom and Modesty, `1000170` crimson abyssal smoke aura for Power, `1000905` ethereal body aura for Goodness) that stay cleanly attached to her body with zero trailing ground splashes.
- Excluded `Skill_JiJeongTa_Lightning` from Witch combat spell selection so Wisdom and Goodness Witches use clean direct lightning (`Damage_Lightning`) instead of a ground shock field that could stun Kliff in melee range.

## [2.3.2] - 2026-12-25

### Fixed
- Restored normal hostile mob aggro on sight by keeping shared `AIState` ignore lists strictly scoped to pure civilian fear/runaway events `[0..30]`, while retaining per-actor panic event `0x53127AFB` blocking and calm-follow recovery exclusively on the married spouse.

## [2.3.1] - 2026-12-25

### Added
- Added **Witch Elemental School (Non-Witch)** (`WitchSchoolOverride` under `[Combat]`: `Auto`, `Power`, `Wisdom`, `Goodness`, `Modesty`) in the Hub Settings tab and `NaxSpouseJobs.ini` so players not married to a Witch can grant their spouse ranged Witch combat AI, elemental spells, ambient and Loadout wards, RPG Loadout scaling, Daemoness mind and jealousy, and `VoidEmbrace` kiss choreography, while keeping real Witches locked to their canonical elemental school and Abyss Gear Workshop, and cleanly skipping `2_phw` female casting clips on male (`2_phm`) spouses.
- Added **Witch Banter & Voice Pack** (`WitchVoiceProfile` under `[Banter]`: `Auto`, `Witch`, `Areciel`, `Elowen`, `Bari`, `Lyseleah`) in the Hub Settings tab and `NaxSpouseJobs.ini` so any spouse can use the `[Witch]` banter pool and any of the five Witch voice packs with 50 Hz lip-sync.
- Added automatic detection of `Nax-SpouseBeauty` custom outfits for `[Beauty]` Wardrobe labels.

### Fixed
- Fixed married Witches still cowering and screaming during combat by blocking unblocked panic event `0x53127AFB` on the spouse's per-actor `ServerAIActorComponent` hook and adding the four newly observed panic state hashes (`0xBA7DA7C7`, `0xB587081C`, `0xFD1310D9`, `0x0C38CD70`) to immediate per-actor calm-follow recovery, while keeping shared `AIState` ignore lists strictly scoped to pure civilian fear/runaway events `[0..30]` so hostile mobs always aggro normally.
- Fixed missing idle and combat ambient Witch aura caused by `EffectInfo` not storing ASCII `.pae` strings at runtime by falling back to verified, silent, school-matched glow/mist `EffectInfo` keys (`1000343` Fire, `1000523` Frost, `1000578` Storm, `1001676` Void) with idle/combat scaling and periodic pulse refresh.

## [2.3.0] - 2026-12-24

### Added
- Gave all four married Witches (`Areciel`, `Elowen`, `Bari`, and `Lyseleah`) the `Daemoness` personality with fearless combat stances, a jealousy sensor for nearby female NPCs, grounded `VoidEmbrace` lip-to-lip kiss choreography, and `KissWhisper` dialogue.
- Expanded `[Witch]` banter pools in `sj_banter.cpp` and `NaxSpouseBanter.ini` to 10 distinct lines per base situation.
- Added 160% base Witch Divine Power scaling and innate school-matched elemental combat auras with crimson smoke and violet mist VFX and a clean OFF fallback.
- Added 1500 ms post-spawn custom Wardrobe Boots re-assertion so custom boots persist cleanly after full-body upperbody outfit loads.

### Fixed
- Fixed Quit-to-Desktop hangs after combat and fast travel by removing `AutoCatchUp` despawn/respawn churn (switching to safe `FnTeleportWithYaw` warps with a 30-second barrier backoff), calling `FnJoinParty` before `FnOpenParty` so Kliff's open party is never double-opened, and gating `SummonSpouse` and `uiMode == 5` Logout teardown with `session_epoch`.
- Fixed `AutoCatchUp` false-far warp loops by reading the engine's authoritative `prox_list` distance first, restoring the 1000 m loaded-client sector-desync guard, and detecting out-of-proximity spouses cleanly.
- Prevented Witch AoE spells from falling back to the NPC caster and hitting the player, and blacklisted `1001054`/`1001353` from ambient aura VFX.
- Filtered peasant outfits from the Witch Wardrobe, pinned custom Havok dresses, and fixed `Hidden (NONE)` to strip vanilla NPC parts by engine slot ID.
- Clarified public reuse and permission terms in `LICENSE` (Nax Source-Available License 1.1).

## [2.2.0] - 2026-12-22

### Added
- Added `SensualEmbrace` as the lead lip-to-lip kiss choreography and locked the kiss rotation strictly to four real dead-center lip-to-lip embraces (`SensualEmbrace`, `PassionatePullIn`, `ClassicEmbrace`, and `PlayfulDoublePeck`).
- Added clipboard copy, cut, and paste (`Ctrl+C`, `Ctrl+X`, and `Ctrl+V`) support to the Wardrobe and Loadout search boxes.
- Expanded every base banter event in `NaxSpouseBanter.ini` to at least six distinct lines for both `[Default]` and `[Witch]` profiles, paired with an expanded optional Voice Pack (`Nax-SpouseJobs-VoicePack-v2.2.0.zip`) containing 696 normalized 24 kHz mono 16-bit PCM voice clips across all six voice folders.

### Fixed
- Restored visible vertical speech lip-sync through `LOD 1` while removing sideways lip-corner pinch and mouth grimace from Companion Mind facial expressions.
- Removed awkward forehead, cheek, neck, and broken-dip kiss variants and fixed inverted torso lean signs during close embraces.
- Updated repository license to the Nax Source-Available License 1.1.

## [2.1.0] - 2026-12-21

### Added
- Added a stat-driven Companion RPG Loadout system (`Focus`, `Relic`, `Vestment`, and `Talisman` slots with 80 curated items sorted alphabetically, live search, scrollbar, and real 2D DDS icons loaded directly from `0012/0.pamt`) while keeping Wardrobe strictly in charge of visible female `2_phw` outfits.
- Wired Loadout stats directly into Witch combat: Spell Power triggers up to two bonus elemental damage pulses and stronger impact VFX, Cast Speed scales spell cooldowns and prepare times, AoE bonuses expand target caps up to 8 enemies, Defense and Vestments grant native server Wards (`Active_IceShield`, `Passive_Aura_ElectricityArea`, `Passive_Effect_Burn`, and `Passive_Effect_VoidKnight_Effect`), and Talismans grant Party Rush Aura (`Skill_RushAttackBuff`) and Regeneration Aura (`Active_Recovery_HP`), while keeping each Witch locked to her own canonical spellset.
- Added a 20 Hz ranged Witch combat AI running directly on the married `LivingTogether` Witch actor, including 4-stage spellcasting (Prepare, Release, Travel, Impact) with native `2_phw` Witch casting and locomotion animations, 6 full-body `IPoseModifier` spellcasting choreographies (`ArcaneLance`, `TempestNova`, `SkyCall`, `DualBarrage`, `RadiantBlessing`, and `VoidVortex`), and aggressive lateral Arcane Flank-Step positioning.
- Added 6 auto-rotating `RealLipKiss` embrace variants (`ClassicEmbrace`, `CheekCuppedDeep`, `PlayfulDoublePeck`, `PassionatePullIn`, `ForeheadToLips`, and `JawlineCaressSway`).
- Updated default `[Witch]` combat banter with fearless partner-in-crime lines.

### Fixed
- Fixed Quit to Desktop and Logout stability after combat by removing redundant party calls on `AutoCatchUp` warps, guarding uninitialized `(0, 0, 0)` sector warps, removing unmanaged animation load refs, bumping the server session epoch on `uiMode == 5` Logout, and keeping live server-actor teardown lock-safe.
- Restored normal hostile enemy aggro while keeping married Witches from cowering or screaming by limiting `AIState` ignore-list suppression strictly to pure civilian fear and runaway events and restoring original pools on actor destruction and Logout.
- Hardened `AutoCatchUp` with post-warp distance verification, a `force=1` retry on the player's exact tile, `SpouseWarp diag` logging, and a clean 2-tick party-leave, despawn, and re-summon recovery path when a spouse remains stuck on steep terrain.
- Added instant post-combat offensive spell VFX cleanup and paused the Witch animation workflow cleanly while the Pause Menu is open.
- Blocked `CreateItemAndEquip` calls on female `2_phw` spouses so incompatible player gear never strips their visible NPC mesh, and removed lazy `IconInfoManager` loads from the server worker thread.

## [2.0.0] - 2026-12-14

### Added
- Added Companion Mind AI (`[Mind]`, `NaxSpouseMind.ini`), a zero-code-patch emotional state, rolling memory, world-sensor, procedural facial expression, and autonomous Utility AI system for married spouses.
- Added persistent per-spouse `Warmth`, `Mood`, `Tension`, `SocialNeed`, and `Personality` (`Balanced`, `Fierce`, `Analytical`, `Nurturing`, `Guarded`, mapped automatically from Witch school by default) stored atomically in `NaxSpouseMind.ini`.
- Added read-only AOB-verified engine sensors for live player and spouse HP, actor weather bitmask, in-game 24-hour clock, and combat engagement.
- Added subtle continuous procedural facial expressions (brows, cheeks, eyelids, lip corners, and head gaze) driven through a lock-free `IPoseModifier` seqlock that yields cleanly to active lip-kisses and voice lip-sync.
- Added autonomous Utility AI decisions (`CastProtectiveBlessing`, `EquipCombatWeapon`, `HoldBackCombat`, `PressCombatAggro`, and `InitiateAffection`) with a 12-second tactical pullback grace window, user toggles, cooldown controls, and a live Companion Mind status strip in the Hub.
- Upgraded the radial `Kiss` interaction into a 5-beat living lip-to-lip embrace choreography featuring rhythmic lip and lower-chin motion, coupled body sway, chest breathing rise, a tender mid-kiss breath pause with a smooth opposite-side head-tilt switch, caressing jawline and waist hand IK, active shoulder embrace from your spouse, and natural curling across all 24 finger phalanges.
- Added a native custom `.wav` voice pack engine (`EnableCustomVoicePacks`, `CustomVoiceVolumePercent`) reading optional 16-bit PCM `.wav` clips from `bin64\NaxSpouseVoices\` via `System32\winmm.dll` with precomputed 50 Hz audio-amplitude lip-sync on your standing spouse.
- Expanded `NaxSpouseBanter.ini` across 18 interactive, romantic, situational, and mood-qualified events (`CombatStart`, `CombatVictory`, `PlayerLowHp`, `WardrobeChange`, `RideStart`, `WeatherHarsh`, `Nightfall`, `ShopTease`, `AutonomousAction`, plus `<Event>.<Emotion>` variants) with non-destructive in-memory default fallback for existing user INI files.
- Added canonical Witch display names (`Areciel`, `Elowen`, `Bari`, and `Lyseleah`) in the Hub header, subtitle speaker bar, and voice folder lookup.
- Added `GameState` loading, menu, and logout suppression (`mode_mgr + 0x30`) to silence banter, voice playback, facial expressions, and active pose hooks during non-gameplay transitions with a brief settle grace window.

### Fixed
- Suppressed generic non-romantic native voice barks during `AffectionKiss` and deferred post-kiss romantic banter until lips part cleanly.
- Gated `AutoRideWithPlayer` and periodic Fight-mode aggro mirroring on active follow state (`spouse_following_`) so non-following spouses never spam mount requests or ride banter after loading screens.
- Stopped active kiss sequences immediately when `EnableRealLipKiss` is disabled mid-kiss while keeping Companion Mind expression and voice lip-sync hooks intact.
- Ensured Companion Mind dispatches a throttled read-only aggro probe whenever periodic `SyncSpouseCombat` is inactive so combat detection works even with combat control disabled or while a spouse is not following.

## [1.10.0 - 1.10.8] - 2026-12-14

### Added
- Added procedural real lip-to-lip kiss support via zero-code-patch `IPoseModifier` vtable hooks on Kliff and your married spouse (`EnableRealLipKiss`, `RelabelCheekKissPrompt`, `KissDurationSeconds`, `KissHeadTiltDegrees`, `KissSpouse`).
- Injected `CheekKiss` into the married spouse radial menu (`InteractionGroup + 0xE8`), bypassed only `CheckBuffTag` while preserving marital checks, and relabeled the prompt cleanly to `Kiss`.

### Fixed
- Verified the `scene_obj + 0x50` to `CharacterScene` (`-0x28`) `PoseModifierManager` pointer chain and `TrocTrInteractionDoStepReq` (`0x0B3D`) payload offsets.
- Tuned height-adaptive lip contact spacing, terrain slope clamping, torso straightening, head pitch/chin angles, and embrace arm IK targets across iterations `1.10.1` through `1.10.8`.

## [1.9.0 - 1.9.12] - 2026-12-14

### Added
- Added direct native Buy Shop, Sell Shop, and Witch Abyss Gear Workshop (`Add Socket`, `Embed`, `Extract`) buttons inside the Hub Companion tab.
- Enriched live Spouse Wardrobe entries with localized English item names and matching 2D DDS preview icons resolved from `ItemInfoManager`, `ItemPartManager`, and `IconInfoManager`, along with `Previews Only` and `All (+NPC)` filtering.

### Fixed
- Preserved native `CharacterInfo + 0x2E0` spouse chat options alongside preserved job interactions and bypassed non-married shop condition checks cleanly.
- Restricted `InteractionInfo + 0x90` passenger-seat augmentation strictly to rideable mounts so chests, drawers, and puzzles are never modified.
- Fixed Wardrobe search typing, overlapping banter subtitles, and Wyvern co-riding seat indices.

## [1.8.0 - 1.8.1] - 2026-12-12

### Added
- Rebuilt the in-game Spouse Hub with Direct2D (`ID2D1DCRenderTarget`) for crisp Dark-Mode rendering without hooking DXGI swapchains or conflicting with ReShade.

### Fixed
- Fixed cross-map `SummonSpouse` teleportation, rapid-respawn stability, Witch Wardrobe multi-mesh slot replacement, exit hang cleanup, and silent `Speak Banter` fallback.

## [1.7.0] - 2026-12-12

### Added
- Added Witch Spouse Elemental Combat Magic so all four married Witch spouses cast elemental spells on engaged hostile enemies and grant school blessings to the player in Fight mode.

## [1.6.0 - 1.6.3] - 2026-12-11

### Added
- Added Live Spouse Wardrobe customization across 15 outfit slots backed by `AppearanceTableLoader` and `CharacterPartManager::changePartPrefabs` with persistent `NaxSpouseOutfits.ini` profiles.
- Added the unified Dark-Mode Hub UI on `Ctrl+F2` with real Crimson Desert DDS clothing icons decoded read-only from `0012/0.pamt`, keyword search, draggable scrollbars, and click-to-rebind hotkeys.

## [1.5.0] - 2026-12-11

### Added
- Added live `Fight` and `Passive` spouse combat stances, optional INI weapon equipping (`SpouseWeaponItemKey`), and Horse and Wyvern co-riding (`EnableRideTogether`, `AutoRideWithPlayer`).

## [1.4.0] - 2026-12-10

### Added
- Added the situational Spouse Banter engine combining native `ClientAIDialogPlayer` voiced barks with customizable dark translucent subtitles from `NaxSpouseBanter.ini`.

## [1.3.0 - 1.3.1] - 2026-12-10

### Added
- Added native Party follow and combat companion support (`AutoFollowOnSummon`, `ToggleSpouseFollow`) and injected `Npc_Order_Follow` and `Npc_Order_Follow_Defensive` onto married spouse radial menus.

## [1.2.0 - 1.2.3] - 2026-12-09 to 2026-12-10

### Added
- Added the dynamic per-NPC pronoun fix (`FixNpcPronouns`) replacing singular `"them"` chat prompts with `"her"` or `"him"` based on the closest living NPC's gender.

### Fixed
- Updated AOB signatures, `CharacterInfo` offsets, and `DoStepReq` opcode for Crimson Desert `v1.0.0.3999` and restricted pronoun rewrites strictly to short singular UI prompts.

## [1.1.0] - 2026-12-07

### Added
- Added regular romance and affection interactions on married spouses, the configurable timed affection buff via `TrocTrInteractionDoStepReq` (`0x0B3D`), and the optional `SummonSpouse` command.

## [1.0.0] - 2026-12-03

### Added
- Initial standalone release of `Nax-SpouseJobs` (`NaxSpouseJobs.asi` + `winmm.dll` ASI loader) preserving Witch stores and all 171 marriageable job NPCs after marriage with zero executable code patching.
