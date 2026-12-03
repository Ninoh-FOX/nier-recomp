#!/usr/bin/env python3
"""Builds the content of the game's only add-on (0100B8E016F77001, AOC index 1).

The add-on (the free Switch DLC 6C2P4A118680823) carries no assets: its RomFS holds only `data500.cpk` (the game
opens "aoc:/data500.cpk"), a CRI CPK whose only file is `dlc/custom_01.txt` with the text "1", the flag the game
reads to treat the DLC as installed (its outfits, Pod skins and accessories are already in the base game's files).
This script writes that CPK from its fields (CPK header, TOC and ETOC @UTF tables), so no game file is copied into the repository;
the result is byte-identical to the one in the add-on (checked with --check against an extracted copy).

    dlc_cpk.py OUT.cpk            write the CPK
    dlc_cpk.py --header OUT.h     write it as a C array (used by the build)
    dlc_cpk.py --check ORIG.cpk   compare with a CPK extracted from the add-on
"""
import struct
import sys

# Column flags of a @UTF table: storage (high nibble) | type (low nibble).
ZERO, ROW = 0x10, 0x50


# The header columns (u64 = 6, u32 = 4, u16 = 2, string = 0xA, data = 0xB).
HEADER_COLUMNS = [
    ("UpdateDateTime", ROW | 0x6), ("FileSize", ZERO | 0x6), ("ContentOffset", ROW | 0x6),
    ("ContentSize", ROW | 0x6), ("TocOffset", ROW | 0x6), ("TocSize", ROW | 0x6), ("TocCrc", ROW | 0x4),
    ("HtocOffset", ZERO | 0x6), ("HtocSize", ZERO | 0x6), ("EtocOffset", ROW | 0x6), ("EtocSize", ROW | 0x6),
    ("ItocOffset", ZERO | 0x6), ("ItocSize", ZERO | 0x6), ("ItocCrc", ZERO | 0x4), ("GtocOffset", ZERO | 0x6),
    ("GtocSize", ZERO | 0x6), ("GtocCrc", ZERO | 0x4), ("HgtocOffset", ZERO | 0x6), ("HgtocSize", ZERO | 0x6),
    ("EnabledPackedSize", ROW | 0x6), ("EnabledDataSize", ROW | 0x6), ("TotalDataSize", ZERO | 0x6),
    ("Tocs", ZERO | 0x4), ("Files", ROW | 0x4), ("Groups", ROW | 0x4), ("Attrs", ROW | 0x4),
    ("TotalFiles", ZERO | 0x4), ("Directories", ZERO | 0x4), ("Updates", ZERO | 0x4), ("Version", ROW | 0x2),
    ("Revision", ROW | 0x2), ("Align", ROW | 0x2), ("Sorted", ROW | 0x2), ("EnableFileName", ROW | 0x2),
    ("EID", ZERO | 0x2), ("CpkMode", ROW | 0x4), ("Tvers", ROW | 0xA), ("Comment", ZERO | 0xA),
    ("Codec", ROW | 0x4), ("DpkItoc", ROW | 0x4), ("EnableTocCrc", ROW | 0x2), ("EnableFileCrc", ROW | 0x2),
    ("CrcMode", ROW | 0x4), ("CrcTable", ROW | 0xB),
]


# The type nibble of a @UTF column: 0/1 u8/s8, 2/3 u16/s16, 4/5 u32/s32, 6/7 u64/s64, 8 float, 0xA string, 0xB data.
WIDTH = {0: 1, 1: 1, 2: 2, 3: 2, 4: 4, 5: 4, 6: 8, 7: 8, 8: 4, 0xA: 4, 0xB: 8}
FMT = {0: ">B", 1: ">b", 2: ">H", 3: ">h", 4: ">I", 5: ">i", 6: ">Q", 7: ">q", 8: ">f"}


