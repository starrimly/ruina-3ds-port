"""Generate private RGBA8 tex3ds reference conversions (inspect/tex) AND
runtime compressed T3X + RUINTEX index (work/bake/tex) with 2 image conflicts resolved."""

from hashlib import sha256
import json
from pathlib import Path
import os
import shutil
import struct
import subprocess
from bake_events import decode as decode_events, unpack as unpack_archive
from textures import read

ROOT = Path("work/bake/inspect/tex")
RUNTIME_DIR = Path("work/bake/tex")
STAGE_PNG_DIR = Path("work/bake/tex_stage")
RESOLUTION_FILE = Path("tools/texture_resolution.json")
DOCKER = os.getenv("RUINA_DOCKER") or shutil.which("docker") or str(
    Path(os.getenv("ProgramFiles", ".")) / "Docker/Docker/resources/bin/docker.exe")


def _find_opaque_only_pictures() -> set[str]:
    """Return casefolded picture logic keys ('picture/<name>') that are ONLY ever
    displayed with ShowPicture use_transparent_color == 0 (never 1).
    Prevents palette index 0 from punching transparent holes in opaque CG backgrounds."""
    pages_p = Path("work/bake/pages.bin")
    inputs_p = Path("work/bake/inputs.json")
    if not pages_p.is_file() or not inputs_p.is_file():
        return set()
    pages = unpack_archive(pages_p.read_bytes(), b"RUEVENT", inputs_p.read_bytes())
    flags_by_pic: dict[str, set[int]] = {}
    for raw in pages.values():
        for code, _depth, text, args in decode_events(raw):
            if code == 11110 and text and len(args) > 7:
                flags_by_pic.setdefault("picture/" + text.casefold(), set()).add(int(args[7]))
    return {k for k, v in flags_by_pic.items() if v == {0}}


def _load_resolutions(inputs: dict) -> dict[str, str]:
    resolutions = json.loads(RESOLUTION_FILE.read_text(encoding="utf8"))
    # Verify every pending-original stem in inputs.json has an explicit valid resolution
    pending_stems = set()
    for name, item in inputs.items():
        if item.get("format") not in ("xyz", "png"):
            continue
        if item.get("resolution") == "pending-original":
            stem = Path(item["name"]).with_suffix("").as_posix().casefold()
            pending_stems.add(stem)
    for stem in sorted(pending_stems):
        chosen = resolutions.get(stem)
        if not chosen or chosen not in inputs:
            raise ValueError(f"Unresolved texture conflict for {stem}: {chosen}")
    return {k.casefold(): v for k, v in resolutions.items()}


def _write_tex_index(entries: list[dict], out_path: Path) -> None:
    # Header: magic "RUINTEX\0" (8B) + u32 count
    # Entry: u16 key_len, u16 file_len, u16 width, u16 height, u8 has_alpha, u8[3] pad + key + file
    buf = bytearray()
    entries_sorted = sorted(entries, key=lambda e: e["logic_key"].encode("utf8"))
    buf.extend(b"RUINTEX\x00")
    buf.extend(struct.pack("<I", len(entries_sorted)))
    for e in entries_sorted:
        kb = e["logic_key"].encode("utf8")
        fb = e["t3x_file"].encode("utf8")
        buf.extend(
            struct.pack(
                "<HHHHB3x",
                len(kb),
                len(fb),
                e["size"][0],
                e["size"][1],
                1 if e["alpha_candidate"] else 0,
            )
        )
        buf.extend(kb)
        buf.extend(fb)
    out_path.write_bytes(bytes(buf))


