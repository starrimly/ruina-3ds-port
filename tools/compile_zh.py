"""Bind a Chinese-only catalog to Japanese resources supplied locally."""
from hashlib import sha256
from pathlib import Path
import json
import re
import struct
import xml.etree.ElementTree as ET
from content import pack, unpack
from bake_events import decode
from align_bilingual import BASE, LOCKS, CONTROL, prepare, protect
from audit_choice_labels import ROOT
TOKEN = re.compile(r"\[\[T[0-9]{2,}\]\]")
FIELDS = {'Actor':'name title','Skill':'name description using_message1 using_message2',
          'Item':'name description','Enemy':'name','State':'name message_actor message_enemy message_already message_affected message_recovery',
          'Attribute':'name'}


def database():
    tree = ET.parse(ROOT/'RPG_RT.edb')
    for tag in [*FIELDS,'Terms']:
        for obj in tree.iter(tag):
            for child in obj:
                if tag!='Terms' and child.tag not in FIELDS[tag].split():
                    continue
                text = child.text or ''
                if text=='default_term' or not any(c.isalnum() for c in text):
                    continue
                ja, controls = protect(text)
                if not TOKEN.sub('',ja).strip():
                    continue
                yield dict(unit_id=f"DB.{tag}.{obj.get('id','0')}.{child.tag}",
                           ja=ja,controls=controls,branch=None,kind=tag+'.'+child.tag,
                           ja_hash=sha256(ja.encode()).hexdigest(),
                           required=[v for k,v in LOCKS.items() if re.search(r'(?<![ァ-ヶー])'+k+r'(?![ァ-ヶー])',text)])


def extra_names(sources, identity):
    names = set()
    for block in unpack((BASE / "pages.bin").read_bytes(), b"RUEVENT", identity).values():
        for op, _, text, _ in decode(block):
            if op in (10610, 10620) and text and not CONTROL.search(text):
                names.add(text)
    for m in ET.parse(ROOT / "RPG_RT.emt").findall(".//MapInfo"):
        if int(m.attrib["id"]) in {*range(3, 13), *range(23, 39), *range(44, 50), *range(51, 73)}:
            names.add((m.findtext("name") or "").lstrip("0123456789"))
    names.difference_update(sources.values())
    # CE84 writes ON/OFF to actor slot 28, which is then expanded inside the
    # settings prompt. The other ASCII-only labels are separator dashes.
    names = {s for s in names if s and (not s.isascii() or s in {"ON", "OFF"})}

    return sorted(names)


def main():
    prepare()
    data = json.loads(Path("translations/zh-CN.json").read_bytes())
    identity = (BASE/"inputs.json").read_bytes()
    units = list(database()) + [json.loads(x) for x in (BASE/"event_units.jsonl").read_bytes().splitlines()]
    sources = {}
    for item in sorted(units, key=lambda u: u["unit_id"]):
        sources[item["unit_id"]] = TOKEN.sub(lambda m: item["controls"][int(m[0][3:-2])], item["ja"])
    for n, text in enumerate(extra_names(sources, identity), 1):
        sources[f"Alias.{n}"] = text
    if sources.keys() != data.keys():
        raise ValueError("Catalog IDs differ from the local 1.21 data")
    records = {}
    for i, (key, text) in enumerate(sources.items(), 1):
        line = data[key]
        zh = text if line["zh"] is None else line["zh"]
        if (sha256(text.encode()).hexdigest() != line["sha256"] or not zh.strip()
                or CONTROL.findall(zh) != CONTROL.findall(text) or line["status"] not in (1, 2)):
            raise ValueError(key)
        left, right = text.encode(), zh.encode()
        records[i] = struct.pack("<BII", line["status"], len(left), len(right)) + left + right
    output = pack(b"RUINSTR", identity, records)
    (BASE/"ruina.strings").write_bytes(output)
    print(len(records), sha256(output).hexdigest())


if __name__ == "__main__":
    main()
