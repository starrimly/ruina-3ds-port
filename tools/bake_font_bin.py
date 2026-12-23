"""Compile real CJK+JP A8 glyph atlases (.t3x) and RUINFNT font.bin metrics container
from SIL OFL 1.1 NotoSansSC-VF / NotoSerifSC-VF (wght=500)."""
from __future__ import annotations

from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import os
import shutil
import re
import struct
import subprocess
import sys

from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont

from content import pack, unpack

BASE = Path("work/bake")
OUT = BASE / "font"
STAGE = BASE / "font_stage"
DOCKER = os.getenv("RUINA_DOCKER") or shutil.which("docker") or str(
    Path(os.getenv("ProgramFiles", ".")) / "Docker/Docker/resources/bin/docker.exe")

SANS_PATHS = [
    Path(os.getenv("RUINA_FONTS", Path(os.getenv("WINDIR", ".")) / "Fonts")) / "NotoSansSC-VF.ttf",
]
SERIF_PATHS = [
    Path(os.getenv("RUINA_FONTS", Path(os.getenv("WINDIR", ".")) / "Fonts")) / "NotoSerifSC-VF.ttf",
]
FALLBACK_FONTS = [
    Path(os.getenv("RUINA_FONTS", Path(os.getenv("WINDIR", ".")) / "Fonts")) / "YuGothM.ttc",
    Path(os.getenv("RUINA_FONTS", Path(os.getenv("WINDIR", ".")) / "Fonts")) / "msgothic.ttc",
    Path(os.getenv("RUINA_FONTS", Path(os.getenv("WINDIR", ".")) / "Fonts")) / "msyh.ttc",
]

SIZES = [12, 14, 16]
ATLAS_W = 512
ATLAS_H = 512
PAD = 2

EXTRA_CHARS = (
    "←↑→↓★☆♪×÷·—…「」『』【】（）〔〕！？：；，。、・～￥％＋－＝／＼｜《》〈〉"
    "①②③④⑤⑥⑦⑧⑨⑩○●□■△▲▽▼◀▶◇◆※†‡§°±©®♥♠♣♦✦✧"
    "廃都物語废都物语原生移植中文日文双语对照探索战斗菜单背包技能装备队伍存档日志"
    "设置字体字号立体柔和标准深邃关闭纯净模式批注完成撤销擦除确认取消返回继续新游戏"
    "读档保存覆盖休眠恢复报错未命中画廊制作人员回看商店买卖命名直线自由细中粗黑体"
    "明朝体声道攻击防御逃跑目标全队异常状态经验等级生命魔力金币天数章节位置空槽位"
    "已保存已读取默认武器盾牌铠甲头盔饰品道具能力属性弱点耐性无效吸收战报胜利败北"
    "霍尔姆镇云雀亭帕里斯妮露拉邦琪莉雅希冯泰蕾莎艾尔森艾妲芙兰梅罗达克秋娜"
    "あいうえおかきくけこさしすせそたちつてとなにぬねのはひふへほまみむめもやゆよらりるれろわをん"
    "がぎぐげござじずぜぞだぢづでどばびぶべぼぱぴぷぺぽぁぃぅぇぉゃゅょっー"
    "アイウエオカキクケコサシスセソタチツテトナニヌネノハヒフヘホマミムメモヤユヨラリルレロワヲン"
    "ガギグゲゴザジズゼゾダヂヅデドバビブベボパピプペポァィゥェォャュョッヴ"
)


def _pick_font(candidates: list[Path]) -> Path:
    for p in candidates:
        if p.is_file():
            return p
    raise FileNotFoundError(f"None of font candidates found: {candidates}")


