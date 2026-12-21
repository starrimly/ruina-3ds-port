"""P1 lossless database/map candidates, independent from the runtime projection."""

from pathlib import Path
import xml.etree.ElementTree as ET
from hashlib import sha256
from tree_codec import encode, decode
from content import pack, unpack
from bake_events import ROOT, BASE
import json


def compare(a, b):
    if (a.tag, a.attrib, a.text, a.tail, len(a)) != (
        b.tag,
        b.attrib,
        b.text,
        b.tail,
        len(b),
    ):
        raise ValueError(a.tag)
    for x, y in zip(a, b):
        compare(x, y)


def bake(output, magic, sources):
    identity = (BASE / "inputs.json").read_bytes()
    inputs = json.loads(identity)
    records = {}
    for rid, path in sources.items():
        if (
            sha256(path.read_bytes()).hexdigest()
            != inputs[path.relative_to(Path.cwd()).as_posix()]["sha256"]
        ):
            raise ValueError(path)
        tree = ET.parse(path).getroot()
        if path.suffix == ".emu":
            m = tree.find("Map")
            n = int(m.findtext("width")) * int(m.findtext("height"))
            for layer in ("lower_layer", "upper_layer"):
                if len(m.findtext(layer).split()) != n:
                    raise ValueError((path, layer))
        records[rid] = encode(tree)
    data = pack(magic, identity, records)
    reread = unpack(data, magic, identity)
    if reread.keys() != sources.keys():
        raise ValueError("missing record")
    for rid, path in sources.items():
        compare(ET.parse(path).getroot(), decode(reread[rid]))
    output.parent.mkdir(exist_ok=True, parents=True)
    output.write_bytes(data)
    print(output, len(records), len(data), sha256(data).hexdigest())


if __name__ == "__main__":
    bake(BASE / "inspect/ruina.db", b"RUINDB", {1: ROOT / "RPG_RT.edb"})
