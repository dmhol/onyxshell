import hashlib
from pathlib import Path
import struct


ROOT = Path(__file__).resolve().parents[1]
CACHE = ROOT / "third_party/hbl32"
OUTPUT = ROOT / "romfs/onyx32.bin"
HASHES = {
    "main": "a8c12ebb15e8ce812afb4770fc7e626ec10d2714fa09cc24b7fe251d1ec47b7c",
    "main.npdm": "d5996a06ccb44e1d1a50401ba0c38db981396a9889f8f4e8116db78d18ae0573",
}
BOX = 0x05A79C42B6E82000


def prepare():
    notice = (CACHE / "LICENSE.md").read_bytes()
    dest = OUTPUT.with_name("hbl32-license.txt")
    if not dest.exists() or dest.read_bytes() != notice:
        dest.write_bytes(notice)
    files = []
    for name, digest in HASHES.items():
        data = (CACHE / name).read_bytes()
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f"Unexpected hbl32 file: {name}")
        files.append(data)
    main, meta = files
    npdm = bytearray(meta)
    aci, _, acid = struct.unpack_from("<III", meta, 0x70)
    if meta[aci:aci+4] != b"ACI0" or meta[acid+512:acid+516] != b"ACID":
        raise ValueError("Invalid NPDM")
    struct.pack_into("<Q", npdm, aci+16, BOX)
    struct.pack_into("<QQ", npdm, acid+528, BOX, BOX)
    names = b"main\0main.npdm\0\0"
    padded = main + bytes(-len(main) % 16)
    image = (struct.pack("<4sIII", b"PFS0", 2, len(names), 0)
             + struct.pack("<QQII", 0, len(main), 0, 0)
             + struct.pack("<QQII", len(padded), len(meta), 5, 0)
             + names + padded + npdm)
    if not OUTPUT.exists() or OUTPUT.read_bytes() != image:
        OUTPUT.write_bytes(image)


if __name__ == "__main__":
    prepare()