def _collect_codepoints() -> list[int]:
    chars = set(chr(cp) for cp in range(0x20, 0x7F))
    chars.update(EXTRA_CHARS)
    usage: Counter[str] = Counter()
    ui = set(chars)
    ui.update(chr(cp) for cp in range(0x3041, 0x3100))

    draft_p = BASE / "draft-glyphs.txt"
    if draft_p.is_file():
        chars.update(draft_p.read_text(encoding="utf8"))

    # Also scan ruina.strings if already baked
    strings_p = BASE / "ruina.strings"
    inputs_p = BASE / "inputs.json"
    if strings_p.is_file() and inputs_p.is_file():
        try:
            recs = unpack(strings_p.read_bytes(), b"RUINSTR", inputs_p.read_bytes())
            for raw in recs.values():
                if len(raw) >= 9:
                    _st, jlen, zlen = struct.unpack_from("<BII", raw)
                    ja = raw[9 : 9 + jlen].decode("utf8", "ignore")
                    zh = raw[9 + jlen : 9 + jlen + zlen].decode("utf8", "ignore")
                    chars.update(ja)
                    chars.update(zh)
                    usage.update(ja)
                    usage.update(zh)
        except Exception:
            pass

    # Scan RPG_RT.emt MapInfo names if present
    emt_p = Path("work/xml/ja/RPG_RT.emt")
    if emt_p.is_file():
        try:
            import xml.etree.ElementTree as ET
            for mi in ET.parse(emt_p).findall(".//MapInfo"):
                nm = mi.findtext("name") or ""
                chars.update(nm)
                ui.update(nm)
        except Exception:
            pass

    # Scan C++ presentation/platform UI strings
    for folder in (Path("source_engine/presentation"), Path("source_engine/platform/3ds")):
        if folder.is_dir():
            for cpp in folder.glob("*"):
                if cpp.suffix in (".cpp", ".hpp", ".h"):
                    txt = cpp.read_text(encoding="utf8", errors="ignore")
                    for m in re.findall(r'"([^"\\]*(?:\\.[^"\\]*)*)"', txt):
                        chars.update(m)
                        ui.update(m)

    # Keep common story glyphs together. Less frequently drawn name candidates
    # go after them, clustered by syllable to avoid cache churn while typing.
    name_chars = {}
    data = Path("source_engine/presentation/name_pinyin.inc").read_text(encoding="utf8")
    for group in re.findall(r'"([\u4e00-\u9fff]+)"', data):
        for ch in group:
            name_chars.setdefault(ch, len(name_chars))
    # Earlier previews also allowed this glyph in UI text.
    name_chars.setdefault("閲", len(name_chars))
    chars.update(name_chars)
    ui.update("拼音候选字剩余退格删除清空简中名字满换页下一页点击输入常用汉字王李张刘陈杨黄赵吴周小云星月夜风雪龙")

    # Keep printable codepoints >= 0x20 (excluding surrogate/control)
    cps = sorted({ord(c) for c in chars if ord(c) >= 0x20 and not (0xD800 <= ord(c) <= 0xDFFF)})
    # Pack frequently co-rendered glyphs first. Binary search still uses the
    # separately sorted glyph_records, so only atlas page locality changes.
    return sorted(cps, key=lambda cp: (
        chr(cp) not in ui, -usage[chr(cp)], name_chars.get(chr(cp), -1), cp))


def _load_cmap(path: Path) -> set[int]:
    if path.suffix.lower() == ".ttc":
        tf = TTFont(str(path), fontNumber=0, lazy=True)
    else:
        tf = TTFont(str(path), lazy=True)
    cmap = set(tf.getBestCmap().keys())
    tf.close()
    return cmap


def _load_pil_font(path: Path, size: int, wght: int = 500) -> ImageFont.FreeTypeFont:
    f = ImageFont.truetype(str(path), size)
    try:
        axes = f.get_variation_axes()
        if any(a.get("name") == b"Weight" or a.get("tag") == "wght" for a in axes):
            f.set_variation_by_axes([wght])
    except Exception:
        pass
    return f


