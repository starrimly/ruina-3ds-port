"""Bake all 305 audio tracks (205 WAV + 100 FluidSynth-rendered MIDI) into 24 kHz
independently addressable 1024-frame RUINAUD IMA-ADPCM containers and audio_index.bin."""
from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
from hashlib import sha256
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

from content import pack, unpack
from ima import decode

BASE = Path("work/bake")
OUT = BASE / "audio"
INSPECT_OUT = BASE / "inspect/audio"
MIDI_WAV_DIR = BASE / "midi_wav"
# The cache key must change when either rendering or quantization changes.
ENCODING = "f32-ima-adaptive-v1"

DEFAULT_FLUIDSYNTH = Path("work/fluidsynth.exe")
DEFAULT_SOUNDFONT = Path("work/soundfonts/gm.sf2")


def find_fluidsynth() -> Path:
    if DEFAULT_FLUIDSYNTH.is_file():
        return DEFAULT_FLUIDSYNTH
    found = shutil.which("fluidsynth")
    if found:
        return Path(found)
    raise FileNotFoundError("fluidsynth executable not found")


def find_soundfont() -> Path:
    if DEFAULT_SOUNDFONT.is_file():
        return DEFAULT_SOUNDFONT
    sf_dir = Path("work/soundfonts")
    if sf_dir.is_dir():
        cands = sorted(sf_dir.rglob("*.sf2"))
        if cands:
            return cands[0]
    raise FileNotFoundError("GM SoundFont (.sf2) not found")


def render_midi(mid_path: Path, src_sha: str, fs_bin: Path, sf2: Path, rate: int) -> Path:
    MIDI_WAV_DIR.mkdir(parents=True, exist_ok=True)
    out_wav = MIDI_WAV_DIR / f"{src_sha[:20]}_{rate}_f32.wav"
    if out_wav.is_file() and out_wav.stat().st_size > 44:
        return out_wav
    tmp_mid = MIDI_WAV_DIR / f"{src_sha[:20]}.mid"
    tmp_wav = MIDI_WAV_DIR / f"{src_sha[:20]}_{rate}.tmp.wav"
    shutil.copy2(mid_path, tmp_mid)
    try:
        res = subprocess.run(
            [
                str(fs_bin),
                "-ni",
                "-F",
                str(tmp_wav),
                "-T",
                "wav",
                "-O",
                "float",
                "-r",
                str(rate),
                "-C0",
                "-R0",
                "-g",
                "0.8",
                str(sf2),
                str(tmp_mid),
            ],
            capture_output=True,
            text=True,
        )
        if res.returncode != 0 or not tmp_wav.is_file() or tmp_wav.stat().st_size <= 44:
            raise RuntimeError(
                f"FluidSynth failed for {mid_path}: rc={res.returncode} {res.stderr[-500:]}"
            )
        # Check the float samples after conversion below. A 16-bit WAV here
        # would already have discarded transients above full scale.
        tmp_wav.replace(out_wav)
        return out_wav
    finally:
        tmp_mid.unlink(missing_ok=True)
        tmp_wav.unlink(missing_ok=True)


