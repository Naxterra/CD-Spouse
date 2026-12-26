"""Reversible in-place patcher that neutralizes fx_buff_mon_a__buff6.pae (EffectInfo 1000905)
to a pure-white luminance envelope inside 0007/0.paz WITHOUT modifying 0007/0.pamt at all.

Produces an LZ4 block with the EXACT original compressed size (14,057 bytes) and writes it
in-place at the entry's existing offset in 0007/0.paz (matching Nax-SpouseBeauty's inplace mode).
The original 14,057 bytes are backed up to 0007/nax_aura_orig_1000905.bin for exact restore.

Usage:
  py tools/patch_aura_white.py --dry-run --game-dir "<Crimson Desert dir>"
  py tools/patch_aura_white.py --apply   --game-dir "<Crimson Desert dir>"
  py tools/patch_aura_white.py --restore --game-dir "<Crimson Desert dir>"
"""

from __future__ import annotations

import argparse
import hashlib
import os
import struct
import subprocess
import sys

import lz4.block

_BEAUTY_SRC = os.path.abspath(
    os.path.join(os.path.dirname(__file__), "..", "..", "Nax-SpouseBeauty", "src")
)
if os.path.isdir(_BEAUTY_SRC) and _BEAUTY_SRC not in sys.path:
    sys.path.insert(0, _BEAUTY_SRC)

from pamt import PamtArchive  # noqa: E402

TARGET_PAE_PATH = "effect/binary__/releasebin/fx_buff_mon_a__buff6.pae"
BACKUP_FILENAME = "nax_aura_orig_1000905.bin"


def is_game_running() -> bool:
    try:
        out = subprocess.check_output(
            ["tasklist", "/FI", "IMAGENAME eq CrimsonDesert.exe", "/NH"],
            text=True,
            stderr=subprocess.DEVNULL,
        )
        return "CrimsonDesert.exe" in out
    except Exception:
        return False


def neutralize_soulknight_pae(raw: bytes) -> bytes:
    """Neutralize all baked blue color channels in fx_buff_mon_a__buff6.pae to white,
    preserving exact file size, fade envelopes, and alpha curves."""
    if len(raw) != 30311:
        raise ValueError(f"Unexpected fx_buff_mon_a__buff6.pae size: {len(raw)} (expected 30311)")

    buf = bytearray(raw)

    # 1. _temperatureColor at 0x51F0 ("_temperatureColor" + 4-byte BGRA at 0x5201)
    if buf[0x51F0:0x5201] != b"_temperatureColor":
        raise ValueError("Missing _temperatureColor marker at 0x51F0")
    buf[0x5201:0x5205] = b"\xFF\xFF\xFF\xFF"

    # 2. _temperatureColorSpline R (Channel 0) & G (Channel 1) keyframes -> match Blue (Channel 2) luminance
    spline_patches = [
        (0x52A7, 0.5105),
        (0x52D1, 1.0000),
        (0x5327, 0.5105),
        (0x5349, 0.6100),
        (0x5373, 0.6639),
        (0x539D, 0.8500),
        (0x53C7, 1.0000),
    ]
    for kf_off, new_val in spline_patches:
        if buf[kf_off:kf_off + 2] != b"\x01\x00" or buf[kf_off + 3] != 0x1A:
            raise ValueError(f"Unexpected spline keyframe header at 0x{kf_off:04X}")
        struct.pack_into("<f", buf, kf_off + 26, new_val)

    # 3. EmitterCurveData Curve #3 (splineID=21, compCnt=4, 128 half-float RGBA samples at 0x695B..0x6D5B)
    if buf[0x6934:0x693A] != b"\x01\x00\x39\x07\x00\x00":
        raise ValueError("Missing EmitterCurveData Curve #3 header at 0x6934")
    vals = list(struct.unpack_from("<512e", buf, 0x695B))
    for i in range(128):
        r, g, b, a = vals[i * 4 : (i + 1) * 4]
        lum = max(r, g, b)
        vals[i * 4] = lum
        vals[i * 4 + 1] = lum
        vals[i * 4 + 2] = lum
        vals[i * 4 + 3] = a
    struct.pack_into("<512e", buf, 0x695B, *vals)

    return bytes(buf)


