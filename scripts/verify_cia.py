#!/usr/bin/env python3
"""Gate 1 byte-level verification for dist/ruina-3ds.cia.

Checks exact CIA -> NCCH offsets, ExHeader permissions & kernel caps,
ExeFS CBMD banner + SMDH flags/fields, IVFC Level 3 RomFS file extraction
with per-file SHA256 match against manifest.json, and P3 Gate 2 report linkage."""
from __future__ import annotations

import argparse
from hashlib import sha256
import json
import struct
import sys
from pathlib import Path

PLACEHOLDER_BANNER_SHA256 = "d437a5d35e87270428e4cc760fd16331f62c1037455ab56391ba20e379801bf3"

from release_review import approved, BANNER_SHA256

REQUIRED_FILES = [
    "boot.bin",
    "pages.bin",
    "identity.bin",
    "ruina.strings",
    "font/font.bin",
    "tex/tex_index.bin",
    "audio/audio_index.bin",
    "manifest.json",
]

REQUIRED_KCAPS = {
    0xFF81FF50,
    0xFF81FF58,
    0xFF81FF70,
    0xFF81FF78,
    0xFF91F000,
    0xFF91F600,
}


def align(value: int, boundary: int) -> int:
    return (value + boundary - 1) & ~(boundary - 1)


def locate_romfs_level3(romfs: memoryview) -> int:
    if len(romfs) < 0x1000 or bytes(romfs[:4]) != b"IVFC":
        raise ValueError("missing IVFC magic")
    master_hash_sz = struct.unpack_from("<I", romfs, 0x08)[0]
    l1_sz = struct.unpack_from("<Q", romfs, 0x14)[0]
    l1_blk = 1 << struct.unpack_from("<I", romfs, 0x1C)[0]
    l2_sz = struct.unpack_from("<Q", romfs, 0x2C)[0]
    l2_blk = 1 << struct.unpack_from("<I", romfs, 0x34)[0]
    l3_blk = 1 << struct.unpack_from("<I", romfs, 0x4C)[0]

    def is_l3(off: int) -> bool:
        if off + 0x28 > len(romfs):
            return False
        hdr, d_hash, d_hash_len, d_meta, _, f_hash, f_hash_len, f_meta, _, data = (
            struct.unpack_from("<10I", romfs, off)
        )
        return (
            hdr == 0x28
            and d_hash == 0x28
            and d_meta >= d_hash + d_hash_len
            and f_meta >= f_hash + f_hash_len
            and data >= f_meta
        )

    candidates = [
        align(0x60 + master_hash_sz, max(l3_blk, 0x1000)),
        align(
            align(
                align(0x60 + master_hash_sz, max(l1_blk, 0x1000)) + l1_sz,
                max(l2_blk, 0x1000),
            )
            + l2_sz,
            max(l3_blk, 0x1000),
        ),
    ]
    l3 = next((off for off in candidates if is_l3(off)), None)
    if l3 is None:
        for off in range(0x1000, min(len(romfs) - 0x28, 0x200000), 0x1000):
            if is_l3(off):
                l3 = off
                break
    if l3 is None:
        raise ValueError("cannot locate RomFS level 3")
    return l3


def extract_romfs_files(romfs: memoryview) -> dict[str, bytes]:
    l3 = locate_romfs_level3(romfs)
    _, _, _, d_meta_off, d_meta_len, _, _, f_meta_off, f_meta_len, data_off = (
        struct.unpack_from("<10I", romfs, l3)
    )
    d_base = l3 + d_meta_off
    f_base = l3 + f_meta_off
    file_data_base = l3 + data_off
    none = 0xFFFFFFFF
    files: dict[str, bytes] = {}

    def walk(dir_off: int, prefix: str) -> None:
        while dir_off != none and dir_off < d_meta_len:
            _p, sibling, child_dir, child_file, _h, name_len = struct.unpack_from(
                "<6I", romfs, d_base + dir_off
            )
            name = bytes(
                romfs[d_base + dir_off + 24 : d_base + dir_off + 24 + name_len]
            ).decode("utf-16le", "strict")
            cur = f"{prefix}/{name}" if prefix and name else name or prefix
            f_off = child_file
            while f_off != none and f_off < f_meta_len:
                _fp, f_sib, data_o, data_sz, _fh, f_name_len = struct.unpack_from(
                    "<IIQQII", romfs, f_base + f_off
                )
                f_name = bytes(
                    romfs[f_base + f_off + 32 : f_base + f_off + 32 + f_name_len]
                ).decode("utf-16le", "strict")
                rel = f"{cur}/{f_name}" if cur else f_name
                start = file_data_base + data_o
                end = start + data_sz
                if end > len(romfs):
                    raise ValueError(f"RomFS file out of bounds: {rel}")
                files[rel] = bytes(romfs[start:end])
                f_off = f_sib
            if child_dir != none:
                walk(child_dir, cur)
            dir_off = sibling

    walk(0, "")
    return files


