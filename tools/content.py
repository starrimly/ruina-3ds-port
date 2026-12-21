import hashlib
import struct
import zlib

_HEADER = struct.Struct("<8sHHIIIII")
_DIR = struct.Struct("<5I")
_INDEX = struct.Struct("<III")
_MAX = 0xFFFFFFFF


def _magic8(magic):
    if (not isinstance(magic, bytes) or not 1 <= len(magic) <= 8
            or any(c < 65 or c > 90 for c in magic)):
        raise ValueError("invalid magic")
    return magic + b"\0" * (8 - len(magic))


def _digest(identity):
    if not isinstance(identity, bytes):
        raise ValueError("invalid identity")
    return hashlib.sha256(identity).digest()


def pack(magic, identity, records):
    magic8 = _magic8(magic)
    digest = _digest(identity)
    if not isinstance(records, dict):
        raise ValueError("invalid records")
    items = []
    for rid, payload in records.items():
        if (isinstance(rid, bool) or not isinstance(rid, int)
                or not 1 <= rid <= _MAX):
            raise ValueError("invalid record id")
        if not isinstance(payload, bytes) or len(payload) > _MAX:
            raise ValueError("invalid record")
        items.append((rid, payload))
    items.sort(key=lambda item: item[0])
    count = len(items)
    index_size = count * 12
    pool_size = sum((len(payload) + 3) & ~3 for _, payload in items)
    total = 124 + index_size + pool_size
    if total > _MAX:
        raise ValueError("archive too large")
    pool = bytearray()
    index = bytearray()
    for rid, payload in items:
        offset = len(pool)
        length = len(payload)
        index += _INDEX.pack(rid, offset, length)
        pool += payload
        pool += b"\0" * ((-length) & 3)
    dirs = (
        _DIR.pack(1, 92, 32, 1, 32)
        + _DIR.pack(2, 124, index_size, count, 12)
        + _DIR.pack(3, 124 + index_size, pool_size, pool_size, 1)
    )
    body = dirs + digest + bytes(index) + bytes(pool)
    header = _HEADER.pack(
        magic8, 1, 32, 0, count, 3, total, zlib.crc32(body) & _MAX
    )
    return header + body


def unpack(data, magic, identity):
    magic8 = _magic8(magic)
    digest = _digest(identity)
    if not isinstance(data, bytes) or len(data) < 92:
        raise ValueError("invalid data")
    (stored_magic, version, header_len, flags, count,
     sections, total, crc) = _HEADER.unpack_from(data)
    if (stored_magic != magic8 or version != 1 or header_len != 32
            or flags != 0 or sections != 3 or total != len(data)):
        raise ValueError("invalid header")
    if crc != (zlib.crc32(data[32:]) & _MAX):
        raise ValueError("invalid crc")
    d1 = _DIR.unpack_from(data, 32)
    d2 = _DIR.unpack_from(data, 52)
    d3 = _DIR.unpack_from(data, 72)
    if d1 != (1, 92, 32, 1, 32):
        raise ValueError("invalid identity section")
    if d2 != (2, 124, count * 12, count, 12):
        raise ValueError("invalid index section")
    pool_offset = 124 + count * 12
    if (d3[0] != 3 or d3[1] != pool_offset
            or d3[2] != d3[3] or d3[4] != 1):
        raise ValueError("invalid pool section")
    pool_size = d3[2]
    if pool_offset + pool_size != len(data):
        raise ValueError("invalid pool section")
    if data[92:124] != digest:
        raise ValueError("identity mismatch")
    pool = data[pool_offset:pool_offset + pool_size]
    records = {}
    previous = 0
    expected = 0
    pos = 124
    for _ in range(count):
        rid, relative, length = _INDEX.unpack_from(data, pos)
        pos += 12
        if rid <= previous:
            raise ValueError("invalid index order")
        padded = (length + 3) & ~3
        if relative != expected or expected + padded > pool_size:
            raise ValueError("invalid record layout")
        if any(pool[relative + length:relative + padded]):
            raise ValueError("invalid record padding")
        records[rid] = pool[relative:relative + length]
        previous = rid
        expected += padded
    if expected != pool_size:
        raise ValueError("invalid pool layout")
    return records
