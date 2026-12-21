"""Stage a self-contained RomFS for a local 3DSX build."""
from pathlib import Path
from hashlib import sha256
import shutil
import json

base = Path('work/bake')
out = Path('baked_romfs')
if out.exists() and any(out.iterdir()):
    raise SystemExit("Move the previous baked_romfs directory aside before rebuilding.")
paths = ["boot.bin", "identity.bin", "pages.bin", "ruina.strings", "inspect/ruina.db",
         "inspect/ruina.maps", "font/font.bin", "tex/tex_index.bin", "audio/audio_index.bin"]
for folder, pattern in [('font', '*.t3x'), ('tex', '*.t3x'), ('audio', '*.ima')]:
    files = sorted((base / folder).glob(pattern))
    if not files:
        raise FileNotFoundError(folder)
    paths.extend(p.relative_to(base).as_posix() for p in files)
manifest = {}
for name in paths:
    dest = name.removeprefix("inspect/")
    target = out / dest
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(base / name, target)
    manifest[dest] = dict(bytes=target.stat().st_size, sha256=sha256(target.read_bytes()).hexdigest())
(out / "manifest.json").write_text(json.dumps(dict(schema=2, files=manifest), indent=2), encoding="utf8")
print(len(manifest), "RomFS files")
