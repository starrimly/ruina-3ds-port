import struct
from xml.etree.ElementTree import Element

_U32 = struct.Struct("<I")
_NULL = 0xFFFFFFFF
_MAX = 0xFFFFFFFE
_DEPTH = 128


def _put(out, s, nullable=False):
    if s is None:
        if not nullable:
            raise TypeError("unexpected null")
        out += _U32.pack(_NULL)
    else:
        if not isinstance(s, str):
            raise TypeError("expected str")
        b = s.encode("utf-8")
        if len(b) > _MAX:
            raise ValueError("string too long")
        out += _U32.pack(len(b))
        out += b


def _encode(el, out, depth):
    if not isinstance(el, Element):
        raise TypeError("expected Element")
    if depth > _DEPTH:
        raise ValueError("depth exceeded")
    if not isinstance(el.tag, str) or not el.tag:
        raise ValueError("invalid tag")
    _put(out, el.tag)
    items = sorted(el.attrib.items())
    out += _U32.pack(len(items))
    for k, v in items:
        _put(out, k)
        _put(out, v)
    _put(out, el.text, True)
    _put(out, el.tail, True)
    kids = list(el)
    out += _U32.pack(len(kids))
    for child in kids:
        _encode(child, out, depth + 1)


def encode(root: Element) -> bytes:
    out = bytearray()
    _encode(root, out, 1)
    return bytes(out)


def decode(data: bytes) -> Element:
    if not isinstance(data, (bytes, bytearray, memoryview)):
        raise TypeError("data must be bytes-like")
    data = bytes(data)
    n = len(data)
    pos = 0

    def take(k):
        nonlocal pos
        if k < 0 or k > n - pos:
            raise ValueError("truncated")
        b = data[pos : pos + k]
        pos += k
        return b

    def u32():
        return _U32.unpack(take(4))[0]

    def string(nullable=False):
        k = u32()
        if k == _NULL:
            if not nullable:
                raise ValueError("unexpected null")
            return None
        if k > _MAX:
            raise ValueError("bad length")
        return take(k).decode("utf-8")

    def node(depth):
        if depth > _DEPTH:
            raise ValueError("depth exceeded")
        tag = string()
        if not tag:
            raise ValueError("empty tag")
        ac = u32()
        if ac > (n - pos) // 8:
            raise ValueError("truncated")
        attrs = {}
        for _ in range(ac):
            k = string()
            v = string()
            if k in attrs:
                raise ValueError("duplicate attribute")
            attrs[k] = v
        text = string(True)
        tail = string(True)
        cc = u32()
        if cc > (n - pos) // 20:
            raise ValueError("truncated")
        el = Element(tag, attrs)
        el.text = text
        el.tail = tail
        for _ in range(cc):
            el.append(node(depth + 1))
        return el

    root = node(1)
    if pos != n:
        raise ValueError("trailing data")
    return root
