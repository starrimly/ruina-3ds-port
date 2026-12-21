"""Check each local source against the 1.21 asset index before compilation."""
from pathlib import Path
from hashlib import sha256
import json


def snapshot():
    data = json.loads(Path("tools/inputs-121.json").read_bytes())
    for key, meta in data.items():
        if not key.startswith("work/") or ".." in Path(key).parts:
            raise ValueError(key)
        if sha256(Path(key).read_bytes()).hexdigest() != meta["sha256"]:
            raise ValueError("Mismatched input " + key)
    return data


def verify(old, new):
    if old != new:
        raise ValueError("Changed build inputs")
