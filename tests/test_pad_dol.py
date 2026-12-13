import os
import struct
import tempfile
import unittest
from pathlib import Path

from tools.pad_dol import pad_dol


def make_dol(index, offset, size, payload):
    header = bytearray(0x100)
    struct.pack_into(">I", header, 4 * index, offset)
    struct.pack_into(">I", header, 0x90 + 4 * index, size)
    return bytes(header) + payload


class DolTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.path = Path(directory.name) / "wiiather.dol"

    def test_pads_only_eof(self):
        original = make_dol(7, 0x100, 28, bytes(range(28)))
        self.path.write_bytes(original)
        pad_dol(self.path)
        self.assertEqual(self.path.read_bytes(), original + bytes(4))

    def test_aligned_file_is_untouched(self):
        original = make_dol(0, 0x100, 32, bytes(range(32)))
        self.path.write_bytes(original)
        os.utime(self.path, (1, 1))
        pad_dol(self.path)
        self.assertEqual(self.path.read_bytes(), original)
        self.assertEqual(self.path.stat().st_mtime, 1)

    def assert_rejected(self, original, message):
        self.path.write_bytes(original)
        with self.assertRaisesRegex(ValueError, message):
            pad_dol(self.path)
        self.assertEqual(self.path.read_bytes(), original)

    def test_rejects_truncated_payload_before_padding(self):
        for index in range(18):
            with self.subTest(index=index):
                self.assert_rejected(make_dol(index, 0x100, 32, bytes(28)), "payload")

    def test_rounds_section_size_before_adding_offset(self):
        for index in range(18):
            with self.subTest(index=index):
                self.assert_rejected(make_dol(index, 0x104, 28, bytes(32)), "rounded read")

    def test_rejects_invalid_headers(self):
        self.assert_rejected(bytes(0xff), "truncated")
        self.assert_rejected(bytes(0x100), "no DOL sections")
        self.assert_rejected(make_dol(0, 0, 32, bytes(32)), "payload")