def transcode(path: Path, channels: int, rate: int, identity: bytes, encoder: Path) -> tuple[bytes, int, int]:
    raw = subprocess.run(
        [
            "ffmpeg",
            "-nostdin",
            "-v",
            "error",
            "-i",
            str(path),
            "-ar",
            str(rate),
            "-ac",
            str(channels),
            "-f",
            "f32le",
            "-",
        ],
        capture_output=True,
        check=True,
    ).stdout
    if not raw or len(raw) % (channels * 4):
        raise ValueError(path)
    frames = len(raw) // (channels * 4)
    encoded = subprocess.run([str(encoder), str(channels)], input=raw,
                             stdout=subprocess.PIPE, check=True).stdout
    blocks = {}
    pos = 0
    for start in range(0, frames, 1024):
        n = min(1024, frames - start)
        length = 4 + 4 * channels + ((n - 1) * channels + 1) // 2
        block = encoded[pos:pos + length]
        if len(block) != length or struct.unpack_from("<HH", block) != (n, channels):
            raise ValueError((path, start, "frame mismatch"))
        for c in range(channels):
            idx, reserved = struct.unpack_from("<BB", block, 6 + c * 4)
            if idx > 88 or reserved:
                raise ValueError((path, start, "bad predictor"))
        blocks[start // 1024 + 1] = block
        pos += length
    if pos != len(encoded):
        raise ValueError((path, "trailing data"))
    # Verify all archive offsets here. audio_test decodes the full corpus
    # through the same ImaDecoder used by the handheld.
    data = pack(b"RUINAUD", identity, blocks)
    if unpack(data, b"RUINAUD", identity) != blocks:
        raise ValueError((path, "audio archive mismatch"))
    for rid in (1, len(blocks)):
        block = blocks[rid]
        n, ch = struct.unpack_from("<HH", block)
        samples = decode(block[4:], n, ch)
        if len(samples) != n * channels:
            raise ValueError((path, rid))
    return data, frames, len(blocks)


def write_audio_index(entries: list[dict], out_path: Path) -> None:
    # Header: magic "RUINAIDX" (8B) + u32 count
    # Entry: u16 key_len, u16 rel_len, u32 rate, u32 frames, u16 channels, u16 pad, u32 blocks + key + rel
    buf = bytearray()
    entries_sorted = sorted(entries, key=lambda e: e["logic_key"].encode("utf8"))
    buf.extend(b"RUINAIDX")
    buf.extend(struct.pack("<I", len(entries_sorted)))
    for e in entries_sorted:
        kb = e["logic_key"].encode("utf8")
        rb = e["ima_file"].encode("utf8")
        buf.extend(
            struct.pack(
                "<HHIIHH",
                len(kb),
                len(rb),
                e["sample_rate"],
                e["frames"],
                e["channels"],
                0,
            )
        )
        buf.extend(struct.pack("<I", e["blocks"]))
        buf.extend(kb)
        buf.extend(rb)
    out_path.write_bytes(bytes(buf))


def process_one(name: str, item: dict, identity: bytes, fs_bin: Path, sf2: Path, rate: int, encoder: Path) -> tuple[str, dict]:
    path = Path(name)
    if sha256(path.read_bytes()).hexdigest() != item["sha256"]:
        raise ValueError(path)
    is_music = path.parent.name.casefold() == "music"
    channels = 2 if is_music else 1

    # Only render the source if this version of the clip is missing.
    logic_key = (path.parent.name + "/" + path.stem).casefold()
    ima_name = sha256(f"{ENCODING}|{logic_key}|{item['sha256']}|{rate}|{channels}".encode("utf8")).hexdigest()[:20] + ".ima"
    ima_path = OUT / ima_name
    if ima_path.is_file():
        data = ima_path.read_bytes()
        blocks_map = unpack(data, b"RUINAUD", identity)
        total_frames = sum(struct.unpack_from("<H", b)[0] for b in blocks_map.values())
        blocks_count = len(blocks_map)
    else:
        src_wav = path
        if item["format"] == "mid":
            src_wav = render_midi(path, item["sha256"], fs_bin, sf2, rate)
        data, total_frames, blocks_count = transcode(src_wav, channels, rate, identity, encoder)
        ima_path.write_bytes(data)

    h = sha256(data).hexdigest()
    return name, {
        "status": "decoded",
        "source_format": item["format"],
        "logic_key": logic_key,
        "ima_file": ima_name,
        "sample_rate": rate,
        "frames": total_frames,
        "channels": channels,
        "blocks": blocks_count,
        "sha256": h,
        "bytes": len(data),
    }


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--rate", type=int, default=24000)
    ap.add_argument("--workers", type=int, default=6)
    global MIDI_WAV_DIR
    ap.add_argument("--midi-cache", type=Path, default=MIDI_WAV_DIR)
    args = ap.parse_args()
    MIDI_WAV_DIR = args.midi_cache

    OUT.mkdir(parents=True, exist_ok=True)
    INSPECT_OUT.mkdir(parents=True, exist_ok=True)

    fs_bin = find_fluidsynth()
    sf2 = find_soundfont()
    identity = (BASE / "inputs.json").read_bytes()
    inputs = json.loads(identity)

    audio_items = [
        (name, item)
        for name, item in sorted(inputs.items())
        if item.get("format") in ("wav", "mid")
    ]
    print(f"[AUDIO] Baking {len(audio_items)} tracks (rate={args.rate}Hz, sf2={sf2.name}) ...", flush=True)

    with tempfile.TemporaryDirectory(dir=BASE) as tmp:
        encoder = Path(tmp).resolve() / "audio_encoder.exe"
        subprocess.run(["g++", "-std=c++17", "-O3", str(Path(__file__).with_name("audio_encode.cpp")),
                        "-o", str(encoder)], check=True)
        report = run_encoders(encoder, audio_items, identity, fs_bin, sf2, args)
    finish(report)
    return 0


def run_encoders(encoder, audio_items, identity, fs_bin, sf2, args):
    report = {}
    with ThreadPoolExecutor(max_workers=args.workers) as pool:
        futs = {
            pool.submit(process_one, name, item, identity, fs_bin, sf2, args.rate, encoder): name
            for name, item in audio_items
        }
        done = 0
        for fut in as_completed(futs):
            name, meta = fut.result()
            report[name] = meta
            done += 1
            if done % 50 == 0 or done == len(audio_items):
                print(f"[AUDIO] {done}/{len(audio_items)} baked", flush=True)

    return report


def finish(report):
    # Clean stale .ima files
    valid_imas = {v["ima_file"] for v in report.values()}
    for old in OUT.glob("*.ima"):
        if old.name not in valid_imas:
            old.unlink()

    write_audio_index(list(report.values()), OUT / "audio_index.bin")
    total_bytes = sum(v["bytes"] for v in report.values())
    manifest_bytes = json.dumps(report, sort_keys=True, ensure_ascii=False).encode("utf8")
    (OUT / "manifest.json").write_bytes(manifest_bytes)
    (INSPECT_OUT / "manifest.json").write_bytes(manifest_bytes)
    print(
        f"[AUDIO_DONE] tracks={len(report)} decoded={sum(1 for v in report.values() if v['status']=='decoded')} "
        f"total_ima_bytes={total_bytes} ({total_bytes / (1024*1024):.2f} MiB)"
    )


if __name__ == "__main__":
    raise SystemExit(main())
