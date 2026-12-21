"""Read-only P0 cross-check. Report JA choice keys, never dialogue or old translations."""
from collections import Counter
from pathlib import Path
import hashlib
import json
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1] / "work" / "xml" / "ja"


def groups(node, path):
    if node.get("id") is not None:
        path += "." + node.tag + "[" + node.get("id") + "]"
    for i, child in enumerate(node):
        if child.tag == "EventCommand":
            if i == 0:
                yield path, node.findall("EventCommand")
            else:
                raise ValueError(f"{path}: unexpected mixed command list")
            return
        yield from groups(child, path)


def inspect_group(path, commands, totals, literals):
    stack = []
    for i, cmd in enumerate(commands):
        code = int(cmd.findtext("code"))
        if code not in (10140, 20140, 20141):
            continue
        depth = int(cmd.findtext("indent"))
        label = cmd.findtext("string", "")
        position = f"{path}.command[{i}]"
        if code == 10140:
            if stack and depth <= stack[-1]["depth"]:
                raise ValueError(f"{position}: bad nesting")
            stack.append(dict(depth=depth, key=position, text=label, labels=[], cancel=False))
            totals["headers"] += 1
            continue
        if not stack or depth != stack[-1]["depth"]:
            raise ValueError(f"{position}: no matching header")
        current = stack[-1]
        if code == 20141:
            stack.pop()
            if not current["labels"] or "/".join(current["labels"]) != current["text"]:
                raise ValueError(f"{position}: failed to reconstruct {current['key']}")
            totals["round_trips"] += 1
            continue
        branch = int(cmd.findtext("parameters"))
        if current["cancel"]:
            raise ValueError(f"{position}: label after cancel")
        if branch == 4:
            if label:
                raise ValueError(f"{position}: nonempty cancel")
            totals["cancel_handlers"] += 1
            current["cancel"] = True
        elif branch == len(current["labels"]) and 0 <= branch < 4:
            current["labels"].append(label)
            totals["choice_labels"] += 1
            if "/" in label:
                literals.append({"header": current["key"], "label": position, "branch": branch})
        else:
            raise ValueError(f"{position}: unexpected branch index {branch}")
    if stack:
        raise ValueError(f"{path}: unclosed choice")


def main():
    inputs = [ROOT / "RPG_RT.edb", *sorted(ROOT.glob("Map*.emu"))]
    if len(inputs) != 72:
        raise ValueError("Expected JA database and 71 map exports from P0")
    totals, literals = Counter(), []
    fingerprint = hashlib.sha256()
    for file in inputs:
        data = file.read_bytes()
        fingerprint.update(file.name.encode("ascii") + b"\0" + hashlib.sha256(data).digest())
        root = ET.fromstring(data)
        before = totals["headers"]
        for path, commands in groups(root, file.stem):
            inspect_group(path, commands, totals, literals)
        actual = sum(c.findtext("code") == "10140" for c in root.iter("EventCommand"))
        if totals["headers"] - before != actual:
            raise ValueError(f"{file.name}: unvisited choice")
    if not totals["headers"] or totals["headers"] != totals["round_trips"]:
        raise ValueError("Incomplete audit")
    print(json.dumps({"scope": "JA 1.21 static choices, zero-based command and branch",
                      "input_sha256": fingerprint.hexdigest(),
                      "counts": totals, "literal_slashes": literals}, indent=2))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ET.ParseError, ValueError, TypeError) as exc:
        sys.exit(f"Choice audit failed: {exc}")
