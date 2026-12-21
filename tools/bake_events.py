"""Lossless indexed command pages for P1 inspection. Not VM bytecode."""
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import struct
import xml.etree.ElementTree as ET
from audit_choice_labels import groups, inspect_group, ROOT
from content import pack, unpack
from freeze_inputs import snapshot, verify

BASE = Path('work/bake')
ROW = struct.Struct('<IIII')


def encode(commands):
    block = bytearray()
    for c in commands:
        code, indent, text, args = c
        raw = text.encode()
        block.extend(ROW.pack(code, indent, len(raw), len(args)))
        block.extend(raw)
        block.extend(struct.pack(f'<{len(args)}i', *args))
    return bytes(block)


def decode(block):
    i = 0
    result = []
    while i < len(block):
        code, depth, n, m = ROW.unpack_from(block, i)
        i += ROW.size
        if i+n+4*m > len(block):
            raise ValueError('truncated command')
        text = block[i:i+n].decode()
        i += n
        args = struct.unpack_from(f'<{m}i',block,i)
        i += 4*m
        result.append((code,depth,text,args))
    return result


def build():
    identity = (BASE/'inputs.json').read_bytes()
    verify(json.loads(identity),snapshot())
    registry = BASE/'pages.json'
    ids = json.loads(registry.read_bytes()) if registry.exists() else {}
    if len(set(ids.values())) != len(ids):
        raise ValueError('duplicate ID')
    next_id = max(ids.values(),default=0)+1
    records = {}
    totals, literals = Counter(), []
    count = 0
    for path in sorted(ROOT.glob('*.e??')):
        root = ET.parse(path).getroot()
        for key, cmds in groups(root,path.stem):
            inspect_group(key,cmds,totals,literals)
            if key not in ids:
                ids[key] = next_id
                next_id += 1
            if ids[key] in records:
                raise ValueError(key)
            seq = [(int(c.findtext('code')),int(c.findtext('indent')),c.findtext('string',''),
                    tuple(map(int,c.findtext('parameters','').split()))) for c in cmds]
            records[ids[key]] = encode(seq)
            if decode(records[ids[key]]) != seq:
                raise ValueError(key)
            count += len(seq)
    if totals['round_trips'] != 1513 or len(literals) != 3:
        raise ValueError(totals)
    data = pack(b'RUEVENT',identity,records)
    if unpack(data,b'RUEVENT',identity) != records:
        raise ValueError('readback')
    registry.write_bytes(json.dumps(ids,sort_keys=True).encode())
    (BASE/'pages.bin').write_bytes(data)
    print(len(records),count,totals,sha256(data).hexdigest())


if __name__ == '__main__':
    build()
