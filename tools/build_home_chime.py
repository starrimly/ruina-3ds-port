"""Render the original R29 HOME Menu cue into the verified v8.1 CBMD."""
from hashlib import sha256
from pathlib import Path
from struct import unpack_from
import wave

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
RATE, SAMPLES = 16000, 44800
SOURCE = "08fc1591bf8cffa0a856ed5ea733745d090bf9b1f2d59ed5e9d74f15a2030c1a"


def compose(stereo=False):
    """Dawn over the ruins. Felted strings under a five-note struck-glass phrase."""
    t = np.arange(SAMPLES) / RATE
    mix = np.zeros((SAMPLES, 2) if stereo else SAMPLES)

    def strike(at, note, volume, sustain, glass=False):
        a = np.maximum(t - at, 0)
        f = 440 * 2 ** ((note - 69) / 12)
        onset = 1 - np.exp(-a / (0.0027 if glass else 0.007))
        parts = ((1, 1), (2.005, .32), (3.014, .15), (4.08, .044), (5.37, .024)) if glass else (
            (1, .87), (2.001, .47), (3.004, .24), (4.01, .088), (5.012, .032))
        for ratio, gain in parts:
            phase = 2 * np.pi * ratio * f * a
            env = np.exp(-a * (1 + (ratio - 1) * .67) / sustain)
            signal = volume * onset * env * gain * (
                .76 * np.sin(phase) + .24 * np.sin(phase * 1.0024))

            if stereo:
                # Keep the melody near the centre, with the bass on the left
                # and the upper strings on the right. Safe for mono downmix.
                pan = .08 if glass else np.clip((note - 56) / 28, -.28, .28)
                mix[:] += signal[:, None] * (1 - pan, 1 + pan)
            else:
                mix[:] += signal

    for note in [
        (.025, 50, .37, .56), (.083, 57, .25, .45), (.158, 65, .19, .47),
        (.525, 48, .22, .45), (.612, 55, .18, .54), (.78, 64, .15, .44),
        (1.033, 46, .29, .54), (1.104, 53, .17, .47), (1.21, 62, .17, .52),
        (1.474, 50, .32, .55), (1.525, 57, .23, .50), (1.60, 65, .12, .51)
    ]:
        strike(*note)
    for note in [
        (.052, 69, .35, .37), (.319, 74, .42, .39), (.638, 76, .29, .33),
        (.997, 77, .39, .43), (1.508, 74, .37, .54)
    ]:
        strike(*note, glass=True)
    dry = mix.copy()
    for delay, gain in [(.036, .12), (.061, .085), (.098, .064), (.154, .041), (.233, .028)]:
        n = round(delay * RATE)
        mix[n:] += dry[:-n] * gain
    if stereo:
        mix = mix[:43200]
        mix *= (np.sin(np.clip((2.68 - t[:43200]) / .50, 0, 1) * np.pi / 2) ** 2)[:, None]
    else:
        mix *= np.sin(np.clip((2.78 - t) / .52, 0, 1) * np.pi / 2) ** 2
    mix = np.tanh(mix * 1.18)
    return np.rint(mix * (23800 / np.max(np.abs(mix)))).astype("<i2").tobytes()


def build():
    src = (ROOT / "work/banner_v81/banner.bnr").read_bytes()
    if sha256(src).hexdigest() != SOURCE:
        raise ValueError("Unexpected v8.1 model or sound")
    start = unpack_from("<I", src, 0x84)[0]
    cwav = src[start:]
    if (cwav[:4] != b"CWAV" or cwav[128:132] != b"DATA" or
            unpack_from("<B3xIIII", cwav, 72) != (1, RATE, 0, SAMPLES, 0) or
            unpack_from("<I", cwav, 92)[0] != 1 or len(cwav) != 160 + SAMPLES * 2):
        raise ValueError("Expected one mono PCM16 track")
    dest = ROOT / "work/banner_r29"
    dest.mkdir(exist_ok=True)
    pcm = compose()
    bnr = src[:start + 160] + pcm
    (dest / "banner.bnr").write_bytes(bnr)
    with wave.open(str(dest / "home.wav"), "wb") as wav:
        wav.setparams((1, 2, RATE, SAMPLES, "NONE", "not compressed"))
        wav.writeframes(pcm)
    print(sha256(bnr).hexdigest())


if __name__ == "__main__":
    build()
