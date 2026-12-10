# Nax-SpouseJobs (`NaxSpouseJobs.asi`)

`Nax-SpouseJobs` is a standalone native Windows x64 ASI plugin built with the shared `winmm.dll` ASI loader and zero executable code patching. It preserves married spouses' shop and service jobs in Crimson Desert (including all four Witch stores plus blacksmiths, stables, churches, taverns, and merchants), exposes vanilla spouse romance and affection interactions as regular actions on married spouses, grants a timed affection buff when you show affection to your spouse, and provides an optional Summon Spouse hotkey.

- **Root-cause job preservation on `LivingTogether` spouses:** When an NPC marries and relocates to your house, the game keeps her `NpcInfo` store and service flags intact on the spawned actor but stops running her public town `NPCSchedule`, which normally supplied her `Npc_Shop_360` or `Npc_FuncNpcTalk_360` interaction. `Nax-SpouseJobs` resolves those interaction indices dynamically by name at runtime and augments the static `CharacterInfo` fallback interaction table (Tier 3) for every marriageable job NPC, while also running a live settled-world guard (Tier 1) that appends missing interactions via the engine's native array grow (and mirrors them onto the server worker shard).
- **Regular romance and affection interactions on married spouses:** Dynamically scans `InteractionInfoManager` for vanilla spouse affection interactions (hug, kiss if present in the game's table, embrace, pet, lift, watch scenery, sit together) and exposes them as regular interactions exclusively on confirmed married (`MaritalState == 2`) spouse actors alongside their jobs. Supports `ExtraSpouseInteractions` in `NaxSpouseJobs.ini` to add any additional `InteractionInfo` name or numeric key.
- **Affection buff (`EnableAffectionBuff`):** Observes `TrocTrInteractionDoStepReq` (`0x0B3D`) through a zero-code-patch vtable wrapper on the writable handler singleton and applies a configurable vanilla stamina/recovery buff (`AffectionBuffSkillKey=10030` by default) to the player via `ServerSkillActorComponent` whenever you perform a tracked affection interaction with your married spouse.
- **Summon Spouse hotkey (`SummonSpouse`):** Dispatches a server-shard command that uses the engine's native `LivingTogether` spawn/despawn routine to bring your married spouse to your current location.
- **Configurable scope and instant restore:** Configure `[General]`, `[Romance]`, and optional `[Hotkeys]` (`ToggleEnabled`, `DumpSpouseStatus`, and `SummonSpouse`, all `None` by default so they never collide with sibling plugins) in `NaxSpouseJobs.ini` with live hot-reloading. Disabling the plugin restores the original `CharacterInfo` interaction tables cleanly.

## Building From Source

Run `.\build.ps1` in PowerShell with Visual Studio Build Tools (MSVC x64 + CMake) installed. Pass `-GameBin64 "<path-to-bin64>"` to run offline AOB verification against `CrimsonDesert.exe` and copy `NaxSpouseJobs.asi` and `winmm.dll` into your game directory after a passing build and test run.

## License

Licensed under the Nax Source-Available License 1.0. See [LICENSE](./LICENSE) and [THIRD-PARTY-NOTICES.txt](./THIRD-PARTY-NOTICES.txt).
