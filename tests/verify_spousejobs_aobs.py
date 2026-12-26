"""Offline verification of every Nax-SpouseJobs AOB signature, zero-code-patch invariant, static CRT, and DLL load/unload safety."""

import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile


def load_pe_code_and_sections(exe_path: str):
    with open(exe_path, "rb") as f:
        data = f.read()
    pe_off = struct.unpack_from("<I", data, 0x3C)[0]
    num_sec = struct.unpack_from("<H", data, pe_off + 6)[0]
    opt_size = struct.unpack_from("<H", data, pe_off + 20)[0]
    base_of_code = struct.unpack_from("<I", data, pe_off + 24 + 20)[0]
    sec_off = pe_off + 24 + opt_size
    secs = []
    best = None
    exact = None
    for i in range(num_sec):
        o = sec_off + i * 40
        name = data[o : o + 8].rstrip(b"\x00").decode("ascii", "ignore")
        vsize, vaddr, rsize, rptr, _, _, _, _, chars = struct.unpack_from("<IIIIIIHHI", data, o + 8)
        secs.append((name, vaddr, vsize, rptr, rsize, chars))
        if base_of_code and vaddr == base_of_code and (chars & 0xE0000000) == 0x60000000:
            exact = (vaddr, data[rptr : rptr + rsize])
        elif (chars & 0xE0000020) == 0x60000020:
            if best is None or rsize > best[1]:
                best = (vaddr, rsize, rptr)
    if exact is not None:
        return exact[0], exact[1], secs
    if best is not None:
        return best[0], data[best[2] : best[2] + best[1]], secs
    raise RuntimeError("Primary executable code section not found")


def find_unique(code: bytes, cva: int, pat: str) -> int:
    parts = [re.escape(bytes([int(x, 16)])) if x != "??" else b"." for x in pat.split()]
    hits = [m.start() for m in re.finditer(b"".join(parts), code, re.DOTALL)]
    if len(hits) != 1:
        raise AssertionError(f"Expected 1 hit for '{pat}', got {len(hits)}")
    return hits[0]


def rip_rel(code: bytes, cva: int, off: int, disp_off: int, ins_len: int) -> int:
    disp = struct.unpack_from("<i", code, off + disp_off)[0]
    return cva + off + ins_len + disp


def load_pe_import_dlls(dll_path: str):
    with open(dll_path, "rb") as f:
        data = f.read()
    assert data[:2] == b"MZ"
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    assert data[pe : pe + 4] == b"PE\x00\x00"
    nsec = struct.unpack_from("<H", data, pe + 6)[0]
    opts = struct.unpack_from("<H", data, pe + 20)[0]
    seco = pe + 24 + opts
    secs = []
    for i in range(nsec):
        o = seco + i * 40
        vs, va, rs, rp = struct.unpack_from("<IIII", data, o + 8)
        secs.append((va, vs, rp, rs))

    def r2o(rva):
        for va, vs, rp, rs in secs:
            if va <= rva < va + max(vs, rs) and (rva - va) < rs:
                return rp + (rva - va)
        return None

    imp_rva, imp_size = struct.unpack_from("<II", data, pe + 24 + 120)
    if imp_rva == 0 or imp_size == 0:
        return []
    io = r2o(imp_rva)
    dlls = []
    while True:
        orig_first, _, _, name_rva, first_thunk = struct.unpack_from("<IIIII", data, io)
        if orig_first == 0 and name_rva == 0 and first_thunk == 0:
            break
        no = r2o(name_rva)
        dlls.append(data[no : data.index(b"\x00", no)].decode("ascii").lower())
        io += 20
    return dlls


