"""Compare 1 s loopback windows against baked music, including the loop boundary.

Reports normalized correlation peaks. Repeated musical phrases can match multiple
positions, so inspect the sequence and the recording before signing off.
"""
import argparse
import json
from pathlib import Path
import struct
import sys
import wave

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from ima import decode

RATE = 4000


def mono(samples, channels, hz):
    if hz % RATE:
        raise ValueError("Sampling rate must be a multiple of 4 kHz")
    stride = hz // RATE * channels
    return samples[:len(samples) // stride * stride].reshape(-1, stride).mean(axis=1)


def reference(root, name):
    index = (root / "audio_index.bin").read_bytes()
    if index[:8] != b"RUINAIDX":
        raise ValueError("Invalid audio index")
    pos = 12
    for _ in range(struct.unpack_from("<I", index, 8)[0]):
        k, r, hz, frames, channels, count = struct.unpack_from("<HHIIH2xI", index, pos)
        pos += 20
        key = index[pos:pos+k].decode()
        pos += k
        filename = index[pos:pos+r].decode()
        pos += r
        if key.casefold() == ("music/" + name).casefold():
            break
    else:
        raise ValueError("Music key not found")
    data = (root / filename).read_bytes()
    if data[8:12] == struct.pack("<HH", 2, 24):
        data = data[24:]
    if data[:8] != b"RUINAUD\0" or struct.unpack_from("<I", data, 16)[0] != count:
        raise ValueError("Audio header mismatch")
    pcm = np.empty(frames * channels, dtype=np.int16)
    cursor = 0
    for i in range(count):
        _, offset, size = struct.unpack_from("<III", data, 124 + i * 12)
        start = 124 + count * 12 + offset
        n, ch = struct.unpack_from("<HH", data, start)
        if ch != channels or not n:
            raise ValueError("Invalid block")
        pcm[cursor:cursor+n*ch] = decode(data[start+4:start+size], n, ch)
        cursor += n * ch
    if cursor != len(pcm):
        raise ValueError("Frame count mismatch")
    return mono(pcm, channels, hz), frames / hz


def compare(track, recording, interval):
    if min(len(track), len(recording)) < RATE or recording.std() < 10:
        raise ValueError("Insufficient audio")
    # Extend the track so a query can straddle the last and first samples.
    x = np.r_[track, track[:RATE-1]]
    size = 1 << (len(x) - 1).bit_length()
    spectrum = np.fft.rfft(x, size)
    energy = np.cumsum(np.r_[0, x*x])
    power = energy[RATE:] - energy[:-RATE]
    for t in range(0, len(recording) // RATE, interval):
        a = recording[t*RATE:(t+1)*RATE]
        cross = np.fft.irfft(spectrum * np.conj(np.fft.rfft(a, size)), size)[:len(track)]
        score = cross / np.sqrt(np.maximum(1, power * np.dot(a, a)))
        peak = int(np.argmax(score))
        yield dict(recorded_s=t, source_s=peak/RATE, correlation=round(float(score[peak]), 4),
                   rms=round(float(a.std()), 1))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("audio", type=Path)
    parser.add_argument("name")
    parser.add_argument("wav", type=Path)
    parser.add_argument("--interval", type=int, default=2)
    args = parser.parse_args()
    if args.interval < 1:
        parser.error("interval must be positive")
    with wave.open(str(args.wav)) as w:
        if w.getsampwidth() != 2:
            parser.error("Expected 16-bit PCM")
        samples = np.frombuffer(w.readframes(w.getnframes()), "<i2")
        recording = mono(samples, w.getnchannels(), w.getframerate())
    track, duration = reference(args.audio, args.name)
    print(json.dumps(dict(name=args.name, duration_s=duration,
                          windows=list(compare(track, recording, args.interval))), indent=2))


if __name__ == "__main__":
    main()
