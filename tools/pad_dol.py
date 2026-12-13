import struct
import sys
from pathlib import Path

HEADER_SIZE = 0x100
SECTION_COUNT = 7 + 11
ALIGNMENT = 32


def align(size):
    return size + (-size % ALIGNMENT)


def pad_dol(path):
    with path.open("rb") as dol:
        header = dol.read(HEADER_SIZE)
    if len(header) != HEADER_SIZE:
        raise ValueError("truncated DOL header")

    offsets = struct.unpack_from(f">{SECTION_COUNT}I", header)
    sizes = struct.unpack_from(f">{SECTION_COUNT}I", header, 0x90)
    if not any(sizes):
        raise ValueError("no DOL sections")

    length = path.stat().st_size
    padded_length = align(length)
    for index, (offset, size) in enumerate(zip(offsets, sizes)):
        if not size:
            continue
        if offset < HEADER_SIZE or offset + size > length:
            raise ValueError(f"section {index} payload outside DOL")
        if offset + align(size) > padded_length:
            raise ValueError(f"section {index} rounded read exceeds padded DOL")

    if padded_length > length:
        with path.open("ab") as dol:
            dol.write(bytes(padded_length - length))
    final_length = path.stat().st_size
    if final_length != padded_length or final_length % ALIGNMENT:
        raise ValueError(f"invalid DOL length after padding: {final_length}")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Expected a DOL path")
    try:
        pad_dol(Path(sys.argv[1]))
    except (OSError, ValueError) as error:
        sys.exit(f"{sys.argv[1]}: {error}")