def read_home_stereo(banner: bytes) -> tuple[int, bytes]:
    """Check our 16 kHz planar PCM16 CBMD and return normal WAV sample order."""
    def require(condition, message):
        if not condition:
            raise ValueError(message)

    require(0x90 <= len(banner) <= 262144 and banner[:4] == b"CBMD", "CBMD bounds")
    start = struct.unpack_from("<I", banner, 0x84)[0]
    buf = banner[start:]
    require(start >= 0x88 and len(buf) >= 192 and buf[:4] == b"CWAV", "CWAV bounds")

    def word(pos):
        require(0 <= pos <= len(buf) - 4, "CWAV reference")
        return struct.unpack_from("<I", buf, pos)[0]

    require(word(12) == len(buf) and word(16) == 2, "CWAV length or sections")
    info, data = word(24), word(36)
    require(64 <= info and info + 48 <= data <= len(buf) - 8, "section order")
    require(buf[info:info+4] == b"INFO" and buf[data:data+4] == b"DATA", "CWAV sections")
    require(word(info+4) == word(28) and info + word(28) <= data and
            word(data+4) == word(40) == len(buf) - data, "section sizes")
    frames = word(info+20)
    table = info+28
    require(word(info+8) == 1 and word(info+12) == 16000 and word(info+16) == 0,
            "expected unlooped 16 kHz PCM16")
    require(word(table) == 2 and 0 < frames <= 48000, "HOME requires stereo, at most 3 s")
    pcm = bytearray(4 * frames)
    previous = data+8
    for ch in range(2):
        descriptor = table + word(table + 8 + 8 * ch)
        require(table+20 <= descriptor <= info + word(28) - 20 and
                word(descriptor) == 0x1f00, "channel reference")
        pos = data + 8 + word(descriptor + 4)
        require(previous <= pos <= len(buf) - frames * 2 and not pos % 2, "overlap or truncated PCM")
        previous = pos + frames * 2
        plane = buf[pos:previous]
        require(any(plane), "silent HOME channel")
        pcm[2*ch::4], pcm[2*ch+1::4] = plane[::2], plane[1::2]
    return frames, bytes(pcm)


