"""Validate the HOME writer and release reader without using game assets."""
from pathlib import Path
from struct import pack_into
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'scripts'), str(ROOT / 'tools')]
from build_home_stereo import make_cwav
from verify_cia import read_home_stereo


def fixture(pcm):
    header = bytearray(144)
    header[:4] = b'CBMD'
    pack_into('<I', header, 0x84, len(header))
    return header + make_cwav(pcm)


class HomeStereoTest(unittest.TestCase):
    def test_uneven_final_block(self):
        pcm = bytes(range(244))
        self.assertEqual(read_home_stereo(fixture(pcm)), (61, pcm))

    def test_duration_boundary(self):
        pcm = bytes(range(4)) * 48000
        self.assertEqual(read_home_stereo(fixture(pcm)), (48000, pcm))
        for invalid in (b'', pcm + bytes(4), bytes(7)):
            with self.assertRaises(ValueError):
                make_cwav(invalid)

    def test_rejects_damaged_fields(self):
        for offset, value in [(12, 30), (16, 3), (24, 9), (36, 4294967295), (72, 0),
                              (76, 8000), (80, 1), (84, 48001), (92, 1), (100, 2),
                              (108, 4294967295), (116, 999999), (136, 24)]:
            with self.subTest(offset=offset):
                banner = fixture(bytes(range(240)))
                pack_into('<I', banner, 144 + offset, value)
                with self.assertRaises(ValueError):
                    read_home_stereo(bytes(banner))

    def test_absent_audio(self):
        for frame in (bytes(4), bytes([1, 2, 0, 0]), bytes([0, 0, 1, 2])):
            with self.assertRaises(ValueError):
                read_home_stereo(fixture(frame * 100))

    def test_rejects_truncation(self):
        data = fixture(bytes(range(160)))
        for end in range(len(data)):
            with self.assertRaises(ValueError):
                read_home_stereo(data[:end])


if __name__ == '__main__':
    unittest.main()
