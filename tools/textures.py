import io, struct, zlib
from PIL import Image

MAX = 4096
TRANS = bytes([0]) + bytes([255]) * 255
PNG = b"\x89PNG\r\n\x1a\n"


def _size(w, h):
    if not (1 <= w <= MAX and 1 <= h <= MAX):
        raise ValueError("bad size")
    return w, h


def _rgba(pal, raw, w, h, transparent):
    if len(pal) != 768 or len(raw) != w * h:
        raise ValueError("bad data")
    p = Image.frombytes("P", (w, h), raw)
    p.putpalette(list(pal))
    out = p.convert("RGBA")
    if transparent:
        out.putalpha(Image.frombytes("L", (w, h), raw.translate(TRANS)))
    return out


def _xyz(data):
    if len(data) < 8:
        raise ValueError("short XYZ1")
    magic, w, h = struct.unpack_from("<4sHH", data)
    if magic != b"XYZ1":
        raise ValueError("bad magic")
    w, h = _size(w, h)
    need = 768 + w * h
    d = zlib.decompressobj()
    try:
        out = d.decompress(data[8:], need + 1)
    except zlib.error as e:
        raise ValueError("bad zlib") from e
    if len(out) != need or not d.eof or d.unconsumed_tail or d.unused_data:
        raise ValueError("bad stream")
    return out[:768], out[768:], w, h


def read(data: bytes, transparent: bool) -> Image.Image:
    if data.startswith(b"XYZ1"):
        return _rgba(*_xyz(data), transparent)
    if not data.startswith(PNG):
        raise ValueError("bad format")
    if len(data) < 26 or data[12:16] != b"IHDR" or data[25] != 3:
        raise ValueError("not indexed PNG")
    _size(*struct.unpack_from(">II", data, 16))
    try:
        im = Image.open(io.BytesIO(data))
        if im.format != "PNG" or im.mode != "P":
            raise ValueError("not indexed PNG")
        w, h = _size(*im.size)
        im.load()
        pal = im.getpalette("RGB")
        raw = im.tobytes()
    except (OSError, SyntaxError, Image.DecompressionBombError) as e:
        raise ValueError("bad PNG") from e
    if pal is None or len(pal) > 768 or len(pal) % 3:
        raise ValueError("bad palette")
    return _rgba((pal + [0] * 768)[:768], raw, w, h, transparent)
