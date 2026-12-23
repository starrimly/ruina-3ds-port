"""Stage a self-contained RomFS for a local 3DSX build."""
from pathlib import Path
from hashlib import sha256
import shutil
import json

base = Path('work/bake')
out = Path('baked_romfs')
if out.exists() and any(out.iterdir()):
    raise SystemExit("Move the previous baked_romfs directory aside before rebuilding.")
paths = ["boot.bin", "identity.bin", "pages.bin", "ruina.strings",
         "font/font.bin", "tex/tex_index.bin", "audio/audio_index.bin"]
for folder, pattern in [('font', '*.t3x'), ('tex', '*.t3x')]:
    files = sorted((base / folder).glob(pattern))
    if not files:
        raise FileNotFoundError(folder)
    paths.extend(p.relative_to(base).as_posix() for p in files)
from bake_audio import runtime_tracks, write_audio_index
from compact_music import load_compact
tracks = runtime_tracks(base, Path("source_engine"), json.loads((base/"audio/manifest.json").read_bytes()))
tracks = load_compact(tracks)
index = base / "runtime_audio_index.bin"
write_audio_index(list(tracks.values()), index)
sources = {"audio/audio_index.bin": index}
for entry in tracks.values():
    name = entry["ima_file"]
    sources["audio/" + name] = base / ("opus" if entry.get("codec") == "opus" else "audio") / name
from bake_textures import _write_tex_index
textures = json.loads((base / "tex/manifest.json").read_bytes())
leaf = Path("assets_native/battle_paper.t3x")
textures["native/battle_paper"] = dict(logic_key="native/battle_paper", t3x_file=leaf.name,
                                       size=[320, 240], alpha_candidate=False)
sources["tex/tex_index.bin"] = base / "runtime_tex_index.bin"
_write_tex_index(list(textures.values()), sources["tex/tex_index.bin"])
sources["tex/" + leaf.name] = leaf
paths.extend(name for name in sources if name not in paths)
manifest = {}
for name in paths:
    dest = name.removeprefix("inspect/")
    target = out / dest
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(sources.get(name, base / name), target)
    manifest[dest] = dict(bytes=target.stat().st_size, sha256=sha256(target.read_bytes()).hexdigest())
(out / "manifest.json").write_text(json.dumps(dict(schema=2, files=manifest), indent=2), encoding="utf8")
print(len(manifest), "RomFS files")
