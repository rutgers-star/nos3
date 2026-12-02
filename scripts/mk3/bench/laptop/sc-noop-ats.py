#!/usr/bin/env python3
"""Generate an SC.ATS_TBL1 fixture for a disposable native NOS3 rehearsal."""

import argparse
import struct
from pathlib import Path


FILE_HEADER = struct.Struct(">4s7I32s")
TABLE_HEADER = struct.Struct(">3I40s")
ATS_HEADER = struct.Struct("<4H")
SC_NOOP = bytes.fromhex("18 a9 c0 00 00 01 00 8f")
TABLE_BYTES = 16_000
MAX_ATS_COMMANDS = 1_000


def make_table(template, time_tags):
    """Preserve the installed cFE image identity and replace all SC entries."""
    file_type, subtype, header_size, *file_metadata = FILE_HEADER.unpack_from(template)
    if (file_type, subtype, header_size) != (b"cFE1", 8, FILE_HEADER.size):
        raise ValueError("expected a pinned NOS3 cFE table image")

    reserved, offset, size, name = TABLE_HEADER.unpack_from(template, header_size)
    table_offset = header_size + TABLE_HEADER.size
    if (
        (reserved, offset, size, name.split(b"\0", 1)[0]) != (0, 0, TABLE_BYTES, b"SC.ATS_TBL1")
        or len(template) != table_offset + TABLE_BYTES
    ):
        raise ValueError("expected a complete native NOS3 SC.ATS_TBL1 image")

    stride = ATS_HEADER.size + len(SC_NOOP)
    if not 2 <= len(time_tags) <= min(MAX_ATS_COMMANDS, size // stride - 1):
        raise ValueError("supply at least two time tags and leave space for the ATS terminator")
    if any(tag < 1 or tag >= 2**31 for tag in time_tags) or any(
        start >= end for start, end in zip(time_tags, time_tags[1:])
    ):
        raise ValueError("time tags must be distinct increasing NOS3 TAI seconds in [1, 2147483647]")

    # The pinned native SC app stores entry fields little-endian and command
    # packets in CCSDS wire order. A zero command number ends the sequence.
    body = bytearray(size)
    for number, tag in enumerate(time_tags, 1):
        start = (number - 1) * stride
        ATS_HEADER.pack_into(body, start, 0, number, tag >> 16, tag & 0xFFFF)
        body[start + ATS_HEADER.size : start + stride] = SC_NOOP

    file_header = FILE_HEADER.pack(file_type, subtype, header_size, *file_metadata[:-1], b"NOS3 SC NOOP rehearsal")
    return file_header + template[header_size:table_offset] + body


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("template", type=Path, help="installed native NOS3 sc_ats1.tbl")
    parser.add_argument("output", type=Path, help="new .tbl path in the disposable rehearsal directory")
    parser.add_argument("tai_seconds", type=int, nargs="+", help="distinct start seconds from the rehearsal cFE TAI clock")
    args = parser.parse_args()
    try:
        table = make_table(args.template.read_bytes(), args.tai_seconds)
        with args.output.open("xb") as output:
            output.write(table)
    except (OSError, ValueError, struct.error) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
