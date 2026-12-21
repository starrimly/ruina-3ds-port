"""Build a private PC test data set from the original Japanese edition."""
from pathlib import Path
import os
import shutil
import subprocess
import sys

base = Path("work/bake")
base.mkdir(exist_ok=True, parents=True)
(base/"inspect").mkdir(exist_ok=True)
xml = Path("work/xml/ja")
xml.mkdir(exist_ok=True, parents=True)
source = Path("work/ja/Ruina121/game")
files = [p for p in source.iterdir() if p.suffix.lower() in {".lmu", ".lmt", ".ldb"}]
if len(files) != 73:
    raise ValueError("Expected 73 Japanese LCF files")
for path in files:
    shutil.copyfile(path, xml/path.name)
subprocess.run([str(Path("work/lcf2xml.exe").resolve()), "--2k", "--encoding", "932",
                *sorted(p.name for p in files)], cwd=xml, check=True)
for key in ("inputs", "pages"):
    shutil.copyfile("tools/"+key+"-121.json", base/(key+".json"))
for name in ("gen_event_media", "gen_battle_items", "gen_field_items", "gen_field_skills",
             "bake_events", "bake_boot", "bake_database", "bake_maps", "compile_zh"):
    subprocess.run([sys.executable, "-B", "-X", "utf8", "tools/"+name+".py"], check=True)