def build(build_inspect: bool = True):
    ROOT.mkdir(parents=True, exist_ok=True)
    RUNTIME_DIR.mkdir(parents=True, exist_ok=True)
    STAGE_PNG_DIR.mkdir(parents=True, exist_ok=True)

    inputs = json.loads(Path("work/bake/inputs.json").read_bytes())
    resolutions = _load_resolutions(inputs)

    # 1) Inspect textures (481 individual files) — preserve check_textures.py compatibility
    opaque_pictures = _find_opaque_only_pictures()
    inspect_manifest_path = ROOT / "manifest.json"
    old_manifest = (
        json.loads(inspect_manifest_path.read_bytes()) if inspect_manifest_path.exists() else {}
    )
    if not build_inspect and inspect_manifest_path.exists():
        manifest = old_manifest
    else:
        manifest = {}
        for name, item in inputs.items():
            if item.get("format") not in ("xyz", "png"):
                continue
            data = Path(name).read_bytes()
            if sha256(data).hexdigest() != item["sha256"]:
                raise ValueError(name)
            category = item["name"].split("/")[0]
            logic_key = Path(item["name"]).with_suffix("").as_posix().casefold()
            if category == "Picture" and logic_key in opaque_pictures:
                alpha = False
            else:
                alpha = category not in ("Panorama", "GameOver", "Backdrop", "Title")
            image = read(data, alpha)
            px_hash = sha256(image.tobytes()).hexdigest()
            key = sha256(name.encode()).hexdigest()[:20]
            if key in manifest:
                raise ValueError(name)
            png_path = ROOT / (key + ".png")
            prev = old_manifest.get(key, {})
            if not png_path.exists() or prev.get("pixels") != px_hash:
                image.save(png_path)
                (ROOT / f"{key}.t3x").unlink(missing_ok=True)
            manifest[key] = dict(
                source=name,
                size=list(image.size),
                alpha_candidate=alpha,
                pixels=px_hash,
                resolution=item["resolution"],
            )
        if {p.stem for p in ROOT.glob("*.png")} != set(manifest):
            raise ValueError("unexpected input in inspect/tex")
        missing_t3x = [k for k in manifest if not (ROOT / f"{k}.t3x").exists()]
        if missing_t3x:
            subprocess.run(
                [
                    DOCKER,
                    "run",
                    "--pull",
                    "never",
                    "--rm",
                    "--network",
                    "none",
                    "-v",
                    str(ROOT.resolve()) + ":/tex",
                    "-w",
                    "/tex",
                    "devkitpro/devkitarm:latest",
                    "bash",
                    "-ec",
                    'for p in *.png; do [ -f "${p%.png}.t3x" ] || tex3ds -f rgba8 -z none -o "${p%.png}.t3x" "$p"; done',
                ],
                check=True,
            )
        for key, item in manifest.items():
            data = (ROOT / (key + ".t3x")).read_bytes()
            if not data:
                raise ValueError(key)
            item.update(bytes=len(data), sha256=sha256(data).hexdigest())
        inspect_manifest_path.write_bytes(json.dumps(manifest, sort_keys=True).encode())

    # 2) Build 479 resolved runtime compressed T3X textures (-f rgba8 -z auto) + tex_index.bin
    src_to_inspect = {v["source"]: k for k, v in manifest.items()}
    runtime_entries = {}
    for name, item in sorted(inputs.items()):
        if item.get("format") not in ("xyz", "png"):
            continue
        logic_key = Path(item["name"]).with_suffix("").as_posix().casefold()
        if item.get("resolution") == "pending-original":
            if resolutions[logic_key] != name:
                continue
        if logic_key in runtime_entries:
            raise ValueError(f"Duplicate runtime texture key: {logic_key}")
        inspect_key = src_to_inspect[name]
        meta = manifest[inspect_key]
        out_stem = sha256(logic_key.encode("utf8")).hexdigest()[:16]
        runtime_entries[logic_key] = {
            "logic_key": logic_key,
            "source": name,
            "inspect_key": inspect_key,
            "t3x_file": out_stem + ".t3x",
            "stem": out_stem,
            "size": meta["size"],
            "alpha_candidate": meta["alpha_candidate"],
            "pixels": meta["pixels"],
        }

    # RM2k database hues are degrees. Keep alpha unchanged and share repeated variants.
    import xml.etree.ElementTree as ET
    from PIL import Image
    for enemy in ET.parse("work/xml/ja/RPG_RT.edb").iter("Enemy"):
        hue = int(enemy.findtext("battler_hue") or 0) % 360
        if not hue:
            continue
        base = "monster/" + enemy.findtext("battler_name").casefold()
        key = f"{base}#{hue}"
        if key in runtime_entries:
            continue
        entry = runtime_entries[base]
        source = Image.open(ROOT / (entry["inspect_key"] + ".png")).convert("RGBA")
        h, s, v = source.convert("RGB").convert("HSV").split()
        delta = round(hue * 256 / 360)
        h = h.point([(n + delta) % 256 for n in range(256)])
        image = Image.merge("HSV", (h, s, v)).convert("RGB")
        image.putalpha(source.getchannel("A"))
        stem = sha256(key.encode("utf8")).hexdigest()[:16]
        image.save(STAGE_PNG_DIR / f"{stem}.png")
        runtime_entries[key] = dict(entry, logic_key=key, stem=stem, hue=hue,
                                    t3x_file=stem + ".t3x", pixels=sha256(image.tobytes()).hexdigest())

    # Stage PNGs & run tex3ds -f rgba8 -z auto for any missing/changed runtime t3x
    old_rt_manifest_p = RUNTIME_DIR / "manifest.json"
    old_rt_manifest = (
        json.loads(old_rt_manifest_p.read_text(encoding="utf8"))
        if old_rt_manifest_p.is_file()
        else {}
    )
    for lk, e in runtime_entries.items():
        dst_png = STAGE_PNG_DIR / f"{e['stem']}.png"
        src_png = ROOT / f"{e['inspect_key']}.png"
        prev_px = old_rt_manifest.get(lk, {}).get("pixels")
        if not dst_png.exists() or prev_px != e["pixels"]:
            if not e.get("hue"):
                shutil.copy2(src_png, dst_png)
            (RUNTIME_DIR / e["t3x_file"]).unlink(missing_ok=True)

    # Keep original precision unless the preview round-trips every pixel.
    from PIL import ImageChops, ImageStat
    import math
    ab = RUNTIME_DIR.parent / "inspect" / "formats"
    ab.mkdir(parents=True, exist_ok=True)
    pending = []
    for e in runtime_entries.values():
        e["format"] = "rgba8"
        if e["alpha_candidate"]:
            continue
        stem = e["stem"]
        key = e["pixels"]
        if not all((ab / (key + "." + fmt + ext)).is_file()
                   for fmt in ("etc1", "rgb565") for ext in (".png", ".t3x")):
            pending.append(f"{stem} {key}")
    if pending:
        (ab / "jobs").write_text("\n".join(pending)+"\n", newline="\n")
        subprocess.run([DOCKER,"run","--pull","never","--rm","--network","none",
                        "-v",str(STAGE_PNG_DIR.resolve())+":/src:ro","-v",str(ab.resolve())+":/out",
                        "devkitpro/devkitarm:latest","bash","-ec",
                        """cd /out
while read -r stem key; do
  for fmt in rgb565 etc1; do
    tex3ds -f "$fmt" -z auto -p "$key.$fmt.png" -o "$key.$fmt.t3x" "/src/$stem.png"
  done
done < jobs"""], check=True)
    for lk, e in runtime_entries.items():
        if e["alpha_candidate"]:
            continue
        src = Image.open(STAGE_PNG_DIR / (e["stem"]+".png")).convert("RGB")
        for fmt, field in (("rgb565","psnr565"), ("etc1","psnrEtc")):
            base = e["pixels"] + "." + fmt
            dst = Image.open(ab / (base+".png")).convert("RGB").crop((0,0,*src.size))
            mse = sum(ImageStat.Stat(ImageChops.difference(src,dst)).sum2)/(3*src.width*src.height)
            e[field] = round(10*math.log10(255**2/mse),3) if mse else "lossless"
        target = RUNTIME_DIR / e["t3x_file"]
        if e["psnr565"] == "lossless":
            e["format"] = "rgb565"
            shutil.copyfile(ab / (e["pixels"]+".rgb565.t3x"),target)
        elif old_rt_manifest.get(lk,{}).get("format","rgba8") != "rgba8":
            target.unlink(missing_ok=True)

    need_compile = any(not (RUNTIME_DIR / e["t3x_file"]).exists() for e in runtime_entries.values())
    if need_compile:
        print(f"[TEX] Compiling {len(runtime_entries)} runtime T3X (-f rgba8 -z auto) via Docker ...", flush=True)
        subprocess.run(
            [
                DOCKER,
                "run",
                "--pull",
                "never",
                "--rm",
                "--network",
                "none",
                "-v",
                str(STAGE_PNG_DIR.resolve()) + ":/in_png:ro",
                "-v",
                str(RUNTIME_DIR.resolve()) + ":/out_t3x",
                "devkitpro/devkitarm:latest",
                "bash",
                "-ec",
                'for p in /in_png/*.png; do b=$(basename "$p" .png); [ -f "/out_t3x/${b}.t3x" ] || tex3ds -f rgba8 -z auto -o "/out_t3x/${b}.t3x" "$p"; done',
            ],
            check=True,
        )

    valid_t3x = {e["t3x_file"] for e in runtime_entries.values()}
    for old in RUNTIME_DIR.glob("*.t3x"):
        if old.name not in valid_t3x:
            old.unlink()

    total_t3x_bytes = 0
    for e in runtime_entries.values():
        t3x_path = RUNTIME_DIR / e["t3x_file"]
        raw = t3x_path.read_bytes()
        if len(raw) < 8:
            raise ValueError(f"Empty/invalid T3X: {t3x_path}")
        e["bytes"] = len(raw)
        e["sha256"] = sha256(raw).hexdigest()
        total_t3x_bytes += len(raw)

    _write_tex_index(list(runtime_entries.values()), RUNTIME_DIR / "tex_index.bin")
    (RUNTIME_DIR / "manifest.json").write_bytes(
        json.dumps(runtime_entries, sort_keys=True, ensure_ascii=False).encode("utf8")
    )
    print(
        f"[TEX_DONE] inspect={len(manifest)} runtime={len(runtime_entries)} "
        f"runtime_t3x_bytes={total_t3x_bytes} ({total_t3x_bytes / (1024*1024):.2f} MiB)"
    )


if __name__ == "__main__":
    build()
