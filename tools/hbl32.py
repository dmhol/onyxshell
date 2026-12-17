"""Prepare the optional ARM32 ExeFS. Network access is opt-in."""
import argparse
import hashlib
from pathlib import Path
import struct
from urllib.request import urlopen

ROOT = Path(__file__).resolve().parents[1]
CACHE = ROOT / "build/hbl32"
OUTPUT = ROOT / "romfs/onyx32.bin"
REV = "fc35891e1ec333c96a36bfc2389314bbd16b9bf1"
BASE = f"https://raw.githubusercontent.com/rashevskyv/kefir-hub/{REV}/assets/embed/hbl32/"
HASHES = {
    "main": "a8c12ebb15e8ce812afb4770fc7e626ec10d2714fa09cc24b7fe251d1ec47b7c",
    "main.npdm": "d5996a06ccb44e1d1a50401ba0c38db981396a9889f8f4e8116db78d18ae0573",
}
BOX = 0x05A79C42B6E82000


def prepare(fetch):
    if not fetch and not any((CACHE / name).exists() for name in HASHES):
        OUTPUT.unlink(missing_ok=True)
        return
    files = []
    for name, digest in HASHES.items():
        path = CACHE / name
        if fetch:
            with urlopen(BASE + name, timeout=30) as response:
                data = response.read(65536)
        else:
            data = path.read_bytes()
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f"Unexpected hbl32 file: {name}")
        files.append(data)
    if fetch:
        CACHE.mkdir(parents=True, exist_ok=True)
        for name, data in zip(HASHES, files):
            (CACHE / name).write_bytes(data)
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
    parser = argparse.ArgumentParser()
    parser.add_argument("--fetch", action="store_true")
    prepare(parser.parse_args().fetch)
