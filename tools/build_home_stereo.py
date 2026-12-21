"""Build the HOME Menu CBMD with a two-channel PCM16 sound logo."""
from hashlib import sha256
from struct import pack_into, unpack_from
import wave

from build_home_chime import ROOT, RATE, SOURCE, compose


def make_cwav(interleaved):
    frames, partial = divmod(len(interleaved), 4)
    if partial or not 0 < frames <= RATE * 3:
        raise ValueError("HOME cue must be complete stereo frames up to 3 seconds")
    stride = (frames * 2 + 31) & ~31
    size = 192 + 2 * stride
    buf = bytearray(size)
    pack_into("<4sHHIII", buf, 0, b"CWAV", 0xfeff, 64, 0x02010000, size, 2)
    pack_into("<6I", buf, 20, 0x7000, 64, 96, 0x7001, 160, size - 160)
    pack_into("<4s7I", buf, 64, b"INFO", 96, 1, RATE, 0, frames, 0, 2)
    pack_into("<4sI", buf, 160, b"DATA", size - 160)
    for ch in range(2):
        # Channel references are relative to the count, samples to DATA+8.
        relative = 20 + ch * 20
        pack_into("<II", buf, 96 + ch * 8, 0x7100, relative)
        pack_into("<5I", buf, 92 + relative, 0x1f00, 24 + ch * stride, 0, 0xffffffff, 0)
        start = 192 + ch * stride
        buf[start:start + frames * 2:2] = interleaved[ch * 2::4]
        buf[start + 1:start + frames * 2:2] = interleaved[ch * 2 + 1::4]
    return bytes(buf)


def build():
    original = (ROOT / "work/banner_v81/banner.bnr").read_bytes()
    if sha256(original).hexdigest() != SOURCE:
        raise ValueError("Unexpected v8.1 artwork")
    offset = unpack_from("<I", original, 0x84)[0]
    pcm = compose(stereo=True)
    banner = original[:offset] + make_cwav(pcm)
    if len(banner) > 262144:
        raise ValueError("CBMD exceeds the HOME size limit")
    out = ROOT / "work/banner_r30"
    out.mkdir(exist_ok=True)
    (out / "banner.bnr").write_bytes(banner)
    with wave.open(str(out / "home.wav"), "wb") as wav:
        wav.setparams((2, 2, RATE, len(pcm) // 4, "NONE", "not compressed"))
        wav.writeframes(pcm)
    print(sha256(banner).hexdigest(), len(banner), len(pcm) // 4)


if __name__ == "__main__":
    build()
