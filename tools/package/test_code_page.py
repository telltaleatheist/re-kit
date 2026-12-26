#!/usr/bin/env python3
"""code_page.py's tests . Run:
python3 -I -m unittest discover -s tools/package -p 'test_code_page.py'"""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import code_page as build_package  # noqa: E402




def tiny_pe(resources, extra=b""):
    """A minimal PE32+ file: one .rsrc section holding `resources` ({type: bytes}, one name, one language each) and
    `extra` after them (bytes that are not a resource)."""
    import struct
    rsrc = bytearray()
    kinds = sorted(resources)
    # Root directory, then one name directory and one language directory per type, then the data entries and data.
    root = 0
    name_dirs = 16 + 8 * len(kinds)
    lang_dirs = name_dirs + 24 * len(kinds)
    data_entries = lang_dirs + 24 * len(kinds)
    data_start = data_entries + 16 * len(kinds)
    blobs, at = [], data_start
    for k in kinds:
        blobs.append((at, resources[k]))
        at += (len(resources[k]) + 7) & ~7
    rsrc += struct.pack("<IIHHHH", 0, 0, 0, 0, 0, len(kinds))
    for i, k in enumerate(kinds):
        rsrc += struct.pack("<II", k, 0x80000000 | (name_dirs + 24 * i))
    for i in range(len(kinds)):
        rsrc += struct.pack("<IIHHHH", 0, 0, 0, 0, 0, 1) + struct.pack("<II", 1, 0x80000000 | (lang_dirs + 24 * i))
    for i in range(len(kinds)):
        rsrc += struct.pack("<IIHHHH", 0, 0, 0, 0, 0, 1) + struct.pack("<II", 1033, data_entries + 16 * i)
    for offset, blob in blobs:
        rsrc += struct.pack("<IIII", 0x1000 + offset, len(blob), 0, 0)
    for offset, blob in blobs:
        rsrc += blob + b"\0" * (((len(blob) + 7) & ~7) - len(blob))
    rsrc += extra
    dos = b"MZ" + b"\0" * 0x3A + struct.pack("<I", 0x40)
    coff = struct.pack("<HHIIIHH", 0x8664, 1, 0, 0, 0, 240, 0x22)
    optional = bytearray(240)
    struct.pack_into("<H", optional, 0, 0x20B)
    if resources:
        struct.pack_into("<II", optional, 112 + 2 * 8, 0x1000, len(rsrc))
    section = b".rsrc\0\0\0" + struct.pack("<IIIIIIHHI", len(rsrc), 0x1000, len(rsrc), 0x200, 0, 0, 0, 0, 0x40000040)
    head = dos + b"PE\0\0" + coff + bytes(optional) + section
    return head + b"\0" * (0x200 - len(head)) + bytes(rsrc)


UTF8_MANIFEST = (b'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<assembly manifestVersion="1.0">'
                 b'<application><windowsSettings><activeCodePage xmlns="http://schemas.microsoft.com/SMI/2019/'
                 b'WindowsSettings">UTF-8</activeCodePage></windowsSettings></application></assembly>')
PLAIN_MANIFEST = b'<assembly manifestVersion="1.0"><trustInfo/></assembly>'


class CodePageTests(unittest.TestCase):
    """The UTF-8 code page in every program of a Windows package (check_utf8_code_pages, 2026-11-29)."""

    def test_only_a_manifest_resource_naming_utf8_counts(self):
        with tempfile.TemporaryDirectory() as d:
            folder = Path(d)
            (folder / "SDL3.dll").write_bytes(tiny_pe({24: PLAIN_MANIFEST}))  # not a program: not read
            (folder / "game.exe").write_bytes(tiny_pe({24: UTF8_MANIFEST, 16: b"version"}))
            build_package.check_utf8_code_pages(folder)
            refused = {
                "a manifest without it": tiny_pe({24: PLAIN_MANIFEST}),
                "no resources": tiny_pe({}),
                "the words outside any resource": tiny_pe({24: PLAIN_MANIFEST}, extra=UTF8_MANIFEST),
                "the words in another resource": tiny_pe({24: PLAIN_MANIFEST, 16: UTF8_MANIFEST}),
                "another code page": tiny_pe({24: UTF8_MANIFEST.replace(b">UTF-8<", b">Legacy<")}),
            }
            for case, program in refused.items():
                with self.subTest(case):
                    (folder / "tool.exe").write_bytes(program)
                    with self.assertRaisesRegex(RuntimeError, r"No UTF-8 code page in the manifest of tool\.exe$|"
                                                r"No UTF-8 code page in the manifest of tool\.exe \("):
                        build_package.check_utf8_code_pages(folder)
            (folder / "tool.exe").write_bytes(b"not a program")
            with self.assertRaisesRegex(RuntimeError, "Not a Windows program"):
                build_package.check_utf8_code_pages(folder)
            (folder / "tool.exe").unlink()
            (folder / "game.exe").unlink()
            with self.assertRaisesRegex(RuntimeError, "No program in"):
                build_package.check_utf8_code_pages(folder)


if __name__ == "__main__":
    unittest.main()