def encode_lz4_exact(data: bytes, target_len: int) -> bytes:
    """Compress data into a valid raw LZ4 block of EXACT length target_len."""
    comp = lz4.block.compress(data, store_size=False)
    if len(comp) > target_len:
        comp = lz4.block.compress(data, mode="high_compression", compression=12, store_size=False)
    if len(comp) > target_len:
        raise ValueError(f"Compressed size {len(comp)} exceeds target in-place slot {target_len}")
    if len(comp) == target_len:
        return comp

    # Parse LZ4 sequences so we can expand matches into literals until len == target_len.
    seqs = []
    ip = 0
    out = bytearray()
    n = len(comp)
    while ip < n:
        tok = comp[ip]
        ip += 1
        ll = tok >> 4
        if ll == 15:
            while True:
                b = comp[ip]
                ip += 1
                ll += b
                if b != 255:
                    break
        lits = comp[ip : ip + ll]
        ip += ll
        out.extend(lits)
        if ip >= n:
            seqs.append([bytearray(lits), None, 0, b""])
            break
        off = struct.unpack_from("<H", comp, ip)[0]
        ip += 2
        ml = (tok & 0x0F) + 4
        if (tok & 0x0F) == 15:
            while True:
                b = comp[ip]
                ip += 1
                ml += b
                if b != 255:
                    break
        mbytes = bytearray()
        for _ in range(ml):
            v = out[-off]
            out.append(v)
            mbytes.append(v)
        seqs.append([bytearray(lits), off, ml, bytes(mbytes)])
    if bytes(out) != data:
        raise RuntimeError("Internal LZ4 parse mismatch")

    def encode_seqs(sq) -> bytes:
        res = bytearray()
        for lits, off, ml, _ in sq:
            ll = len(lits)
            tok_l = min(ll, 15)
            tok_m = 0 if off is None else min(ml - 4, 15)
            res.append((tok_l << 4) | tok_m)
            if ll >= 15:
                rem = ll - 15
                while rem >= 255:
                    res.append(255)
                    rem -= 255
                res.append(rem)
            res.extend(lits)
            if off is not None:
                res.extend(struct.pack("<H", off))
                if ml - 4 >= 15:
                    rem = (ml - 4) - 15
                    while rem >= 255:
                        res.append(255)
                        rem -= 255
                    res.append(rem)
        return bytes(res)

    cur = encode_seqs(seqs)
    while len(cur) < target_len:
        diff = target_len - len(cur)
        changed = False
        for i in range(len(seqs) - 2, -1, -1):
            lits, off, ml, mbytes = seqs[i]
            if off is not None and ml > 4:
                old_len = len(cur)
                seqs[i][2] -= 1
                seqs[i][3] = mbytes[:-1]
                seqs[i + 1][0][:0] = mbytes[-1:]
                nxt = encode_seqs(seqs)
                if old_len < len(nxt) <= target_len:
                    cur = nxt
                    changed = True
                    break
                seqs[i][2] += 1
                seqs[i][3] = mbytes
                del seqs[i + 1][0][0]
        if not changed:
            for i in range(len(seqs) - 2, -1, -1):
                lits, off, ml, mbytes = seqs[i]
                if off is not None and (ml - 3) <= diff:
                    seqs[i][0].extend(mbytes)
                    seqs[i][0].extend(seqs[i + 1][0])
                    seqs[i][1] = seqs[i + 1][1]
                    seqs[i][2] = seqs[i + 1][2]
                    seqs[i][3] = seqs[i + 1][3]
                    del seqs[i + 1]
                    cur = encode_seqs(seqs)
                    changed = True
                    break
        if not changed:
            raise RuntimeError(f"Unable to pad LZ4 block from {len(cur)} to {target_len}")

    if len(cur) != target_len:
        raise RuntimeError(f"Final LZ4 length {len(cur)} != {target_len}")
    if lz4.block.decompress(cur, uncompressed_size=len(data)) != data:
        raise RuntimeError("Exact-size LZ4 round-trip verification failed")
    return cur