def table(name, columns, rows):
    strings = bytearray(b"<NULL>\0")
    offsets = {"<NULL>": 0}

    def string(s):
        if s not in offsets:
            offsets[s] = len(strings)
            strings.extend(s.encode() + b"\0")
        return offsets[s]

    name_off = string(name)
    cols = bytearray()
    for cname, flags in columns:
        cols += struct.pack(">BI", flags, string(cname))
    data = bytearray()
    for row in rows:
        for cname, flags in columns:
            if flags & 0xF0 != ROW:
                continue
            t, v = flags & 0x0F, row[cname]
            if t == 0xA:
                data += struct.pack(">I", string(v))
            elif t == 0xB:
                data += struct.pack(">II", *v)
            else:
                data += struct.pack(FMT[t], v)
    row_len = sum(WIDTH[f & 0xF] for _, f in columns if f & 0xF0 == ROW)
    rows_off = 24 + len(cols)
    str_off = rows_off + len(data)
    strings.extend(b"\0" * (8 - (str_off + len(strings)) % 8))
    data_off = str_off + len(strings)
    body = struct.pack(">IIIIHHI", rows_off, str_off, data_off, name_off, len(columns), row_len, len(rows))
    body += cols + data + strings
    return b"@UTF" + struct.pack(">I", len(body)) + body


def chunk(magic, table_bytes):
    return magic + struct.pack("<II", 0xFF, len(table_bytes)) + b"\0" * 4 + table_bytes


def cpk():
    toc = chunk(b"TOC ", table("CpkTocInfoEx", [
        ("DirName", ROW | 0xA), ("FileName", ROW | 0xA), ("FileSize", ROW | 4), ("ExtractSize", ROW | 4),
        ("FileOffset", ROW | 6), ("ID", ROW | 4), ("UserString", ZERO | 0xA), ("CRC", ROW | 4),
    ], [{"DirName": "dlc", "FileName": "custom_01.txt", "FileSize": 1, "ExtractSize": 1, "FileOffset": 0x800,
         "ID": 0, "CRC": 0xFFFFFCCD}]))
    etoc = chunk(b"ETOC", table("CpkEtocInfo", [("UpdateDateTime", ROW | 6), ("LocalDir", ROW | 0xA)], [
        {"UpdateDateTime": 0x07E50C0D0F1C1400, "LocalDir": "dlc"},
        {"UpdateDateTime": 0, "LocalDir": ""},
    ]))
    header = table("CpkHeader", HEADER_COLUMNS, [{  # TocCrc and CRC: CRI's values for these exact tables
        "UpdateDateTime": 1, "ContentOffset": 0x1000, "ContentSize": 0x800, "TocOffset": 0x800,
        "TocSize": len(toc), "TocCrc": 0xCCF7F6EB, "EtocOffset": 0x1800, "EtocSize": len(etoc),
        "EnabledPackedSize": 2, "EnabledDataSize": 2, "Files": 1, "Groups": 0, "Attrs": 0, "Version": 7,
        "Revision": 14, "Align": 0x800, "Sorted": 1, "EnableFileName": 1, "CpkMode": 1,
        "Tvers": "CPKMC2.49.32, DLL3.24.00", "Codec": 0, "DpkItoc": 0, "EnableTocCrc": 1, "EnableFileCrc": 1,
        "CrcMode": 0, "CrcTable": (0, 0),
    }])
    out = bytearray(0x1800)
    head = chunk(b"CPK ", header) + struct.pack(">I", 0x0AAE7BEA)  # CRC of the header table
    out[: len(head)] = head
    out[0x7FA:0x800] = b"(c)CRI"
    out[0x800 : 0x800 + len(toc)] = toc
    out[0x1000] = ord("1")  # dlc/custom_01.txt
    return bytes(out) + etoc


def main(argv):
    data = cpk()
    if len(argv) == 3 and argv[1] == "--check":
        orig = open(argv[2], "rb").read()
        if orig == data:
            print("identical (%d bytes)" % len(data))
            return 0
        diff = next((k for k in range(min(len(orig), len(data))) if orig[k] != data[k]), min(len(orig), len(data)))
        print("differ at 0x%x (sizes %d / %d)" % (diff, len(orig), len(data)))
        return 1
    if len(argv) == 3 and argv[1] == "--header":
        with open(argv[2], "w") as f:
            f.write("// Generated by tools/dlc_cpk.py: content of the add-on 0100B8E016F77001 (data500.cpk).\n")
            f.write("#pragma once\n#include <cstdint>\nstatic const uint8_t kDlcCpk[%d] = {\n" % len(data))
            for k in range(0, len(data), 16):
                f.write("    " + ", ".join("0x%02x" % b for b in data[k : k + 16]) + ",\n")
            f.write("};\n")
        return 0
    if len(argv) == 2:
        open(argv[1], "wb").write(data)
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