def verify_cia(
    cia_path: Path,
    p3_report_path: Path,
    strict_release: bool = False,
    json_out: Path | None = None,
) -> int:
    data = cia_path.read_bytes()
    if len(data) < 0x2040:
        print(f"[FAIL] CIA too small: {len(data)}")
        return 1
    hdr_sz, _type, _ver, cert_sz, tik_sz, tmd_sz, _meta_sz, content_sz = (
        struct.unpack_from("<IHHIIIIQ", data, 0)
    )
    ncch_off = (
        align(hdr_sz, 64)
        + align(cert_sz, 64)
        + align(tik_sz, 64)
        + align(tmd_sz, 64)
    )
    if ncch_off + 0xA00 > len(data):
        print(f"[FAIL] NCCH offset out of bounds: 0x{ncch_off:X}")
        return 1
    ncch = (
        memoryview(data)[ncch_off : ncch_off + content_sz]
        if content_sz
        else memoryview(data)[ncch_off:]
    )
    if len(ncch) < 0xA00 or bytes(ncch[0x100:0x104]) != b"NCCH":
        print(f"[FAIL] NCCH magic mismatch at 0x{ncch_off:X}")
        return 1

    exh = ncch[0x200:0xA00]
    aci = exh[0x200:0x400]
    prio = aci[0x0F]
    if prio != 48:
        print(f"[FAIL] MainThreadPriority={prio} (need 48)")
        return 1
    n3ds = aci[0x0C]
    if (n3ds & 0x03) != 0x03:
        print(f"[FAIL] New3DS CPU/L2 flags=0x{n3ds:02X}")
        return 1
    if (aci[0x0D] & 0x0F) != 1:
        print(f"[FAIL] SystemModeExt={(aci[0x0D] & 0x0F)} (need 1=124MB)")
        return 1
    if ((aci[0x0E] >> 4) & 0x0F) != 0:
        print(f"[FAIL] Old3DS SystemMode={((aci[0x0E] >> 4) & 0x0F)} (need 0=64MB)")
        return 1

    services = {
        bytes(aci[0x50 + i * 8 : 0x58 + i * 8])
        .rstrip(b"\x00")
        .decode("ascii", "ignore")
        for i in range(32)
    }
    for svc in ("csnd:SND", "dsp::DSP"):
        if svc not in services:
            print(f"[FAIL] missing service {svc}")
            return 1

    kcaps = {struct.unpack_from("<I", aci, 0x170 + 4 * i)[0] for i in range(28)}
    missing_kcaps = sorted(REQUIRED_KCAPS - kcaps)
    if missing_kcaps:
        print(
            "[FAIL] missing kernel caps: "
            + ", ".join(hex(k) for k in missing_kcaps)
        )
        return 1

    # ExeFS banner + icon (SMDH)
    exefs_off, exefs_sz = struct.unpack_from("<II", ncch, 0x1A0)
    exefs_start = exefs_off * 0x200
    exefs_end = (exefs_off + exefs_sz) * 0x200
    if exefs_sz == 0 or exefs_end > len(ncch):
        print("[FAIL] invalid ExeFS bounds")
        return 1
    exefs = ncch[exefs_start:exefs_end]
    banner_bytes = b""
    icon_bytes = b""
    for i in range(10):
        nm, off, sz = struct.unpack_from("<8sII", exefs, i * 16)
        name = nm.rstrip(b"\x00")
        if name == b"banner":
            banner_bytes = bytes(exefs[0x200 + off : 0x200 + off + sz])
        elif name == b"icon":
            icon_bytes = bytes(exefs[0x200 + off : 0x200 + off + sz])

    if not 0 < len(banner_bytes) <= 262144:
        print(f"[FAIL] banner size={len(banner_bytes)} (require 1..262144)")
        return 1
    if banner_bytes[:4] != b"CBMD" or len(banner_bytes) < 0x90:
        print(f"[FAIL] banner magic={banner_bytes[:4]!r} or too short (require b'CBMD')")
        return 1
    cgfx_off0 = struct.unpack_from("<I", banner_bytes, 0x08)[0]
    cwav_off = struct.unpack_from("<I", banner_bytes, 0x84)[0]
    if cgfx_off0 == 0 or cgfx_off0 >= len(banner_bytes):
        print(f"[FAIL] CBMD missing/invalid CGFX slot 0 offset: 0x{cgfx_off0:X}")
        return 1
    if cwav_off == 0 or cwav_off + 16 > len(banner_bytes) or banner_bytes[cwav_off : cwav_off + 4] != b"CWAV":
        print(f"[FAIL] CBMD missing/invalid CWAV payload at 0x{cwav_off:X}")
        return 1

    if len(icon_bytes) < 0x2030 or icon_bytes[:4] != b"SMDH":
        print("[FAIL] SMDH icon missing or invalid")
        return 1
    smdh_flags = struct.unpack_from("<I", icon_bytes, 0x2028)[0]
    if smdh_flags & 0x1000:
        print(f"[FAIL] SMDH flags=0x{smdh_flags:08X} has New3DS-only bit (0x1000)")
        return 1
    short_title = icon_bytes[0x08 + 0x00 : 0x08 + 0x80].decode("utf-16le", "ignore").rstrip("\x00")
    publisher = icon_bytes[0x08 + 0x180 : 0x08 + 0x200].decode("utf-16le", "ignore").rstrip("\x00")
    if not short_title or not publisher:
        print("[FAIL] SMDH title or publisher empty")
        return 1

    # RomFS Level 3 extraction & hash verification
    romfs_off, romfs_sz = struct.unpack_from("<II", ncch, 0x1B0)
    if romfs_off == 0 or romfs_sz == 0:
        print("[FAIL] NCCH has empty/missing RomFS")
        return 1
    romfs_start = romfs_off * 0x200
    romfs_end = (romfs_off + romfs_sz) * 0x200
    if romfs_end > len(ncch):
        print("[FAIL] NCCH RomFS bounds overflow")
        return 1
    romfs = ncch[romfs_start:romfs_end]
    try:
        files = extract_romfs_files(romfs)
    except Exception as exc:
        print(f"[FAIL] RomFS parse error: {exc}")
        return 1

    missing = [p for p in REQUIRED_FILES if len(files.get(p, b"")) == 0]
    if missing:
        print(f"[FAIL] missing/empty required RomFS files: {missing}")
        return 1

    try:
        manifest = json.loads(files["manifest.json"].decode("utf8"))
    except Exception as exc:
        print(f"[FAIL] invalid RomFS manifest.json: {exc}")
        return 1

    manifest_files = manifest.get("files", {})
    if set(manifest_files) != set(files) - {"manifest.json"}:
        print("[FAIL] RomFS file list differs from manifest")
        return 1
    if sha256(banner_bytes).hexdigest() != manifest.get("banner_sha256"):
        print("[FAIL] ExeFS banner differs from RomFS manifest")
        return 1
    home_frames = 0
    if strict_release or manifest.get("banner_status") == "r30_stereo_preview":
        try:
            home_frames, _ = read_home_stereo(banner_bytes)
        except ValueError as exc:
            print(f"[FAIL] invalid HOME audio: {exc}")
            return 1
    for rel, meta in manifest_files.items():
        raw = files.get(rel)
        if raw is None:
            print(f"[FAIL] manifest file missing in RomFS: {rel}")
            return 1
        if len(raw) != meta.get("bytes") or sha256(raw).hexdigest() != meta.get("sha256"):
            print(f"[FAIL] RomFS file hash/size mismatch: {rel}")
            return 1

    if manifest.get("translation_review_status") == "human_approved" and not approved(
            files["ruina.strings"], files["identity.bin"]):
        print("[FAIL] unverified human review claim")
        return 1

    # Verify P3 / Gate 2 report linkage
    if not p3_report_path.exists():
        print(f"[FAIL] missing P3 Gate 2 report: {p3_report_path}")
        return 1
    p3 = json.loads(p3_report_path.read_text(encoding="utf8"))
    if p3.get("missing_opcodes"):
        print(f"[FAIL] P3 report has missing_opcodes: {p3.get('missing_opcodes')}")
        return 1
    if not p3.get("gate2_runtime", {}).get("gate2_passed"):
        print("[FAIL] P3 report gate2_passed is not true")
        return 1
    romfs_ident_sha = sha256(files["identity.bin"]).hexdigest()
    if p3.get("identity_bin_sha256") != romfs_ident_sha:
        print(
            f"[FAIL] P3 identity_bin_sha256 mismatch: p3={p3.get('identity_bin_sha256')} romfs={romfs_ident_sha}"
        )
        return 1

    if strict_release:
        if manifest.get("p1_status") != "complete":
            print(f"[FAIL] strict-release blocked by p1_status={manifest.get('p1_status')}")
            return 1
        if manifest.get("translation_review_status") != "human_approved":
            print("[FAIL] strict-release requires human translation signoff")
            return 1
        if manifest.get("banner_sha256") != BANNER_SHA256 or home_frames != 43200:
            print("[FAIL] strict-release requires stereo floating city")
            return 1
        if manifest.get("banner_status") != "floating_city_stereo":
            print(f"[FAIL] strict-release blocked by banner_status={manifest.get('banner_status')}")
            return 1
        if sha256(banner_bytes).hexdigest() == PLACEHOLDER_BANNER_SHA256:
            print("[FAIL] strict-release blocked: banner is still dev placeholder")
            return 1

    summary = {
        "gate1_passed": True,
        "strict_release": strict_release,
        "cia_path": str(cia_path),
        "cia_bytes": len(data),
        "cia_sha256": sha256(data).hexdigest(),
        "ncch_offset": ncch_off,
        "exheader": {
            "priority": prio,
            "old3ds_mode": "64MB",
            "new3ds_mode": "124MB_804MHz_L2",
            "services": ["csnd:SND", "dsp::DSP"],
        },
        "banner_bytes": len(banner_bytes),
        "verified_home_stereo_frames": home_frames or None,
        "banner_sha256": sha256(banner_bytes).hexdigest(),
        "banner_status": manifest.get("banner_status"),
        "p1_status": manifest.get("p1_status"),
        "translation_review_status": manifest.get("translation_review_status"),
        "texture_count": manifest.get("texture_count"),
        "audio_count": manifest.get("audio_count"),
        "romfs_bytes": sum(len(v) for v in files.values()),
        "smdh_title": short_title,
        "smdh_publisher": publisher,
        "smdh_flags": f"0x{smdh_flags:08X}",
        "romfs_files": len(files),
        "identity_bin_sha256": romfs_ident_sha,
    }
    if json_out is not None:
        json_out.parent.mkdir(parents=True, exist_ok=True)
        json_out.write_text(json.dumps(summary, indent=2, ensure_ascii=False), encoding="utf8")

    print(
        f"[PASS] Gate 1 verified: cia={len(data)}B ncch=0x{ncch_off:X} "
        f"prio={prio} banner={len(banner_bytes)}B romfs_files={len(files)} "
        f"banner_status={manifest.get('banner_status')} p1_status={manifest.get('p1_status')}"
    )
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("cia", type=Path)
    ap.add_argument("--p3-report", type=Path, default=Path("dist/pc_test_report.json"))
    ap.add_argument("--strict-release", action="store_true")
    ap.add_argument("--json-out", type=Path, default=None)
    args = ap.parse_args()
    return verify_cia(args.cia, args.p3_report, args.strict_release, args.json_out)


if __name__ == "__main__":
    raise SystemExit(main())
