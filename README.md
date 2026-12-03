# Nax-SpouseJobs (`NaxSpouseJobs.asi`)

`Nax-SpouseJobs` is a standalone native Windows x64 ASI plugin built in the same repository and sharing the same `winmm.dll` ASI loader. It prevents married spouses in Crimson Desert (including all four Witch stores plus blacksmiths, stables, churches, taverns, and merchants) from losing their shop and service interactions when they move into your residence, with zero executable code patching.

- **Root-cause preservation on `LivingTogether` spouses:** When an NPC marries and relocates to your house, the game keeps her `NpcInfo` store and service flags intact on the spawned actor but stops running her public town `NPCSchedule`, which normally supplied her `Npc_Shop_360` or `Npc_FuncNpcTalk_360` interaction. `Nax-SpouseJobs` resolves those interaction indices dynamically by name at runtime and augments the static `CharacterInfo` fallback interaction table (Tier 3) for every marriageable job NPC, while also running a live settled-world guard (Tier 1) that appends the job interaction via the engine's native array grow (and mirrors it onto the server worker shard) if a married spouse actor carries dynamic override interactions without her job entry.
- **Configurable scope and instant restore:** Configure `Enabled`, `PreserveWitches`, `PreserveAllJobNpcs`, `LiveDynamicGuard`, and optional hotkeys (`ToggleEnabled` and `DumpSpouseStatus`, both `None` by default so they never collide with sibling plugins) in `NaxSpouseJobs.ini` with live hot-reloading. Disabling the plugin restores the original `CharacterInfo` interaction tables cleanly.

## Building From Source

Run `.\build.ps1` in PowerShell with Visual Studio Build Tools (MSVC x64 + CMake) installed. Pass `-GameBin64 "<path-to-bin64>"` to copy `NaxSpouseJobs.asi` and `winmm.dll` into your game directory after a passing build and test run.

## License

Licensed under the Nax Source-Available License 1.0. See [LICENSE](./LICENSE) and [THIRD-PARTY-NOTICES.txt](./THIRD-PARTY-NOTICES.txt).
