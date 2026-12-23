"""Pack original float synth renders as seekable 20 ms CBR Opus packets."""
import ctypes as c
import json
import os
import struct
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
from pathlib import Path

import numpy as np

from bake_audio import BASE, MIDI_WAV_DIR, runtime_tracks

RATE, CHANNELS, FRAME, STRIDE = 24000, 2, 480, 220
HEADER = struct.Struct("<8sHHIIIII32s")
OUT = BASE / "opus"


def codec():
    lib = c.CDLL(os.environ["RUINA_OPUS"])
    lib.opus_encoder_create.restype = c.c_void_p
    lib.opus_get_version_string.restype = c.c_char_p
    return lib


def render(path, frames):
    data = path.read_bytes()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError(path)
    pos, fmt = 12, None
    while pos + 8 <= len(data):
        tag, length = struct.unpack_from("<4sI", data, pos)
        pos += 8
        if tag == b"fmt ":
            fmt = struct.unpack_from("<HHIIHH", data, pos)
        if tag == b"data":
            if fmt != (3, 2, RATE, RATE*8, 8, 32) or length < frames*8:
                raise ValueError((path, fmt, length))
            x = np.frombuffer(data, "<f4", frames*2, pos).copy()
            if not np.isfinite(x).all() or np.max(np.abs(x)) < .0002:
                raise ValueError(path)
            # Same continuous peak limiter as audio_encode.cpp.
            high = np.abs(x) > .65
            a = np.abs(x[high]) - .65
            x[high] = np.copysign(.65 + .20*a/(.20+a), x[high])
            return x
        pos += length + (length & 1)
    raise ValueError(path)


def encode(lib, src, entry, identity):
    err, delay = c.c_int(), c.c_int()
    # Restricted low delay (CELT only), no variable packet sizes.
    enc = c.c_void_p(lib.opus_encoder_create(RATE, CHANNELS, 2051, c.byref(err)))
    if not enc.value or err.value:
        raise RuntimeError(err.value)
    try:
        for req, value in [(4002, STRIDE*400), (4006, 0), (4027, c.byref(delay))]:
            if lib.opus_encoder_ctl(enc, req, value):
                raise RuntimeError(req)
        if not 0 <= delay.value < FRAME:
            raise ValueError(delay.value)
        frames = entry["frames"]
        pcm = np.pad(render(src, frames), (0, 2*(FRAME+delay.value)))
        out = bytearray(HEADER.pack(b"RUINAUD", 3, HEADER.size, entry["loopStartFrame"],
                                    frames, entry["oneShot"], delay.value, STRIDE, identity))
        packet = c.create_string_buffer(STRIDE)
        for start in range(0, frames+delay.value, FRAME):
            ptr = c.c_void_p(pcm.ctypes.data + start*8)
            if lib.opus_encode_float(enc, ptr, FRAME, packet, STRIDE) != STRIDE:
                raise RuntimeError((src, start))
            out.extend(packet.raw)
        return bytes(out)
    finally:
        lib.opus_encoder_destroy(enc)


def load_compact(manifest, root=OUT):
    """Bind every compressed replacement to its original timeline and input."""
    table = json.loads((root / "index.json").read_bytes())
    identity = (BASE / "identity.bin").read_bytes()
    result = {}
    for path, entry in manifest.items():
        if entry["source_format"] != "mid":
            result[path] = entry
            continue
        info = table[path]
        data = (root / info["file"]).read_bytes()
        magic, v, size, start, end, once, delay, stride, key = HEADER.unpack_from(data)
        if (magic != b"RUINAUD\0" or v != 3 or size != HEADER.size or key != identity or
                (start, end, once) != (entry["loopStartFrame"], entry["frames"], entry["oneShot"]) or
                stride != STRIDE or delay >= FRAME or entry["sample_rate"] != RATE or
                entry["channels"] != CHANNELS or info["source"] != entry["sha256"] or
                len(data) != size + stride*((end + delay + FRAME-1)//FRAME) or
                sha256(data).hexdigest() != info["sha256"]):
            raise ValueError(path)
        result[path] = dict(entry, ima_file=info["file"], sha256=info["sha256"],
                            bytes=len(data), codec="opus")
    return result


def main():
    lib = codec()
    inputs = json.loads((BASE / "inputs.json").read_bytes())
    identity = (BASE / "identity.bin").read_bytes()
    manifest = runtime_tracks(BASE, Path("source_engine"), json.loads((BASE/"audio/manifest.json").read_bytes()))
    OUT.mkdir(exist_ok=True)

    def one(path):
        src = MIDI_WAV_DIR / (inputs[path]["sha256"][:20] + "_24000_f32.wav")
        entry = manifest[path]
        data = encode(lib, src, entry, identity)
        digest = sha256(data).hexdigest()
        name = digest[:20] + ".rop"
        (OUT / name).write_bytes(data)
        print(path, len(data), flush=True)
        return path, dict(file=name, source=entry["sha256"], sha256=digest,
                          wav=sha256(src.read_bytes()).hexdigest(),
                          encoder=lib.opus_get_version_string().decode())

    with ThreadPoolExecutor(max_workers=4) as pool:
        index = dict(pool.map(one, [p for p, e in manifest.items() if e["source_format"] == "mid"]))
    (OUT / "index.json").write_text(json.dumps(index, ensure_ascii=False, indent=2), encoding="utf8")
    result = load_compact(manifest)
    print(len(index), "Opus tracks,", sum(e["bytes"] for e in result.values()), "total audio bytes")


if __name__ == "__main__":
    main()