def run_all(exe_path: str, name_filter: str = "") -> int:
    cva, code, secs = load_pe_code_and_sections(exe_path)
    repo_root = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
    dist_dir = os.path.join(repo_root, "dist")
    passed = 0
    failed = 0

    def assert_in_module(rva: int, label: str):
        for name, va, vs, _, rs, _ in secs:
            if va <= rva < va + max(vs, rs):
                return
        raise AssertionError(f"{label} at 0x{rva:X} is outside all PE sections")

    def assert_writable(rva: int, label: str):
        for name, va, vs, _, rs, chars in secs:
            if va <= rva < va + max(vs, rs):
                assert (chars & 0x80000000) != 0, f"{label} at 0x{rva:X} is in non-writable section {name}"
                return
        raise AssertionError(f"{label} at 0x{rva:X} is outside all PE sections")

    def assert_in_code(rva: int, label: str):
        if cva <= rva < cva + len(code):
            return
        for name, va, vs, _, rs, chars in secs:
            if name == ".ecode" and (chars & 0x20000000) != 0 and va <= rva < va + max(vs, rs):
                return
        raise AssertionError(f"{label} at 0x{rva:X} is outside executable code sections")

    def check(name: str, fn):
        nonlocal passed, failed
        if name_filter and name_filter not in name:
            return
        try:
            fn()
            passed += 1
            print(f"[PASS] tests/verify_spousejobs_aobs.py::{name}")
        except Exception as exc:
            failed += 1
            print(f"[FAIL] tests/verify_spousejobs_aobs.py::{name} -> {exc}")

    def test_static_info_manager_aobs_resolve_uniquely():
        o_gc = find_unique(code, cva, "48 8B 05 ?? ?? ?? ?? 48 8B 88 C8 00 00 00 48 8B 01 48 8D 4D 80 48 89 4C 24 70 C7 44 24 78 00 00 00 00")
        assert_writable(rip_rel(code, cva, o_gc, 3, 7), "g_game_client")

        o_cn = find_unique(code, cva, "B9 14 0B 00 00 66 89 4D 90 88 45 92")
        assert_writable(rip_rel(code, cva, o_cn + 0x14, 3, 7), "g_client_net")

        o_chr = find_unique(code, cva, "8B D3 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 85 C0 48 0F 45 C8 0F B7 41 70 66 89 85 D0 01 00 00 B9 FF FF 00 00")
        assert_writable(rip_rel(code, cva, o_chr + 0x02, 3, 7), "g_char_info_mgr")

        o_ii = find_unique(code, cva, "41 0F B7 54 24 10 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 85 C0 48 0F 45 C8 0F B6 41 1A 3C 03")
        assert_writable(rip_rel(code, cva, o_ii + 0x06, 3, 7), "g_interaction_info_mgr")

        o_ns = find_unique(
            code, cva,
            "0F B7 B1 A4 00 00 00 81 FE FF FF 00 00 74 ?? 48 8B 0D ?? ?? ?? ?? 8B D6 E8 ?? ?? ?? ?? "
            "48 8B 0D ?? ?? ?? ?? 48 85 C0 48 0F 45 C8 0F B7 51 12 81 FA FF FF 00 00 74 ?? 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ??"
        )
        assert code[o_ns + 0x0F : o_ns + 0x12] == bytes.fromhex("48 8B 0D")
        assert code[o_ns + 0x37 : o_ns + 0x3A] == bytes.fromhex("48 8B 0D")
        assert_writable(rip_rel(code, cva, o_ns + 0x0F, 3, 7), "g_npc_info_mgr")
        assert_writable(rip_rel(code, cva, o_ns + 0x37, 3, 7), "g_store_info_mgr")

    def test_living_together_and_dynamic_interaction_aobs_resolve_uniquely():
        o_lock = find_unique(
            code, cva,
            "49 8B 45 68 48 8B 98 C8 00 00 00 48 85 DB 74 ?? 49 8B 55 08 48 8D 8D ?? ?? 00 00 E8 ?? ?? ?? ?? "
            "90 4C 89 7C 24 58 44 89 7C 24 60 4C 8D 44 24 58 33 D2 48 8B CB E8"
        )
        assert code[o_lock + 0x1B] == 0xE8
        assert_in_code(rip_rel(code, cva, o_lock + 0x1B, 1, 5), "fn_actor_read_lock")

        o_wlock = find_unique(
            code, cva,
            "48 89 5C 24 08 57 48 83 EC 20 48 89 11 48 8B DA 44 88 41 08 48 8B F9 41 80 F8 01 75 32 B9 01 00 00 00 F0 0F C1 4A 08"
        )
        assert_in_code(cva + o_wlock, "fn_actor_write_lock")

        o_wunlock = find_unique(
            code, cva,
            "48 89 5C 24 10 57 48 83 EC 20 48 8B 39 0F B6 59 08 48 8B 07 33 D2 48 8B CF FF 50 20 80 FB 01 75 2E B8 FF FF FF FF F0 0F C1 47 08"
        )
        assert_in_code(cva + o_wunlock, "fn_actor_write_unlock")

        o_lt = find_unique(code, cva, "4C 8D 45 48 0F B7 17 49 8B CC E8 ?? ?? ?? ?? 48 85 C0 74 ?? 0F B6 40 0E")
        assert code[o_lt + 0x0A] == 0xE8
        assert_in_code(rip_rel(code, cva, o_lt + 0x0A, 1, 5), "fn_get_living_together_entry")

        o_grow = find_unique(code, cva, "8B 91 88 00 00 00 85 D2 74 ?? 41 39 51 0C 73 ?? 49 8B C9 E8 ?? ?? ?? ?? 48 8B 9E 80 00 00 00 8B 86 88 00 00")
        assert code[o_grow + 0x13] == 0xE8
        assert_in_code(rip_rel(code, cva, o_grow + 0x13, 1, 5), "fn_dyn_interaction_grow")

        o_empty = find_unique(code, cva, "48 8D 35 ?? ?? ?? ?? 48 89 75 D7 4C 89 65 DF 66 44 89 75 E7 4C 89 65 EF 48 89 75 EF B8 02 00 00 00")
        assert code[o_empty : o_empty + 3] == bytes.fromhex("48 8D 35")
        assert_in_module(rip_rel(code, cva, o_empty, 3, 7), "g_empty_pa_string_sentinel")
        assert bytes.fromhex("49 81 C4 08 02 00 00") in code[max(0, o_empty - 0x300) : o_empty], \
            "CharacterInfo static interaction vector offset (+0x208) not found in getInteractions"
        assert bytes.fromhex("49 81 C4 18 02 00 00") in code[max(0, o_empty - 0x300) : o_empty], \
            "CharacterInfo extended interaction vector offset (+0x218) not found in getInteractions"

    def test_server_mirror_dispatch_aobs_resolve_uniquely():
        o_sam = find_unique(code, cva, "44 8B 45 80 48 8D 55 D8 48 8B 0D ?? ?? ?? ?? 48 8B 09 E8 ?? ?? ?? ?? 90 80 7D E8 00")
        assert code[o_sam + 0x08 : o_sam + 0x0B] == bytes.fromhex("48 8B 0D")
        assert code[o_sam + 0x12] == 0xE8
        assert code[o_sam + 0xEA : o_sam + 0xED] == bytes.fromhex("48 8D 05")
        assert code[o_sam + 0xF9] == 0xE8
        assert_writable(rip_rel(code, cva, o_sam + 0x08, 3, 7), "g_server_actor_mgr")
        assert_in_code(rip_rel(code, cva, o_sam + 0x12, 1, 5), "fn_find_actor_by_key")
        assert_in_module(rip_rel(code, cva, o_sam + 0xEA, 3, 7), "actor_ref_dtor_vt")
        assert_in_code(rip_rel(code, cva, o_sam + 0xF9, 1, 5), "fn_actor_ref_release")

        o_80e = find_unique(code, cva, "41 BC 0E 08 00 00 66 44 89 65 AF C6 45 B1 FF 44 88 7D B2 48 8B 43 08 8B 48 60 89 4D B3 66 C7 45 B7 01 01 C6 45 B9 00")
        assert code[o_80e + 0x30] == 0xE8
        assert code[o_80e + 0x38 : o_80e + 0x3B] == bytes.fromhex("44 8B 05")
        assert code[o_80e + 0x3F] == 0xE8
        assert code[o_80e + 0x47 : o_80e + 0x4A] == bytes.fromhex("48 8B 05")
        assert code[o_80e + 0x5B] == 0xE8
        assert_in_code(rip_rel(code, cva, o_80e + 0x30, 1, 5), "fn_get_troc_handler_mgr")
        assert_in_module(rip_rel(code, cva, o_80e + 0x38, 3, 7), "g_troc_handler_table_ver")
        assert_in_code(rip_rel(code, cva, o_80e + 0x3F, 1, 5), "fn_find_troc_handler")
        assert_writable(rip_rel(code, cva, o_80e + 0x47, 3, 7), "g_server_net")
        assert_in_code(rip_rel(code, cva, o_80e + 0x5B, 1, 5), "fn_alloc_server_timer_task")

        o_post = find_unique(code, cva, "48 89 5C 24 08 48 89 74 24 20 57 48 83 EC 20 48 8B 7A 38 65 48 8B 04 25 58 00 00 00 48 8B 30 45 8B 50 1C")
        assert_in_code(cva + o_post, "fn_post_server_timer_packet")

    def test_romance_summon_and_affection_buff_aobs_resolve_uniquely():
        o_spawn = find_unique(
            code, cva,
            "48 89 5C 24 10 44 88 44 24 18 55 56 57 41 54 41 55 41 56 41 57 48 8B EC 48 81 EC 80 00 00 00 41 0F B7 F9 48 8B F2 4C 8B E9"
        )
        assert_in_code(cva + o_spawn, "fn_spawn_or_unspawn_living_together_npc")
        assert code[o_spawn + 0x5C] == 0xE8
        assert_in_code(rip_rel(code, cva, o_spawn + 0x5C, 1, 5), "fn_get_active_living_together_entry")

        # In-place LivingTogether Witch combat: ServerAIActorComponent::initializeAI (0x02381310)
        # and read-only active buff inspection helper ActiveBuffElem::getBuffObj (0x02527670).
        assert_in_code(
            cva + find_unique(
                code, cva,
                "48 89 5C 24 08 48 89 74 24 18 48 89 7C 24 20 55 41 54 41 55 41 56 41 57 48 8D AC 24 B0 FB FF FF"
            ),
            "fn_initialize_ai",
        )
        assert_in_code(
            cva + find_unique(
                code, cva,
                "40 53 48 83 EC 20 0F B7 91 EA 00 00 00 48 8B D9 81 FA FF FF 00 00 74 32"
            ),
            "fn_get_active_buff_entry",
        )
        o_add_pb = find_unique(
            code, cva,
            "E8 ?? ?? ?? ?? 84 C0 75 51 8B 05 ?? ?? ?? ?? 4C 8D 84 24 A8 00 00 00 48"
        )
        assert code[o_add_pb + 0x09 : o_add_pb + 0x0B] == bytes.fromhex("8B 05")
        assert_in_module(rip_rel(code, cva, o_add_pb + 0x09, 2, 6), "g_passive_buff_default_tag")
        assert code[o_add_pb + 0x55] == 0xE8
        assert_in_code(rip_rel(code, cva, o_add_pb + 0x55, 1, 5), "fn_add_passive_skill_buff")

        o_rem_pb = find_unique(
            code, cva,
            "E8 ?? ?? ?? ?? 84 C0 74 15 4C 8D 4C 24 20 44 8B C5 48 8D 54 24 58 48 8B"
        )
        assert code[o_rem_pb + 0x19] == 0xE8
        assert_in_code(rip_rel(code, cva, o_rem_pb + 0x19, 1, 5), "fn_remove_passive_skill_buff")
        assert_in_code(
            cva + find_unique(
                code, cva,
                "48 89 5C 24 10 55 56 57 41 54 41 55 41 56 41 57 48 8B EC 48 83 EC 70 49 8B D8 4C 8B"
            ),
            "fn_update_share_value",
        )
        rva_is_weapon_out = cva + find_unique(
            code, cva,
            "40 53 48 83 EC 20 33 DB 39 59 50 74 22 44 8B 41 50 8B D3 45 85 C0 74 17 4C 8B 49 48"
        )
        assert_in_code(rva_is_weapon_out, "fn_is_weapon_out")

        rva_equip_default_items = cva + find_unique(
            code, cva,
            "48 89 54 24 10 48 89 4C 24 08 55 53 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 78 F7 FF FF 48 81 EC 88 09 00 00 4C 8B E9"
        )
        assert_in_code(rva_equip_default_items, "fn_equip_default_items")

        rva_change_buff_level = cva + find_unique(
            code, cva,
            "48 89 5C 24 20 48 89 54 24 10 48 89 4C 24 08 55 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 F0 FE FF FF 48 81 EC 10 02 00 00 49 8B F1 41 0F B7 D8 4C 8B E1 48 8B 01 48 8B 78 08 E8"
        )
        assert_in_code(rva_change_buff_level, "fn_change_buff_level")

        o_skill = find_unique(
            code, cva,
            "49 8B 4F 68 C6 44 24 28 01 C6 44 24 20 01 41 B1 01 4C 8D 45 7F 48 8D 55 8F 48 8B 89 F0 00 00 00 E8"
        )
        assert code[o_skill + 0x20] == 0xE8
        assert_in_code(rip_rel(code, cva, o_skill + 0x20, 1, 5), "fn_apply_self_skill")
        assert code[o_skill + 0x2A : o_skill + 0x2D] == bytes.fromhex("48 8B 0D")
        assert_writable(rip_rel(code, cva, o_skill + 0x2A, 3, 7), "g_skill_info_mgr")

        o_l10n = find_unique(
            code, cva,
            "8B 41 18 48 8B 0D ?? ?? ?? ?? 3B 41 60 72 08 48 8D 05 ?? ?? ?? ?? C3"
        )
        assert code[o_l10n + 3 : o_l10n + 6] == bytes.fromhex("48 8B 0D")
        rva_l10n = rip_rel(code, cva, o_l10n + 3, 3, 7)
        assert_writable(rva_l10n, "g_l10n_mgr")

        o_l10n_fb1 = find_unique(
            code, cva,
            "B2 1C 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 49 89 86 A0 01 00 00 48 8B 7D A0 33 DB"
        )
        assert rip_rel(code, cva, o_l10n_fb1 + 2, 3, 7) == rva_l10n, "g_l10n_mgr fallback 1 mismatch"

        o_l10n_fb2 = find_unique(
            code, cva,
            "89 44 24 28 B2 0B 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 89 44 24 20 48 8B 08 4C 8B 41 08 33 D2 48 8B C8"
        )
        assert rip_rel(code, cva, o_l10n_fb2 + 6, 3, 7) == rva_l10n, "g_l10n_mgr fallback 2 mismatch"

        o_mcond = find_unique(
            code, cva,
            "48 C7 41 10 00 00 00 00 48 8D 05 ?? ?? ?? ?? 48 89 01 C7 41 1A FF FF 00 00 48 8B C1 C3"
        )
        assert code[o_mcond + 0x08 : o_mcond + 0x0B] == bytes.fromhex("48 8D 05")
        assert_in_module(rip_rel(code, cva, o_mcond + 0x08, 3, 7), "vt_check_marital_state")
        assert code[o_mcond + 0x58 : o_mcond + 0x5B] == bytes.fromhex("48 8D 05")
        assert_in_module(rip_rel(code, cva, o_mcond + 0x58, 3, 7), "vt_has_living_together")

    def test_native_banter_dialog_aobs_resolve_uniquely():
        o_find = find_unique(
            code, cva,
            "48 89 5C 24 08 48 89 54 24 10 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 E1 48 81 EC F0 00 00 00 41 0F B7 D9 4D 8B F8 48 8B F2 4C 8B E9"
        )
        assert_in_code(cva + o_find, "fn_find_ai_dialog_entries")
        assert code[o_find + 0x33 : o_find + 0x36] == bytes.fromhex("48 8B 0D")
        assert_writable(rip_rel(code, cva, o_find + 0x33, 3, 7), "g_ai_dialog_type_mgr")

        o_play = find_unique(
            code, cva,
            "48 8B C4 48 89 58 08 48 89 70 10 48 89 78 18 55 41 54 41 55 41 56 41 57 48 8D 68 B9 48 81 EC B0 00 00 00 C5 F8 29 70 C8 C5 F8 29 78 B8 4D 8B E1"
        )
        assert_in_code(cva + o_play, "fn_play_ai_dialog")
        assert code[o_play + 0x124 : o_play + 0x127] == bytes.fromhex("48 8B 05")
        assert_writable(rip_rel(code, cva, o_play + 0x124, 3, 7), "g_world_mgr")

    def test_combat_equip_and_ride_together_aobs_resolve_uniquely():
        o_item = find_unique(
            code, cva,
            "66 89 43 08 B0 01 48 83 C4 20 5B C3 32 C0 48 83 C4 20 5B C3 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 40 53 48 83 EC 20 49 8B 40 70 4C 8B D1 4D 8B C2 48 8B DA 48 8B 08 48 8B 01 FF 90 A0 02 00 00"
        )
        assert o_item >= 0x84
        assert code[o_item - 0x84 : o_item - 0x81] == bytes.fromhex("48 8B 0D")
        assert_writable(rip_rel(code, cva, o_item - 0x84, 3, 7), "g_item_info_mgr")

        o_clear = find_unique(
            code, cva,
            "48 8B 43 68 48 8B 88 90 00 00 00 48 8B 01 FF 90 40 01 00 00 48 8B 4B 68 B2 22 48 8B 89 90 00 00 00 E8 ?? ?? ?? ?? 48 8B 4B 68 B2 22 48 8B 89 90 00 00 00 E8 ?? ?? ?? ??"
        )
        assert code[o_clear + 0x21] == 0xE8
        assert code[o_clear + 0x33] == 0xE8
        assert_in_code(rip_rel(code, cva, o_clear + 0x21, 1, 5), "fn_clear_aggro_a")
        assert_in_code(rip_rel(code, cva, o_clear + 0x33, 1, 5), "fn_clear_aggro_b")

        o_copy = find_unique(
            code, cva,
            "48 8B 07 48 8B 48 08 48 8B 49 68 41 B0 0E 48 8B 54 24 28 48 8B 89 90 00 00 00 E8 ?? ?? ?? ??"
        )
        assert code[o_copy + 0x1A] == 0xE8
        rva_copy = rip_rel(code, cva, o_copy + 0x1A, 1, 5)
        assert_in_code(rva_copy, "fn_copy_aggro")
        off_copy_fn = rva_copy - cva
        for rel_off, lbl in ((0xCE, "fn_collect_aggro_list"), (0x30A, "fn_pa_pre_free"), (0x324, "fn_pa_free_a"), (0x32B, "fn_pa_free_b")):
            assert code[off_copy_fn + rel_off] == 0xE8, f"Expected E8 call at fn_copy_aggro+0x{rel_off:X} ({lbl})"
            assert_in_code(rip_rel(code, cva, off_copy_fn + rel_off, 1, 5), lbl)

        o_clear_det = find_unique(
            code, cva,
            "48 89 5C 24 18 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 C0 48 81 EC 40 01 00 00 "
            "44 0F B6 FA 48 8B F1 48 8B 41 08 48 8D 50 08 33 FF 48 85 C0 48 0F 44 D7 41 B0 01 48 8B 12 "
            "48 8D 4C 24 20 E8 ?? ?? ?? ?? 90 8B 5E 18 44 0F B6 6E 6B"
        )
        assert_in_code(cva + o_clear_det, "fn_clear_detect_target")

        o_dr_mgr = find_unique(
            code, cva,
            "0F B6 C0 41 0F A3 C7 0F 82 ?? ?? ?? ?? 0F B7 9D 20 01 00 00 8B D3 "
            "48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 3D"
        )
        assert code[o_dr_mgr + 0x16 : o_dr_mgr + 0x19] == bytes.fromhex("48 8B 0D")
        assert code[o_dr_mgr + 0x1D] == 0xE8
        assert_writable(rip_rel(code, cva, o_dr_mgr + 0x16, 3, 7), "g_detect_reaction_info_mgr")
        assert_in_code(rip_rel(code, cva, o_dr_mgr + 0x1D, 1, 5), "fn_get_detect_reaction_info")

        o_ride = find_unique(
            code, cva,
            "41 0F B7 14 24 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 85 C0 48 0F 45 C8 8B A9 98 00 00 00 8B F3 85 ED 74 46"
        )
        assert code[o_ride + 0x05 : o_ride + 0x08] == bytes.fromhex("48 8B 0D")
        assert code[o_ride + 0x4E] == 0xE8
        assert code[o_ride + 0x60] == 0xE8
        assert_writable(rip_rel(code, cva, o_ride + 0x05, 3, 7), "g_vehicle_info_mgr")
        assert_in_code(rip_rel(code, cva, o_ride + 0x4E, 1, 5), "fn_ride_on_init")
        assert_in_code(rip_rel(code, cva, o_ride + 0x60, 1, 5), "fn_ride_on_execute")

        o_off = find_unique(
            code, cva,
            "40 32 F6 8B 0B 0F 1F 40 00 44 0F B6 FE 43 8B 44 BE 48 3B C1 74 74 40 FE C6 40 80 FE 10 7C EA"
        )
        assert o_off >= 0x97
        assert code[o_off - 0x97 : o_off - 0x92] == bytes.fromhex("44 89 4C 24 20")
        assert_in_code(cva + o_off - 0x97, "fn_vehicle_ride_off")

        o_rstat = find_unique(
            code, cva,
            "48 8B CB E8 ?? ?? ?? ?? 0F B7 5D 57 8B D3 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ??"
        )
        assert code[o_rstat + 0x03] == 0xE8
        assert code[o_rstat + 0x0E : o_rstat + 0x11] == bytes.fromhex("48 8B 0D")
        assert code[o_rstat + 0x15] == 0xE8
        assert_in_code(rip_rel(code, cva, o_rstat + 0x03, 1, 5), "fn_get_actor_ride_stat_idx")
        assert_writable(rip_rel(code, cva, o_rstat + 0x0E, 3, 7), "g_ride_stat_info_mgr")
        assert_in_code(rip_rel(code, cva, o_rstat + 0x15, 1, 5), "fn_get_ride_stat_info")

        o_pfollow = find_unique(
            code, cva,
            "48 8D 15 ?? ?? ?? ?? 48 8D 4D 00 E8 ?? ?? ?? ?? 48 8B D0 48 8D 8D D0 00 00 00 E8 ?? ?? ?? ??"
        )
        assert code[o_pfollow : o_pfollow + 3] == bytes.fromhex("48 8D 15")
        assert code[o_pfollow + 0x0B] == 0xE8
        assert code[o_pfollow + 0x1A] == 0xE8
        assert code[o_pfollow + 0x48] == 0xE8
        assert_in_module(rip_rel(code, cva, o_pfollow, 3, 7), "g_ai_event_on_party_join_follow")
        assert_in_code(rip_rel(code, cva, o_pfollow + 0x0B, 1, 5), "fn_make_ai_event_key")
        assert_in_code(rip_rel(code, cva, o_pfollow + 0x1A, 1, 5), "fn_init_ai_event_payload")
        assert_in_code(rip_rel(code, cva, o_pfollow + 0x48, 1, 5), "fn_send_actor_ai_event")

        fear_pats = [
            "8B 95 9C 0C 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 74 11 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 7C 11 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 84 11 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 A4 11 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 94 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 9C 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 64 13 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 6C 13 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 74 13 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 84 13 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 2C 14 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 34 14 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 FC 14 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 04 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 0C 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 1C 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 C4 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 CC 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 74 17 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 EC 17 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 24 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 44 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 4C 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 2C 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 34 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 74 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 04 14 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 9C 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 5C 10 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 D4 17 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
            "8B 95 4C 11 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D",
        ]
        for idx_fp, fp in enumerate(fear_pats):
            o_fp = find_unique(code, cva, fp)
            assert code[o_fp + 6 : o_fp + 9] == bytes.fromhex("48 8D 0D")
            assert_writable(rip_rel(code, cva, o_fp + 6, 3, 7), f"g_fear_ai_event_descs[{idx_fp}]")

        o_ac_wout = find_unique(code, cva, "8B 95 D0 08 00 00 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 4C 8D 25")
        assert code[o_ac_wout + 6 : o_ac_wout + 9] == bytes.fromhex("48 8D 0D")
        assert_writable(rip_rel(code, cva, o_ac_wout + 6, 3, 7), "g_ac_ev_weapon_out")

        o_ac_shake = find_unique(code, cva, "8B 95 08 09 00 00 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 4C 8D 25")
        assert code[o_ac_shake + 6 : o_ac_shake + 9] == bytes.fromhex("48 8D 0D")
        assert_writable(rip_rel(code, cva, o_ac_shake + 6, 3, 7), "g_ac_ev_attack_shake_nearby")

    def test_spouse_wardrobe_part_prefab_aobs_resolve_uniquely():
        o_app = find_unique(
            code, cva,
            "40 56 41 56 48 83 EC 28 48 8B 05 ?? ?? ?? ?? 48 8B F2 4C 8B F1 4C 8B 00 48 8B 06 49 8B 90 68 00 04 00"
        )
        assert code[o_app + 0x08 : o_app + 0x0B] == bytes.fromhex("48 8B 05")
        assert_writable(rip_rel(code, cva, o_app + 0x08, 3, 7), "g_appearance_mgr")

        o_chg = find_unique(
            code, cva,
            "48 89 5C 24 10 44 88 4C 24 20 4C 89 44 24 18 48 89 4C 24 08 55 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 90 E2 FF FF B8 70 1E 00 00 E8 ?? ?? ?? ?? 48 2B E0 4D 8B E8 4C"
        )
        assert_in_code(cva + o_chg, "fn_change_part_prefabs")

        o_opt = find_unique(
            code, cva,
            "48 C1 E6 04 48 03 F7 48 3B FE 0F 84 ?? ?? ?? ?? 4C 8D 05 ?? ?? ?? ?? 48 8D 1D ?? ?? ?? ?? 66 90 48 8B 4F 08 48 8B 41 40"
        )
        assert code[o_opt + 0x17 : o_opt + 0x1A] == bytes.fromhex("48 8D 1D")
        assert_in_module(rip_rel(code, cva, o_opt + 0x17, 3, 7), "g_empty_part_opt_sentinel")

        o_icon = find_unique(
            code, cva,
            "80 78 08 00 75 ?? 0F B7 48 70 EB ?? 41 8B CC 0F B7 D1 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 0D"
        )
        assert code[o_icon + 0x12 : o_icon + 0x15] == bytes.fromhex("48 8B 0D")
        assert_writable(rip_rel(code, cva, o_icon + 0x12, 3, 7), "g_icon_info_mgr")

        o_ipart = find_unique(
            code, cva,
            "41 8B 1F 8B D3 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 85 C0 48 0F 45 C8 48 8B 41 10 44 38 70 19 0F 85"
        )
        assert code[o_ipart + 0x05 : o_ipart + 0x08] == bytes.fromhex("48 8B 0D")
        assert_writable(rip_rel(code, cva, o_ipart + 0x05, 3, 7), "g_item_part_mgr")

    def test_native_store_ui_opener_and_loading_state_aobs_resolve_uniquely():
        o_notify = find_unique(
            code, cva,
            "4C 8B DC 49 89 5B 18 49 89 73 20 89 54 24 10 57 41 56 41 57 48 81 EC 90 00 00 00 4D 8B F1 4D 8B"
        )
        assert_in_code(cva + o_notify, "fn_ui_open_event_notify")

        o_ui = find_unique(
            code, cva,
            "48 8B 05 ?? ?? ?? ?? 4C 8B B8 B0 00 00 00 4C 89 7D 40 49 8B BF 48 0A 00 00"
        )
        assert code[o_ui : o_ui + 3] == bytes.fromhex("48 8B 05")
        assert_writable(rip_rel(code, cva, o_ui, 3, 7), "g_ui_mgr")
        assert code[o_ui + 0x27 : o_ui + 0x2A] == bytes.fromhex("48 8D 15")
        assert_in_code(rip_rel(code, cva, o_ui + 0x27, 3, 7), "fn_store_open_thunk")

        o_buy = find_unique(
            code, cva,
            "48 89 5C 24 08 57 48 83 EC 50 48 8B D9 C7 44 24 20 00 00 00 00 83 7A 08 00 0F 84 ?? ?? ?? ?? 4C 8B 02 49 8B 40 08 48 8B 50 68 48 8B 42 20 0F B7 48 30 66 89 8B F4 02 00 00"
        )
        assert_in_code(cva + o_buy, "fn_npc_buy_store_on_open")

        o_sell = find_unique(
            code, cva,
            "48 89 5C 24 08 48 89 74 24 18 57 48 83 EC 50 48 8B D9 C7 44 24 20 00 00 00 00 83 7A 08 00 0F 84"
        )
        assert_in_code(cva + o_sell, "fn_npc_sell_store_on_open")

        o_store_exec = find_unique(
            code, cva,
            "48 89 5C 24 18 55 56 57 41 56 41 57 48 8D AC 24 60 FE FF FF"
        )
        assert_in_code(cva + o_store_exec, "fn_npc_store_buy_sell_exec")

        o_store_val = find_unique(
            code, cva,
            "48 89 5C 24 10 4C 89 4C 24 20 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 D9 48 81 EC A0 00 00 00 49 8B D9"
        )
        assert_in_code(cva + o_store_val, "fn_store_validate")
        assert code[o_store_val + 0x46 : o_store_val + 0x48] == bytes.fromhex("8B 05")
        assert code[o_store_val + 0x186 : o_store_val + 0x188] == bytes.fromhex("8B 05")
        assert_writable(rip_rel(code, cva, o_store_val + 0x46, 2, 6), "g_store_err_field")
        assert_writable(rip_rel(code, cva, o_store_val + 0x186, 2, 6), "g_store_err_stage")

        o_stage_ti = find_unique(
            code, cva,
            "48 8B 89 80 00 00 00 48 85 C9 74 4A 48 8B 01 FF 50 08 48 8B D8 E8 ?? ?? ?? ??"
        )
        assert code[o_stage_ti + 0x15] == 0xE8
        assert_in_code(rip_rel(code, cva, o_stage_ti + 0x15, 1, 5), "fn_get_stage_type_info")

        o_sock = find_unique(
            code, cva,
            "48 89 5C 24 08 57 48 83 EC 50 48 8B F9 C7 44 24 20 00 00 00 00 83 7A 08 00 0F 84 ?? ?? ?? ?? 48 8B 1A 48 8B 43 08 48 8B 50 68 48 8B 42 20 0F B7 50 30 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 43 08 8B 58 60 48 8B 40 68 48 8B 48 20 0F B7 41 30 66 89 87 18 04 00 00"
        )
        assert_in_code(cva + o_sock, "fn_item_socket_on_open")

        o_mode = find_unique(
            code, cva,
            "48 8B 85 87 00 00 00 0F B6 10 80 FA 12 73 13 41 B0 01 48 8B 0D ?? ?? ?? ?? 48 8B 49 20 E8 ?? ?? ?? ??"
        )
        assert code[o_mode + 0x12 : o_mode + 0x15] == bytes.fromhex("48 8B 0D")
        assert code[o_mode + 0x1D] == 0xE8
        assert_writable(rip_rel(code, cva, o_mode + 0x12, 3, 7), "g_ui_mode_holder")
        assert_in_code(rip_rel(code, cva, o_mode + 0x1D, 1, 5), "fn_set_ui_mode")

        o_open_item = find_unique(
            code, cva,
            "48 89 5C 24 10 48 89 6C 24 20 56 57 41 54 41 56 41 57 48 83 EC 30 48 8D 71 10 48 8B 06 4C 8B 00 4D 85 C0 0F 84 ?? ?? ?? ?? 41 80 38 00 0F 84 ?? ?? ?? ?? 80 79 09 00 0F 84 ?? ?? ?? ?? 48 8B BA 60 0A 00 00"
        )
        assert_in_code(cva + o_open_item, "fn_open_ui_from_item")

        o_act_view = find_unique(
            code, cva,
            "4C 8B DC 66 45 89 4B 20 45 88 43 18 53 55 56 57 41 54 41 56 41 57 48 83 EC 50 41 0F B7 F9 45 0F B6 F8 48 8B EA 48 8B F1 80 79 1A 00 74 27 48 8D 51 40"
        )
        assert_in_code(cva + o_act_view, "fn_activate_ui_view_notify")

        o_is_open = find_unique(
            code, cva,
            "48 89 5C 24 08 57 48 81 EC 90 00 00 00 48 8B FA 48 8B D9 48 85 D2 0F 84"
        )
        assert_in_code(cva + o_is_open, "fn_is_ui_view_open")

        o_reg_wh = find_unique(
            code, cva,
            "0F B7 95 F0 01 00 00 48 8D 4C 24 60 E8 ?? ?? ?? ?? B8 FF FF 00 00 0F B7 5C 24 60 66 3B C3"
        )
        assert code[o_reg_wh + 0x0C] == 0xE8
        assert_in_code(rip_rel(code, cva, o_reg_wh + 0x0C, 1, 5), "fn_region_to_warehouse_key")

        o_ls = find_unique(
            code, cva,
            "48 8B 05 ?? ?? ?? ?? 48 8B 48 10 80 B9 ?? ?? ?? ?? ?? 73 04 B0 01 EB 42 48 8B 47 08"
        )
        st_off = struct.unpack_from("<I", code, o_ls + 13)[0]
        term = code[o_ls + 17]
        assert 0x190 <= st_off <= 0x1000, f"Unexpected loading_state_offset: 0x{st_off:X}"
        assert 2 <= term <= 128, f"Unexpected loading_terminal_state: {term}"

    def test_real_lip_kiss_pose_modifier_aobs_resolve_uniquely():
        o_find_bone = find_unique(
            code, cva,
            "44 8B 89 90 00 00 00 41 B8 00 00 00 00 41 83 E9 01 4C 8B 91 88 00 00 00 78 3A"
        )
        assert_in_code(cva + o_find_bone, "fn_find_bone_by_hash")

        o_get_ptr = find_unique(
            code, cva,
            "48 89 5C 24 08 48 89 7C 24 10 4D 8B 59 68 49 0F BE C0 0F B7 D9 49 8D 3C C3 4C 8D 14 1B 45 84 C0"
        )
        assert_in_code(cva + o_get_ptr, "fn_get_bone_ptr")

        o_get_xf = find_unique(
            code, cva,
            "48 8B C4 48 89 58 08 48 89 70 10 48 89 78 18 4C 89 60 20 55 41 56 41 57 48 81 EC A0 00 00 00 C5 F8 29 70 D8 C5 F8 29 78 C8 48 8D 68 88 48 83 E5 E0 49 8B 40 68 4D 8B F1"
        )
        assert_in_code(cva + o_get_xf, "fn_get_bone_transform")

        o_set_xf = find_unique(
            code, cva,
            "48 89 5C 24 08 48 89 7C 24 10 4C 8B 5C 24 28 49 8B D8 44 0F B7 D1 4D 03 D2 49 0F BE F9 45 84 C9 74 20 49 8B 83 88 00 00 00 49 8B 4B 70 46 0F B7 04 10 49 8B 43 78 42 0F B7 04 40 66 41 39 04 0A 75 28 49 8B 84 FB 80 00 00 00 C5 FC 10 02 C5 FC 10 4A 20"
        )
        assert_in_code(cva + o_set_xf, "fn_set_bone_transform")

        o_la = find_unique(
            code, cva,
            "57 48 83 EC 20 48 8B D9 48 8D 05 ?? ?? ?? ?? 48 89 01 48 81 C1 08 01 00 00 4C 8D 0D ?? ?? ?? ??"
        )
        assert code[o_la + 8 : o_la + 11] == bytes.fromhex("48 8D 05")
        assert_in_module(rip_rel(code, cva, o_la + 8, 3, 7), "vt_pose_modifier_lookat")

        o_eb = find_unique(
            code, cva,
            "C6 41 48 03 48 8D 05 ?? ?? ?? ?? 48 89 01 66 89 69 50 C6 41 52 FF E8 ?? ?? ?? ??"
        )
        assert code[o_eb + 4 : o_eb + 7] == bytes.fromhex("48 8D 05")
        assert_in_module(rip_rel(code, cva, o_eb + 4, 3, 7), "vt_pose_modifier_eyeblink")

        o_pm = find_unique(
            code, cva,
            "C5 78 28 CA 4C 8B F1 48 8B B9 ?? ?? 00 00 48 85 FF 0F 84 ?? ?? 00 00 48 8D 9F 68 01 00 00"
        )
        pm_off = struct.unpack_from("<I", code, o_pm + 10)[0]
        assert 0x100 <= pm_off <= 0x1000, f"Unexpected scene_pose_mod_mgr_offset: 0x{pm_off:X}"

    def test_companion_mind_hp_weather_and_time_aobs_resolve_uniquely():
        o_hp_setup = find_unique(
            code, cva,
            "48 8B 82 28 08 00 00 48 8B 50 68 48 8B 42 20 4C 8B 70 18 41 BF FB 01 00 00 65 48 8B 04 25 58 00 00 00 48 8B 30 "
            "48 8B 3D ?? ?? ?? ?? 45 33 E4 45 38 24 37 49 0F 45 FC E8 ?? ?? ?? ?? 48 03 F8 "
            "48 8B 05 ?? ?? ?? ?? 45 38 24 37 48 0F 45 05 ?? ?? ?? ?? 48 8B 00 48 8B 48 08 48 8B 59 10 0F B7 9B 80 00 00 00"
        )
        assert_in_module(rip_rel(code, cva, o_hp_setup + 0x25, 3, 7), "g_time_offset")
        assert_in_code(rip_rel(code, cva, o_hp_setup + 0x37, 1, 5), "fn_get_tick_time")
        assert_in_module(rip_rel(code, cva, o_hp_setup + 0x3F, 3, 7), "g_stat_config")
        assert_in_module(rip_rel(code, cva, o_hp_setup + 0x4A, 4, 8), "g_stat_config_alt")

        o_hp_calls = find_unique(
            code, cva,
            "4C 8B CF 44 0F B7 C3 48 8D 54 24 68 49 8B CE E8 ?? ?? ?? ?? 90 48 8B 4C 24 60 48 8B 01 B2 01 FF 50 20 "
            "48 8B 05 ?? ?? ?? ?? 45 38 24 37 48 0F 45 05 ?? ?? ?? ?? 48 8B 00 48 8B 48 08 48 8B 59 10 0F B7 9B 80 00 00 00 "
            "49 8B 06 4C 8B 40 08 49 8D 50 08 4D 85 C0 49 0F 44 D4 48 8B 12 48 8D 4C 24 60 E8 ?? ?? ?? ?? 90 "
            "44 0F B7 C3 48 8D 54 24 78 49 8B CE E8 ?? ?? ?? ??"
        )
        assert_in_code(rip_rel(code, cva, o_hp_calls + 0x0F, 1, 5), "fn_get_current_stat")
        assert_in_code(rip_rel(code, cva, o_hp_calls + 0x73, 1, 5), "fn_get_max_stat")

        o_weather = find_unique(
            code, cva,
            "48 8B 9A 28 08 00 00 48 8D 54 24 28 48 8B CB E8 ?? ?? ?? ?? 90 80 7C 24 38 00 75 04 B3 02 EB 31 "
            "C7 84 24 88 00 00 00 00 00 00 00 4C 8D 44 24 78 48 8D 94 24 88 00 00 00 48 8B CB E8 ?? ?? ?? ?? "
            "0F B6 4F 18 8B 84 24 88 00 00 00 0F A3 C8 0F 93 C3"
        )
        assert_in_code(rip_rel(code, cva, o_weather + 0x3B, 1, 5), "fn_get_actor_weather")

        o_time = find_unique(
            code, cva,
            "48 8B 41 68 48 8B FA 48 8D 54 24 20 48 8B 98 40 01 00 00 48 8B 05 ?? ?? ?? ?? 48 8B 88 C8 00 00 00 48 8B 09 E8 ?? ?? ?? ??"
        )
        assert_in_module(rip_rel(code, cva, o_time + 19, 3, 7), "g_client_time_holder")
        assert_in_code(rip_rel(code, cva, o_time + 36, 1, 5), "fn_get_ingame_time")

    def test_cutscene_and_quest_dialog_detection_aobs_resolve_uniquely():
        o_uimode = find_unique(
            code, cva,
            "80 79 30 04 0F 85 ?? ?? ?? ?? 40 80 FE 05 0F 85 ?? ?? ?? ?? 41 BF 0E 02 00 00 44 38 71 37"
        )
        assert code[o_uimode + 2] == 0x30, f"Unexpected GameState current offset: 0x{code[o_uimode + 2]:X}"

    def test_spousejobs_source_contains_zero_code_patching_apis():
        forbidden = (
            "VirtualProtect",
            "VirtualProtectEx",
            "NtProtectVirtualMemory",
            "WriteProcessMemory",
            "MH_CreateHook",
            "DetourAttach",
        )
        src_dir = os.path.join(repo_root, "src", "spousejobs")
        for root, _, files in os.walk(src_dir):
            for fn in files:
                if fn.endswith((".cpp", ".h")):
                    with open(os.path.join(root, fn), "r", encoding="utf-8", errors="ignore") as sf:
                        txt = sf.read()
                    for tok in forbidden:
                        assert tok not in txt, f"Forbidden API '{tok}' found in {fn}"

    def test_fear_ai_event_descriptor_aobs_resolve_uniquely():
        fear_pats = [
            ("ai_ev_enter_danger_area",          "8B 95 A4 0C 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_runaway",           "8B 95 7C 11 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_warning_fear",      "8B 95 84 11 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_fear",              "8B 95 8C 11 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_approach_fear",     "8B 95 AC 11 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_fear_indirect",     "8B 95 9C 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_warn_fear_indirect","8B 95 A4 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_warning_runaway",            "8B 95 6C 13 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_warning_warning_fear",       "8B 95 74 13 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_warning_fear",               "8B 95 7C 13 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_warning_approach_fear",      "8B 95 8C 13 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_warning_fear_indirect",      "8B 95 34 14 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_warning_warn_fear_indirect", "8B 95 3C 14 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detect_done_runaway",        "8B 95 04 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detect_done_warning_fear",   "8B 95 0C 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detect_done_fear",           "8B 95 14 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detect_done_approach_fear",  "8B 95 24 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detect_done_fear_indirect",  "8B 95 CC 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detect_done_warn_fear_ind",  "8B 95 D4 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_battle_alarm_start",         "8B 95 7C 17 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_warning_area",               "8B 95 EC 17 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_warning",           "8B 95 24 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_attack",            "8B 95 44 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_attack_reaction",   "8B 95 4C 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_projectile_react",  "8B 95 2C 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_projectile_strong", "8B 95 34 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_help_witness",      "8B 95 74 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_warning_warning",            "8B 95 04 14 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detect_done_warning",        "8B 95 9C 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_impact_around",              "8B 95 5C 10 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_evade_trigger",              "8B 95 D4 17 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_battle",            "8B 95 4C 11 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_must_battle",       "8B 95 44 11 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detect_done_battle",         "8B 95 DC 14 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detect_done_must_battle",    "8B 95 D4 14 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_warning_battle",             "8B 95 44 13 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_warning_must_battle",        "8B 95 3C 13 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_warning",                    "8B 95 84 0D 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_battle_damage",              "8B 95 EC 0A 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_battle_hit",                 "8B 95 F4 0A 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_battle_first_aggro",         "8B 95 5C 0B 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_relay_battle_start",         "8B 95 C4 18 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_search_deadbody",   "8B 95 BC 11 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_warning_search_deadbody",    "8B 95 9C 13 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detect_done_search_deadbody","8B 95 34 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_help_ally",         "8B 95 94 11 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_warning_help_ally",          "8B 95 84 13 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detect_done_help_ally",      "8B 95 1C 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_battle_knockout",            "8B 95 2C 0B 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_assassination",     "8B 95 3C 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_criminal",          "8B 95 5C 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_criminal_once",     "8B 95 64 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_buff",              "8B 95 8C 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detected_buff_strong",       "8B 95 94 12 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_warning_buff",               "8B 95 24 14 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_warning_buff_strong",        "8B 95 2C 14 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detect_done_buff",           "8B 95 BC 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detect_done_buff_strong",    "8B 95 C4 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_detect_done_attention",      "8B 95 F4 15 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_focus_char_start",           "8B 95 4C 0B 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_platform_shaken",            "8B 95 34 11 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_evade_stable_posture",       "8B 95 74 10 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_evade_blocked_area",         "8B 95 E4 17 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
            ("ai_ev_reaction_try_evade_path",    "8B 95 34 08 00 00 48 8D 0D ?? ?? ?? ?? 41 B0 01 E8 ?? ?? ?? ?? 4C 8D"),
        ]
        seen = set()
        for label, pat in fear_pats:
            o = find_unique(code, cva, pat)
            assert code[o + 6 : o + 9] == bytes.fromhex("48 8D 0D")
            desc = rip_rel(code, cva, o + 6, 3, 7)
            assert_writable(desc, label)
            assert desc not in seen, f"Duplicate descriptor 0x{desc:X} for {label}"
            seen.add(desc)

    def test_witch_client_vfx_aobs_resolve_uniquely():
        o_vfx1 = find_unique(
            code, cva,
            "48 8D 8D B0 01 00 00 E8 ?? ?? ?? ?? 90 41 0F B7 17 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? "
            "4C 8B 0D ?? ?? ?? ?? 48 85 C0 4C 0F 45 C8 4C 8B C7 48 8D 8D B0 01 00 00 E8 ?? ?? ?? ?? "
            "48 8D 44 24 48 48 89 44 24 20 4C 8D 0D ?? ?? ?? ?? 4C 8D 44 24 58 48 8D 54 24 48 "
            "48 8D 8D B0 01 00 00 E8 ?? ?? ?? ??"
        )
        assert code[o_vfx1 + 0x07] == 0xE8
        assert code[o_vfx1 + 0x11 : o_vfx1 + 0x14] == bytes.fromhex("48 8B 0D")
        assert code[o_vfx1 + 0x18] == 0xE8
        assert code[o_vfx1 + 0x35] == 0xE8
        assert code[o_vfx1 + 0x5C] == 0xE8
        assert_in_code(rip_rel(code, cva, o_vfx1 + 0x07, 1, 5), "fn_effect_desc_ctor")
        assert_writable(rip_rel(code, cva, o_vfx1 + 0x11, 3, 7), "g_effect_info_mgr")
        assert_in_code(rip_rel(code, cva, o_vfx1 + 0x18, 1, 5), "fn_get_effect_info_by_idx")
        rva_init = rip_rel(code, cva, o_vfx1 + 0x35, 1, 5)
        assert_in_code(rva_init, "fn_effect_desc_init_from_info")
        assert_in_code(rip_rel(code, cva, o_vfx1 + 0x5C, 1, 5), "fn_effect_desc_set_transform")
        # Verify native ApplyEffectModifyParam (0xC6EDC0) and empty emitter string inside EffectDescInitFromInfo.
        off_init = rva_init - cva
        mod_hits = []
        for off in range(off_init + 0x330, off_init + 0x3A0 - 0x17 + 1):
            if (
                code[off : off + 3] == bytes.fromhex("4C 8D 05")
                and code[off + 7 : off + 0x13] == bytes.fromhex("48 8D 53 04 48 8D 8F 88 00 00 00 E8")
            ):
                mod_hits.append(off)
        assert len(mod_hits) == 1, f"Expected 1 ApplyEffectModifyParam call in EffectDescInitFromInfo, found {len(mod_hits)}"
        assert_in_module(rip_rel(code, cva, mod_hits[0], 3, 7), "g_effect_empty_emitter_name")
        assert_in_code(rip_rel(code, cva, mod_hits[0] + 0x12, 1, 5), "fn_apply_effect_modify_param")

        o_vfx2 = find_unique(
            code, cva,
            "E8 ?? ?? ?? ?? C6 85 10 02 00 00 00 8B 03 89 45 10 33 DB 89 5D 14 "
            "48 8B 44 24 50 48 8B 08 48 8D 55 10 48 8B 49 60 E8 ?? ?? ?? ??"
        )
        assert code[o_vfx2 + 0x26] == 0xE8
        assert_in_code(rip_rel(code, cva, o_vfx2 + 0x26, 1, 5), "fn_client_add_effect_entry")

        o_vfx3 = find_unique(
            code, cva,
            "48 8D 4D 28 E8 ?? ?? ?? ?? EB 46 49 8D 42 08 48 85 C0 0F 84 0D FF FF FF "
            "BA FF FF 00 00 0F B7 CA 66 3B 10 66 0F 45 08 E9 ?? ?? ?? ?? "
            "48 8B 44 24 50 48 8B 00 48 8B 48 60 48 85 C9 74 12 "
            "48 8D 53 0C 48 03 D6 41 B1 01 45 33 C0 E8 ?? ?? ?? ??"
        )
        assert code[o_vfx3 + 0x04] == 0xE8
        assert code[o_vfx3 + 0x4A] == 0xE8
        assert_in_code(rip_rel(code, cva, o_vfx3 + 0x04, 1, 5), "fn_effect_desc_dtor")
        assert_in_code(rip_rel(code, cva, o_vfx3 + 0x4A, 1, 5), "fn_client_remove_effect")

        o_vfx4 = find_unique(
            code, cva,
            "49 8B 46 68 4C 8B 60 60 41 8B 54 24 58 41 39 54 24 5C 77 0A 49 8D 4C 24 50 E8 ?? ?? ?? ?? "
            "41 8B 44 24 58 48 69 C8 E8 01 00 00 49 03 4C 24 50 48 8D 95 F0 05 00 00 E8 ?? ?? ?? ?? "
            "41 FF 44 24 58 49 8B 4C 24 08 48 8B 01 41 B0 01 B2 05 FF 90 B0 01 00 00"
        )
        assert code[o_vfx4 + 0x19] == 0xE8
        assert code[o_vfx4 + 0x36] == 0xE8
        assert_in_code(rip_rel(code, cva, o_vfx4 + 0x19, 1, 5), "fn_effect_vec_grow_50")
        assert_in_code(rip_rel(code, cva, o_vfx4 + 0x36, 1, 5), "fn_effect_desc_move_ctor")

        o_tci = find_unique(
            code, cva,
            "41 B9 FF FF 02 00 41 B8 01 00 00 00 48 8D 15 ?? ?? ?? ?? 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? "
            "90 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? "
            "C7 85 20 01 00 00 F1 87 05 FF C7 44 24 60 00 14 FF FF"
        )
        assert code[o_tci + 0x1A] == 0xE8
        assert_in_code(rip_rel(code, cva, o_tci + 0x1A, 1, 5), "fn_intern_indexed_string")

        o_vtc = find_unique(
            code, cva,
            "44 89 45 A0 48 8D 15 ?? ?? ?? ?? 48 89 54 24 78 89 5D A8 89 45 AC "
            "48 8D 1D ?? ?? ?? ?? 48 89 5D B0"
        )
        assert code[o_vtc + 0x04 : o_vtc + 0x07] == bytes.fromhex("48 8D 15")
        assert_in_module(rip_rel(code, cva, o_vtc + 0x04, 3, 7), "vt_material_param_color")

        o_vtf = find_unique(
            code, cva,
            "4C 89 7D 08 44 89 7D 10 4C 8D 35 ?? ?? ?? ?? 4C 89 75 E8 "
            "C5 FA 11 75 18 C5 7A 11 45 1C"
        )
        assert code[o_vtf + 0x08 : o_vtf + 0x0B] == bytes.fromhex("4C 8D 35")
        assert_in_module(rip_rel(code, cva, o_vtf + 0x08, 3, 7), "vt_material_param_float")

    def test_witch_native_anim_aobs_resolve_uniquely():
        o_na1 = find_unique(
            code, cva,
            "48 8B 05 ?? ?? ?? ?? 48 8B 48 18 48 8B 99 18 10 00 00 48 8D 55 30 48 8D 4D 48 "
            "E8 ?? ?? ?? ?? 90 C6 44 24 28 01 44 88 7C 24 20 45 0F B6 CC 4C 8D 45 48 "
            "48 8D 55 E0 48 8B CB E8 ?? ?? ?? ?? 90 48 8D 45 48 48 89 45 E8 48 8D 4D 48 "
            "E8 ?? ?? ?? ?? 45 0F B6 7E 38 48 8B 5D E0 48 85 DB 74 12 41 80 FF 02 7D 0C "
            "41 0F B6 D7 48 8B CB E8 ?? ?? ?? ?? "
            "49 8B 4E 30 48 85 C9 74 0F 41 0F B6 56 38 80 FA 02 7D 05 E8 ?? ?? ?? ??"
        )
        assert code[o_na1 + 0x00 : o_na1 + 0x03] == bytes.fromhex("48 8B 05")
        assert code[o_na1 + 0x1A] == 0xE8
        assert code[o_na1 + 0x39] == 0xE8
        assert code[o_na1 + 0x4B] == 0xE8
        assert code[o_na1 + 0x6B] == 0xE8
        assert code[o_na1 + 0x83] == 0xE8
        assert_writable(rip_rel(code, cva, o_na1 + 0x00, 3, 7), "g_resource_root")
        assert_in_code(rip_rel(code, cva, o_na1 + 0x1A, 1, 5), "fn_make_pa_path")
        assert_in_code(rip_rel(code, cva, o_na1 + 0x39, 1, 5), "fn_anim_mgr_load")
        assert_in_code(rip_rel(code, cva, o_na1 + 0x4B, 1, 5), "fn_pa_path_dtor")
        assert_in_code(rip_rel(code, cva, o_na1 + 0x6B, 1, 5), "fn_anim_res_add_load_ref")
        assert_in_code(rip_rel(code, cva, o_na1 + 0x83, 1, 5), "fn_anim_res_remove_load_ref")

        o_na3 = find_unique(
            code, cva,
            "48 8D 4C 24 70 E8 ?? ?? ?? ?? 90 C6 44 24 70 00 48 8B 87 10 02 00 00 48 85 C0 74 06 "
            "80 78 15 01 75 39 48 8B 8F A8 00 00 00 48 8B 41 18 48 89 44 24 30 48 8B 41 20 48 89 44 24 38 "
            "0F B6 41 28 48 8B 4C C4 30 48 8B 41 68 48 85 C0 74 23 80 78 15 01 74 1D 48 8B CF E8 ?? ?? ?? ?? "
            "41 B0 01 48 8D 54 24 70 48 8B 8F 10 02 00 00 E8 ?? ?? ?? ?? 90 48 8D 45 F8 48 89 85 E0 00 00 00 "
            "48 8D 4D F8 E8 ?? ?? ?? ??"
        )
        assert code[o_na3 + 0x05] == 0xE8
        assert code[o_na3 + 0x56] == 0xE8
        assert code[o_na3 + 0x6A] == 0xE8
        assert code[o_na3 + 0x7F] == 0xE8
        assert_in_code(rip_rel(code, cva, o_na3 + 0x05, 1, 5), "fn_play_anim_desc_ctor")
        assert_in_code(rip_rel(code, cva, o_na3 + 0x56, 1, 5), "fn_char_scene_ensure_anim_ctrl")
        assert_in_code(rip_rel(code, cva, o_na3 + 0x6A, 1, 5), "fn_anim_ctrl_play")
        assert_in_code(rip_rel(code, cva, o_na3 + 0x7F, 1, 5), "fn_counted_ptr_release")
        o_na4 = find_unique(
            code,
            "native_anim_sub210_play",
            "48 8B 89 10 02 00 00 45 0F B6 4F 18 45 8B C2 48 8D 55 80 48 8B 89 10 02 00 00 E8 ?? ?? ?? ??",
        )
        assert code[o_na4 + 0x1A] == 0xE8
        assert_in_code(rip_rel(code, cva, o_na4 + 0x1A, 1, 5), "fn_anim_sub210_play")

    def test_witch_combat_ally_spawn_type1_aobs_resolve_uniquely():
        o_alloc = find_unique(
            code, cva,
            "BA 10 00 00 00 B9 18 05 00 00 41 80 7D 00 00 74 07 E8 ?? ?? ?? ?? EB 05 E8 ?? ?? ?? ?? 48 8B D8 48 85 C0"
        )
        assert code[o_alloc + 0x11] == 0xE8
        assert code[o_alloc + 0x18] == 0xE8
        assert_in_code(rip_rel(code, cva, o_alloc + 0x11, 1, 5), "fn_pa_alloc_a")
        assert_in_code(rip_rel(code, cva, o_alloc + 0x18, 1, 5), "fn_pa_alloc_b")

        o_pos = find_unique(
            code, cva,
            "4C 8D 85 04 01 00 00 48 8D 95 14 01 00 00 48 8B CB E8 ?? ?? ?? ?? 41 8B 16 48 8B CB E8 ?? ?? ?? ?? "
            "48 8B 4D 38 8B 41 60 89 83 F0 03 00 00"
        )
        assert code[o_pos + 0x11] == 0xE8
        assert code[o_pos + 0x1C] == 0xE8
        assert_in_code(rip_rel(code, cva, o_pos + 0x11, 1, 5), "fn_spawn_param_set_pos")
        assert_in_code(rip_rel(code, cva, o_pos + 0x1C, 1, 5), "fn_spawn_param_set_char_key")

        o_ctor = find_unique(
            code, cva,
            "4C 8B DC 49 89 5B 18 49 89 53 10 49 89 4B 08 55 56 57 41 54 41 55 41 56 41 57 48 83 EC 30 48 8B F9 "
            "48 8D 05 ?? ?? ?? ?? 48 89 01 41 BE FF FF 00 00"
        )
        assert_in_code(cva + o_ctor, "fn_spawn_param_ctor")

        o_field = find_unique(
            code, cva,
            "48 89 54 24 10 53 48 83 EC 30 48 8B DA C7 44 24 20 00 00 00 00 48 8B 41 68 48 8B 88 A0 01 00 00 "
            "48 81 C1 18 05 00 00 E8 ?? ?? ?? ??"
        )
        assert_in_code(cva + o_field, "fn_get_server_field")

        o_ref = find_unique(
            code, cva,
            "48 89 5C 24 10 48 89 74 24 18 57 48 83 EC 20 48 8B F1 80 79 10 00 74 74 48 8B 79 08 80 79 11 00 "
            "75 0E 48 8B 07 48 8B CF FF 50 08"
        )
        assert_in_code(cva + o_ref, "fn_actor_ref_dtor")

        o_out = find_unique(
            code, cva,
            "48 8D 4D 30 E8 ?? ?? ?? ?? 90 48 89 7D 20 48 8D 45 20 48 89 45 E0 44 89 65 E8 48 8B 4D 10 48 8B 01 "
            "4C 8D 4D 30 4C 8D 45 E0 48 8D 54 24 60 FF 90 88 00 00 00 8B 00 85 C0 74 0F 41 89 45 00 "
            "48 8D 4D 30 E8 ?? ?? ?? ??"
        )
        assert code[o_out + 0x04] == 0xE8
        assert code[o_out + 0x42] == 0xE8
        assert_in_code(rip_rel(code, cva, o_out + 0x04, 1, 5), "fn_out_actor_vec_init")
        assert_in_code(rip_rel(code, cva, o_out + 0x42, 1, 5), "fn_out_actor_vec_dtor")

        o_desp = find_unique(
            code, cva,
            "44 8B 0D ?? ?? ?? ?? 41 B0 02 48 8D 94 24 10 01 00 00 48 8B CD E8 ?? ?? ?? ?? 44 89 3E"
        )
        assert code[o_desp : o_desp + 3] == bytes.fromhex("44 8B 0D")
        assert code[o_desp + 0x15] == 0xE8
        assert_in_module(rip_rel(code, cva, o_desp, 3, 7), "g_unspawn_reason_ptr")
        assert_in_code(rip_rel(code, cva, o_desp + 0x15, 1, 5), "fn_server_actor_despawn")

    def test_spousejobs_asi_static_crt_and_safe_load_unload():
        asi_path = os.path.join(dist_dir, "NaxSpouseJobs.asi")
        assert os.path.exists(asi_path), f"Built ASI not found: {asi_path}"
        imports = load_pe_import_dlls(asi_path)
        for bad_prefix in ("msvcp", "vcruntime", "ucrtbase"):
            offenders = [d for d in imports if d.startswith(bad_prefix)]
            assert not offenders, f"Dynamic CRT dependency {offenders} found in NaxSpouseJobs.asi"

        with tempfile.TemporaryDirectory(prefix="nax_sj_probe_") as td:
            isolated = os.path.join(td, "NaxSpouseJobs.asi")
            shutil.copy2(asi_path, isolated)
            probe = (
                "import ctypes, time; "
                "k32 = ctypes.windll.kernel32; "
                "k32.LoadLibraryW.argtypes = [ctypes.c_wchar_p]; "
                "k32.LoadLibraryW.restype = ctypes.c_void_p; "
                "k32.FreeLibrary.argtypes = [ctypes.c_void_p]; "
                "k32.FreeLibrary.restype = ctypes.c_int; "
                f"h = k32.LoadLibraryW(r'{isolated}'); "
                "assert h, 'LoadLibraryW failed'; "
                "t0 = time.monotonic(); "
                "assert k32.FreeLibrary(h) != 0; "
                "elapsed = time.monotonic() - t0; "
                "assert elapsed < 0.5, f'FreeLibrary stalled for {elapsed:.3f}s'; "
                "print(f'OK {elapsed:.4f}s')"
            )
            res = subprocess.run([sys.executable, "-c", probe], capture_output=True, text=True, timeout=15)
            assert res.returncode == 0, f"ASI probe failed (rc={res.returncode}): {res.stdout} {res.stderr}"

    check("static_info_manager_aobs_resolve_uniquely", test_static_info_manager_aobs_resolve_uniquely)
    check("living_together_and_dynamic_interaction_aobs_resolve_uniquely", test_living_together_and_dynamic_interaction_aobs_resolve_uniquely)
    check("server_mirror_dispatch_aobs_resolve_uniquely", test_server_mirror_dispatch_aobs_resolve_uniquely)
    check("romance_summon_and_affection_buff_aobs_resolve_uniquely", test_romance_summon_and_affection_buff_aobs_resolve_uniquely)
    check("native_banter_dialog_aobs_resolve_uniquely", test_native_banter_dialog_aobs_resolve_uniquely)
    check("combat_equip_and_ride_together_aobs_resolve_uniquely", test_combat_equip_and_ride_together_aobs_resolve_uniquely)
    check("spouse_wardrobe_part_prefab_aobs_resolve_uniquely", test_spouse_wardrobe_part_prefab_aobs_resolve_uniquely)
    check("native_store_ui_opener_and_loading_state_aobs_resolve_uniquely", test_native_store_ui_opener_and_loading_state_aobs_resolve_uniquely)
    check("real_lip_kiss_pose_modifier_aobs_resolve_uniquely", test_real_lip_kiss_pose_modifier_aobs_resolve_uniquely)
    check("companion_mind_hp_weather_and_time_aobs_resolve_uniquely", test_companion_mind_hp_weather_and_time_aobs_resolve_uniquely)
    check("cutscene_and_quest_dialog_detection_aobs_resolve_uniquely", test_cutscene_and_quest_dialog_detection_aobs_resolve_uniquely)
    check("fear_ai_event_descriptor_aobs_resolve_uniquely", test_fear_ai_event_descriptor_aobs_resolve_uniquely)
    check("witch_client_vfx_aobs_resolve_uniquely", test_witch_client_vfx_aobs_resolve_uniquely)
    check("witch_native_anim_aobs_resolve_uniquely", test_witch_native_anim_aobs_resolve_uniquely)
    check("witch_combat_ally_spawn_type1_aobs_resolve_uniquely", test_witch_combat_ally_spawn_type1_aobs_resolve_uniquely)
    check("spousejobs_source_contains_zero_code_patching_apis", test_spousejobs_source_contains_zero_code_patching_apis)
    check("spousejobs_asi_static_crt_and_safe_load_unload", test_spousejobs_asi_static_crt_and_safe_load_unload)

    print(f"\nNax-SpouseJobs offline binary checks: {passed} passed, {failed} failed.")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print("Usage: verify_spousejobs_aobs.py <path-to-CrimsonDesert.exe> [--filter <substr>]")
        sys.exit(2)
    flt = ""
    if len(sys.argv) >= 4 and sys.argv[2] == "--filter":
        flt = sys.argv[3]
    sys.exit(run_all(sys.argv[1], flt))