def main() -> int:
    ap = argparse.ArgumentParser(description="In-place neutralize 1000905 Soul Knight aura PAE to white.")
    ap.add_argument("--game-dir", required=True, help="Crimson Desert install folder (containing 0007/)")
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument("--dry-run", action="store_true", help="Verify patch and exact-size LZ4 without modifying files")
    mode.add_argument("--apply", action="store_true", help="Backup original entry and patch 0007/0.paz in-place")
    mode.add_argument("--restore", action="store_true", help="Restore original entry in 0007/0.paz from backup")
    args = ap.parse_args()

    group_dir = os.path.join(args.game_dir, "0007")
    pamt_path = os.path.join(group_dir, "0.pamt")
    backup_path = os.path.join(group_dir, BACKUP_FILENAME)

    if not os.path.isfile(pamt_path):
        print(f"ERROR: {pamt_path} not found", file=sys.stderr)
        return 1

    arc = PamtArchive(group_dir)
    entry = arc.find(TARGET_PAE_PATH)
    if entry is None:
        raise FileNotFoundError(f"{TARGET_PAE_PATH} not found in {pamt_path}")

    paz_path = os.path.join(group_dir, f"{entry.paz_id}.paz")

    if args.restore:
        if is_game_running():
            print("ERROR: CrimsonDesert.exe is running. Close the game first.", file=sys.stderr)
            return 2
        if not os.path.isfile(backup_path):
            print(f"Nothing to restore: {backup_path} does not exist.")
            return 0
        with open(backup_path, "rb") as bf:
            orig_comp = bf.read()
        if len(orig_comp) != entry.compressed_size:
            raise RuntimeError(f"Backup size {len(orig_comp)} != entry.compressed_size {entry.compressed_size}")
        with open(paz_path, "r+b") as pf:
            pf.seek(entry.paz_offset)
            pf.write(orig_comp)
            pf.flush()
            os.fsync(pf.fileno())
        os.remove(backup_path)
        print(f"Restored {len(orig_comp)} bytes in {paz_path} at offset {entry.paz_offset} and removed {backup_path}.")
        return 0

    if os.path.isfile(backup_path):
        with open(backup_path, "rb") as bf:
            orig_comp = bf.read()
    else:
        orig_comp = arc.read_raw_entry(entry)

    orig_pae = (
        lz4.block.decompress(orig_comp, uncompressed_size=entry.uncompressed_size)
        if (entry.flags & 0x2)
        else orig_comp
    )
    patched_pae = neutralize_soulknight_pae(orig_pae)
    exact_comp = encode_lz4_exact(patched_pae, entry.compressed_size)

    sha_orig = hashlib.sha256(orig_pae).hexdigest()[:16]
    sha_new = hashlib.sha256(patched_pae).hexdigest()[:16]
    print(
        f"fx_buff_mon_a__buff6.pae: paz={entry.paz_id}.paz off={entry.paz_offset} "
        f"csz={len(exact_comp)} (exact) usz={len(patched_pae)} orig_sha={sha_orig} new_sha={sha_new}"
    )

    if args.dry_run:
        print("DRY RUN OK: exact-size in-place LZ4 block verified (0.pamt untouched).")
        return 0

    if is_game_running():
        print("ERROR: CrimsonDesert.exe is running. Close the game before --apply.", file=sys.stderr)
        return 2

    if not os.path.isfile(backup_path):
        with open(backup_path, "wb") as bf:
            bf.write(orig_comp)
        print(f"Created backup: {backup_path} ({len(orig_comp)} bytes)")

    with open(paz_path, "r+b") as pf:
        pf.seek(entry.paz_offset)
        pf.write(exact_comp)
        pf.flush()
        os.fsync(pf.fileno())

    # Verify read-back from disk
    verify_raw = arc.read_raw_entry(entry)
    verify_pae = lz4.block.decompress(verify_raw, uncompressed_size=entry.uncompressed_size)
    if verify_pae != patched_pae:
        raise RuntimeError("Post-write read-back verification failed!")
    print(f"APPLIED OK (in-place): {paz_path} offset {entry.paz_offset} ({len(exact_comp)} bytes); 0.pamt UNTOUCHED.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
