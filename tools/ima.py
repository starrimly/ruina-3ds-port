import struct

_STEP = (
    7,
    8,
    9,
    10,
    11,
    12,
    13,
    14,
    16,
    17,
    19,
    21,
    23,
    25,
    28,
    31,
    34,
    37,
    41,
    45,
    50,
    55,
    60,
    66,
    73,
    80,
    88,
    97,
    107,
    118,
    130,
    143,
    157,
    173,
    190,
    209,
    230,
    253,
    279,
    307,
    337,
    371,
    408,
    449,
    494,
    544,
    598,
    658,
    724,
    796,
    876,
    963,
    1060,
    1166,
    1282,
    1411,
    1552,
    1707,
    1878,
    2066,
    2272,
    2499,
    2749,
    3024,
    3327,
    3660,
    4026,
    4428,
    4871,
    5358,
    5894,
    6484,
    7132,
    7845,
    8630,
    9493,
    10442,
    11487,
    12635,
    13899,
    15289,
    16818,
    18500,
    20350,
    22385,
    24623,
    27086,
    29794,
    32767,
)
_INDEX = (-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8)


def encode(samples: list[int], channels: int) -> bytes:
    if type(channels) is not int or channels not in (1, 2):
        raise ValueError("channels must be 1 or 2")
    if not isinstance(samples, (list, tuple)):
        raise TypeError("samples must be a list of ints")
    if len(samples) % channels:
        raise ValueError("sample count must be a multiple of channels")
    if any(type(s) is not int for s in samples):
        raise TypeError("samples must contain ints")
    if any(s < -32768 or s > 32767 for s in samples):
        raise ValueError("sample outside int16 range")
    if not samples:
        return b""
    frames = len(samples) // channels
    pred = list(samples[:channels])
    out = bytearray(b"".join(struct.pack("<hBB", p, 0, 0) for p in pred))
    index = [0] * channels
    nibbles = []
    for f in range(1, frames):
        for c in range(channels):
            step = _STEP[index[c]]
            diff = samples[f * channels + c] - pred[c]
            nib = 8 if diff < 0 else 0
            diff = abs(diff)
            vpdiff = step >> 3
            if diff >= step:
                nib |= 4
                diff -= step
                vpdiff += step
            step >>= 1
            if diff >= step:
                nib |= 2
                diff -= step
                vpdiff += step
            step >>= 1
            if diff >= step:
                nib |= 1
                vpdiff += step
            pred[c] = max(
                -32768, min(32767, pred[c] + (-vpdiff if nib & 8 else vpdiff))
            )
            index[c] = max(0, min(88, index[c] + _INDEX[nib]))
            nibbles.append(nib)
    nibbles += [0] * (len(nibbles) & 1)
    out.extend(a | (b << 4) for a, b in zip(nibbles[::2], nibbles[1::2]))
    return bytes(out)


def decode(data: bytes, frames: int, channels: int) -> list[int]:
    if type(channels) is not int or channels not in (1, 2):
        raise ValueError("channels must be 1 or 2")
    if type(frames) is not int or frames < 0:
        raise ValueError("frames must be a non-negative int")
    if not isinstance(data, (bytes, bytearray, memoryview)):
        raise TypeError("data must be bytes")
    data = bytes(data)
    if frames == 0:
        if data:
            raise ValueError("data must be empty for zero frames")
        return []
    rest = (frames - 1) * channels
    expected = 4 * channels + (rest + 1) // 2
    if len(data) != expected:
        raise ValueError("data length does not match frames and channels")
    if rest & 1 and data[-1] & 0xF0:
        raise ValueError("unused padding nibble must be zero")
    pred = [0] * channels
    index = [0] * channels
    for c in range(channels):
        pred[c], index[c], reserved = struct.unpack_from("<hBB", data, 4 * c)
        if reserved != 0 or index[c] > 88:
            raise ValueError("invalid channel header")
    out = list(pred)
    base = 4 * channels
    for n in range(rest):
        byte = data[base + n // 2]
        nib = (byte >> 4) if n & 1 else (byte & 15)
        c = n % channels
        step = _STEP[index[c]]
        diff = step >> 3
        if nib & 1:
            diff += step >> 2
        if nib & 2:
            diff += step >> 1
        if nib & 4:
            diff += step
        pred[c] = max(-32768, min(32767, pred[c] + (-diff if nib & 8 else diff)))
        index[c] = max(0, min(88, index[c] + _INDEX[nib]))
        out.append(pred[c])
    return out
