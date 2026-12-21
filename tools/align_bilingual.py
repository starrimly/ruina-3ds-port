"""Prepare Japanese message and choice drafts. No previous translation inputs."""
import json
import re
from hashlib import sha256
from pathlib import Path
from bake_events import BASE, decode, unpack

CONTROL = re.compile(r'\\(?:[A-Za-z](?:\[(?:\d+|\\[Vv]\[\d+\])\])?|.)|[¥￥][A-Za-z]|%[sd]|\$[A-Za-z]|\]\]|\[\[|\n|\t')
LOCKS = dict(zip('ホルム ひばり亭 パリス ネル ラバン キレハ シーフォン テレージャ アルソン エンダ フラン メロダーク チュナ TTEXP'.split(),
                 '霍尔姆 云雀亭 帕里斯 妮露 拉邦 琪莉雅 希冯 泰蕾莎 艾尔森 艾妲 芙兰 梅罗达克 秋娜 TTEXP'.split()))


def protect(text):
    controls = []
    def replace(m):
        controls.append(m.group())
        return f'[[T{len(controls)-1:02d}]]'
    return CONTROL.sub(replace,text), controls


def units(key, seq):
    stack = []
    for i,(code,depth,text,args) in enumerate(seq):
        if code == 10140:
            stack.append([i,None])
            continue
        elif code == 20141:
            stack.pop()
            continue
        elif code == 20140:
            stack[-1][1] = args[0]
            if args[0] == 4:
                continue
        elif code == 10110:
            j = i+1
            while j < len(seq) and seq[j][:2] == (20110,depth):
                text += '\n'+seq[j][2]
                j += 1
        else:
            continue
        ja, controls = protect(text)
        if not CONTROL.sub('',text).strip():
            continue
        branch = '/'.join(f'{a}.{b}' for a,b in stack) or None
        kind = 'choice' if code == 20140 else 'message'
        yield dict(unit_id=re.sub(r'[\[\]]','_',key)+f'.c{i}',branch=branch,kind=kind,
                   ja=ja,ja_hash=sha256(ja.encode()).hexdigest(),controls=controls,
                   required=[v for k,v in LOCKS.items() if re.search(r"(?<![ァ-ヶー])"+k+r"(?![ァ-ヶー])",text)],index=i)


def lines(items):
    return ''.join(json.dumps(x,ensure_ascii=False,separators=(',',':'))+'\n' for x in items).encode()


def prepare():
    ids = json.loads((BASE/'pages.json').read_bytes())
    records = unpack((BASE/'pages.bin').read_bytes(),b'RUEVENT',(BASE/'inputs.json').read_bytes())
    all_units = []
    for key,rid in ids.items():
        if rid not in records:
            continue
        seq = decode(records[rid])
        group = list(units(key,seq))
        all_units.extend(group)
    if len(set(x['unit_id'] for x in all_units)) != len(all_units):
        raise ValueError('duplicate unit')
    (BASE/'event_units.jsonl').write_bytes(lines(all_units))
    print('candidate event units',len(all_units))


if __name__ == '__main__':
    prepare()