def main() -> int:
    OUT.mkdir(parents=True, exist_ok=True)
    STAGE.mkdir(parents=True, exist_ok=True)
    identity = (BASE / "inputs.json").read_bytes()

    sans_path = _pick_font(SANS_PATHS)
    serif_path = _pick_font(SERIF_PATHS)
    families = [
        ("sans", sans_path, _load_cmap(sans_path)),
        ("serif", serif_path, _load_cmap(serif_path)),
    ]
    fallbacks = [(p, _load_cmap(p)) for p in FALLBACK_FONTS if p.is_file()]

    cps = _collect_codepoints()
    print(f"[FONT] Baking {len(cps)} unique codepoints across 2 families x {len(SIZES)} sizes ...", flush=True)

    # Pre-verify coverage
    unmapped = []
    for fam_name, _fp, cmap in families:
        for cp in cps:
            if cp not in cmap and not any(cp in fcm for _, fcm in fallbacks):
                unmapped.append((fam_name, cp))
    if unmapped:
        print(f"[WARN] {len(unmapped)} unmapped codepoints (will render box): {unmapped[:10]}")

    pages_meta = []
    size_entries = []
    glyph_records = []  # (fam_idx, size_idx, cp, page_local, x, y, w, h, adv_x64, xoff, yoff)

    stage_pngs = []
    for fam_idx, (fam_name, fpath, fcmap) in enumerate(families):
        for size_idx, px in enumerate(SIZES):
            main_font = _load_pil_font(fpath, px, wght=500)
            fb_fonts = [(ImageFont.truetype(str(fp), px), fcm) for fp, fcm in fallbacks]
            ascent, descent = main_font.getmetrics()
            line_h = max(px + 2, ascent + descent)
            baseline = ascent

            # Shelf-pack all glyphs for (fam_idx, size_idx)
            page_idx = 0
            page_imgs: list[Image.Image] = []

            def new_page():
                im = Image.new("RGBA", (ATLAS_W, ATLAS_H), (255, 255, 255, 0))
                page_imgs.append(im)
                return im

            cur_im = new_page()
            draw = ImageDraw.Draw(cur_im)
            cx, cy, shelf_h = PAD, PAD, 0

            for cp in cps:
                ch = chr(cp)
                use_font = main_font
                if cp not in fcmap:
                    for ff, fcm in fb_fonts:
                        if cp in fcm:
                            use_font = ff
                            break

                # Measure ink bbox in alpha mask
                adv_f = use_font.getlength(ch)
                adv_x64 = max(0, min(65535, int(round(adv_f * 64.0))))

                if cp == 0x20 or cp == 0x3000:
                    glyph_records.append((fam_idx, size_idx, cp, 0, 0, 0, 0, 0, adv_x64, 0, 0))
                    continue

                mask = use_font.getmask(ch, mode="L")
                mw, mh = mask.size
                if mw == 0 or mh == 0:
                    glyph_records.append((fam_idx, size_idx, cp, 0, 0, 0, 0, 0, adv_x64, 0, 0))
                    continue

                # Compute offset relative to line_top using getbbox
                try:
                    bbox = use_font.getbbox(ch, anchor="ls")  # relative to baseline
                    xoff = max(-127, min(127, int(bbox[0])))
                    yoff = max(-127, min(127, int(baseline + bbox[1])))
                except Exception:
                    xoff, yoff = 0, 0

                if cx + mw + PAD > ATLAS_W:
                    cx = PAD
                    cy += shelf_h + PAD
                    shelf_h = 0
                if cy + mh + PAD > ATLAS_H:
                    page_idx += 1
                    cur_im = new_page()
                    draw = ImageDraw.Draw(cur_im)
                    cx, cy, shelf_h = PAD, PAD, 0

                # Sharpen alpha slightly and paste into white-RGB + alpha cell
                alpha_im = Image.frombytes("L", (mw, mh), bytes(mask))
                alpha_im = alpha_im.point(lambda a: min(255, int((a / 255.0) ** 0.85 * 255)))
                white = Image.new("RGB", (mw, mh), (255, 255, 255))
                cell = Image.merge("RGBA", (*white.split(), alpha_im))
                cur_im.paste(cell, (cx, cy))

                glyph_records.append(
                    (fam_idx, size_idx, cp, page_idx, cx, cy, mw, mh, adv_x64, xoff, yoff)
                )
                cx += mw + PAD
                shelf_h = max(shelf_h, mh)

            page_start = len(pages_meta)
            for p_local, pim in enumerate(page_imgs):
                stem = f"f{fam_idx}_s{px}_p{p_local}"
                png_p = STAGE / f"{stem}.png"
                pim.save(png_p)
                stage_pngs.append(stem)
                pages_meta.append(
                    {
                        "fam": fam_idx,
                        "size_idx": size_idx,
                        "px": px,
                        "page_local": p_local,
                        "t3x_file": f"{stem}.t3x",
                    }
                )
            size_entries.append((fam_idx, px, line_h, baseline, page_start, len(page_imgs)))

    # Compile all staged PNGs -> compressed A8 .t3x via Docker tex3ds
    for old in OUT.glob("*.t3x"):
        old.unlink()
    for old in STAGE.glob("*.png"):
        if old.stem not in set(stage_pngs):
            old.unlink()

    print(f"[FONT] Compiling {len(stage_pngs)} A8 atlas pages via Docker tex3ds ...", flush=True)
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
            str(STAGE.resolve()) + ":/in_png:ro",
            "-v",
            str(OUT.resolve()) + ":/out_t3x",
            "devkitpro/devkitarm:latest",
            "bash",
            "-ec",
            'for p in /in_png/*.png; do b=$(basename "$p" .png); tex3ds -f a8 -z auto -o "/out_t3x/${b}.t3x" "$p"; done',
        ],
        check=True,
    )

    total_t3x_bytes = 0
    for pm in pages_meta:
        tp = OUT / pm["t3x_file"]
        raw = tp.read_bytes()
        if len(raw) < 8:
            raise ValueError(f"Empty font t3x: {tp}")
        pm["bytes"] = len(raw)
        pm["sha256"] = sha256(raw).hexdigest()
        total_t3x_bytes += len(raw)

    # Sort glyph records strictly by (fam_idx, size_idx, codepoint) for binary search
    glyph_records.sort(key=lambda g: (g[0], g[1], g[2]))

    bin_tbl = bytearray()
    bin_tbl.extend(struct.pack("<II", len(size_entries), len(glyph_records)))
    for fam_idx, px, lh, bl, pstart, pcount in size_entries:
        bin_tbl.extend(struct.pack("<BBBBHH", fam_idx, px, lh, bl, pstart, pcount))
    for fam_idx, size_idx, cp, page_local, cx, cy, mw, mh, adv_x64, xoff, yoff in glyph_records:
        bin_tbl.extend(
            struct.pack(
                "<IBBBBHHHHHbb",
                cp,
                fam_idx,
                size_idx,
                page_local,
                0,
                cx,
                cy,
                mw,
                mh,
                adv_x64,
                xoff,
                yoff,
            )
        )

    meta = {
        "format": "RUINFNT-A8-ATLAS",
        "glyph_count": len(cps),
        "missing_glyphs": len(unmapped),
        "families": [f[0] for f in families],
        "sizes": SIZES,
        "pages": pages_meta,
    }
    records = {
        1: json.dumps(meta, sort_keys=True, ensure_ascii=False).encode("utf8"),
        2: bytes(bin_tbl),
    }
    data = pack(b"RUINFNT", identity, records)
    if unpack(data, b"RUINFNT", identity) != records:
        raise ValueError("RUINFNT readback mismatch")

    out = OUT / "font.bin"
    out.write_bytes(data)
    print(
        f"[FONT_DONE] {out} ({len(data)}B) | pages={len(pages_meta)} t3x_bytes={total_t3x_bytes} "
        f"| codepoints={len(cps)} missing={len(unmapped)} sha256={sha256(data).hexdigest()[:16]}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
