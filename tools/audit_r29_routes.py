"""Audit complete R29 traces from story_route. No game files or saves are changed."""
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import re
import sys

ORIGINS = {"knight": 1, "outlaw": 2, "sage": 3, "temple": 4}


def audit(root, name):
    route = (Path("tests/routes/r29") / (name + "_natural.txt")).read_bytes()
    tokens = " ".join(line.split("#")[0] for line in route.decode().splitlines()).split()
    assert not any(t.startswith("*") for t in tokens), name
    assert tokens.count("RELOAD") == 1
    assert re.fullmatch(r"=40 V155,(\d+) V308,10 K5 =1 V26,\d+ V42,1 F1080,0 0 RELOAD "
                        r"1 0 0 =2 V42,1 V26,\d+ F1080,0", " ".join(tokens[-17:])), name
    inputs, troops, rounds, battles = [], [], Counter(), []
    levels, total, wins = {}, 0, 0
    with (root / (name + ".log")).open(encoding="utf8") as trace:
        for line in trace:
            if line.startswith("# "):
                token = line.split()[1]
                inputs.append(token)
                battles.append(len(troops))
                if token == "=40":
                    assert " m40 " in line
                    wins, total = map(int, re.search(r" b(\d+)/(\d+) ", line).groups())
                    levels = dict((int(i), int(lv)) for i, lv in re.findall(r" (\d+)L(\d+)\(", line))
                if token == "e7":
                    assert " m3 " not in line, "debug event"
            elif line.startswith("encounter "):
                _, index, _, troop, *_ = line.split()
                assert int(index) == len(troops) + 1
                troops.append(int(troop))
            elif line.startswith("round "):
                _, battle, troop, turn, *_ = line.split()
                assert int(battle) == len(troops) and int(troop) == troops[-1]
                rounds[int(battle)] += 1
                assert rounds[int(battle)] == int(turn)
    assert inputs == tokens and len(troops) == total and troops[-1] == 180
    assert rounds[total] == int(tokens[-16].split(",")[1])
    assert ORIGINS[name] in levels
    # A rest or forging loop is legitimate. Flag short repeated sequences
    # that actually add encounters, independently of the input macro check.
    for width in range(3, 23):
        for start in range(len(inputs) - width * 3 + 1):
            end = start + width * 3
            if inputs[start].startswith("C") or battles[end - 1] == battles[start]:
                continue
            if inputs[start:start + width] * 3 == inputs[start:end]:
                raise ValueError(f"{name} repeated encounter loop at {start + 1}")
    return dict(route_sha256=sha256(route).hexdigest(), inputs=len(tokens), encounters=total,
                wins=wins, rounds=sum(rounds.values()), final_rounds=rounds[total],
                levels=levels, most_common=Counter(troops).most_common(5),
                encounter_order=troops)


if __name__ == "__main__":
    folder = Path(sys.argv[1])
    print(json.dumps({key: audit(folder, key) for key in sys.argv[2:] or ORIGINS}, indent=2))
