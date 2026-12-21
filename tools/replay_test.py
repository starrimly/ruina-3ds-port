"""Drive the native PC build with semantic inputs only."""

from pathlib import Path
import itertools
import json
import subprocess
import tempfile
import sys

ROOT = Path("work/bake")
EXE = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "replay.exe"


def play(inputs, folder=ROOT, fail=False):
    proc = subprocess.run(
        [EXE, folder],
        input="".join(x + "\n" for x in inputs),
        text=True,
        encoding="utf8",
        capture_output=True,
        timeout=20,
    )
    if fail:
        if proc.returncode != 1 or not proc.stderr:
            raise ValueError("bad archive accepted")
        return proc.stderr.strip()
    if proc.returncode:
        raise ValueError((inputs, proc.stderr, proc.stdout[-300:]))
    return [
        dict(zip(line.split()[::2], line.split()[1::2]))
        for line in proc.stdout.splitlines()
        if line.startswith("tick ")
    ]


def route(origin, sex, face, variant):
    actions = [
        "A",
        str(origin),
        "A",
        str(sex),
        "A",
        str(face),
        "A",
        "0",
        "A",
        "name 旅人",
    ]
    actions += ["A"] * 15 + ["0"] + ["A"] * 6 + ["r", "d", "A", "A", "A", "A", "A", "A"]
    if variant:
        actions = ["L+A", "stale"] + actions[:1] + ["L", "stale", "L+A"] + actions[1:]
    trace = play(actions)
    last = trace[-1]
    expected = str([3, 1, 2, 4][origin])
    if (last["map"], last["pos"], last["v2"], last["party"], last["sex"]) != (
        "23",
        "16,13",
        expected,
        expected,
        str(1 - sex),
    ):
        raise ValueError((actions, last))
    if not any(t["page"] == "1293" for t in trace) or last["page"] != "1294":
        raise ValueError(("page transition", actions, last))
    return trace


def main():
    count = 0
    for origin, sex, face in itertools.product(range(4), range(2), range(4)):
        a = route(origin, sex, face, False)
        b = route(origin, sex, face, True)
        for trace in [a, b]:
            for t in trace:
                del t["lang"], t["tick"]
        if a != [b[0], b[3], *b[7:]]:
            raise ValueError(("input drift", origin, sex, face))
        count += 1
    if play(["A", "B"])[-1]["wait"] != "6":
        raise ValueError("cancel to title")
    if play(["A", "0", "A", "B"])[-1]["pc"] != "29":
        raise ValueError("cancel to origin")
    if play(["A", "0", "A", "0", "A", "0", "A", "1"])[-1]["pc"] != "77":
        raise ValueError("face retry")
    faults = []
    with tempfile.TemporaryDirectory(dir=ROOT) as tmp:
        folder = Path(tmp)
        for file in ("identity.bin", "boot.bin", "pages.bin"):
            (folder / file).write_bytes((ROOT / file).read_bytes())
        actions = (
            ["A", "0", "A", "0", "A", "0", "A", "0", "A", "A"]
            + ["A"] * 15
            + ["0"]
            + ["A"] * 6
            + ["idle"] * 10
        )
        trace = play(actions + ["S5", "S5", "S5", "r", "R5"], folder)
        saves = sorted((folder / "saves").glob("*.ruin"))
        if (
            len(saves) != 2
            or trace[-2]["pos"] != "16,12"
            or trace[-1]["pos"] != "15,12"
        ):
            raise ValueError("disk restore")
        if int.from_bytes(saves[1].read_bytes()[16:20], "little") != 3:
            raise ValueError("generation replacement")
        for file in ("identity.bin", "boot.bin", "pages.bin"):
            orig = (ROOT / file).read_bytes()
            for bad in (orig[:31], orig[:-1] + bytes([orig[-1] ^ 1])):
                (folder / file).write_bytes(bad)
                faults.append(play([], folder, True))
            (folder / file).write_bytes(orig)
    result = dict(routes=count, display_variants=count, cancels=3, faults=faults)
    print(result)
    (ROOT / "replay-check.json").write_text(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
