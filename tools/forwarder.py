"""Build onyxforward NCA templates from our loader. No console data required."""
from hashlib import sha256
from pathlib import Path
from struct import pack, pack_into
import json
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
TITLE = int(json.loads((ROOT / "loader/onyxloader_app.json").read_text())["title_id"], 16)
BLOCK = 4096


def digest(data):
    return sha256(data).digest()


def align(data, size):
    return data + bytes(-len(data) % size)


def hashes(data):
    return b"".join(digest(data[i:i + BLOCK]) for i in range(0, len(data), BLOCK))


def partition(data):
    fs = bytearray(512)
    table = hashes(data)
    pack_into("<HBBB3x32sIIQQQQ", fs, 0, 2, 1, 2, 1, digest(table), BLOCK, 2,
              0, len(table), len(table), len(data))
    return fs, table + data


def integrity(data):
    # Six IVFC levels, each hashed with zero-filled final blocks.
    levels = [data]
    for _ in range(5):
        levels.insert(0, hashes(align(levels[0], BLOCK)))
    fs = bytearray(512)
    pack_into("<HBBB3x4sIII", fs, 0, 2, 0, 3, 1, b"IVFC", 0x20000, 32, 7)
    body = bytearray()
    for i, level in enumerate(levels):
        pack_into("<QQII", fs, 0x18 + i * 24, len(body), len(level), 12, 0)
        body.extend(align(level, BLOCK))
    fs[0xc8:0xe8] = digest(align(levels[0], BLOCK))
    return fs, body


def nca(kind, section):
    fs, body = section
    body = align(body, 512)
    header = bytearray(0xc00)
    total = len(header) + len(body)
    pack_into("<4sBBBBQQII", header, 0x200, b"NCA3", 0, kind, 0, 0, total, TITLE, 0, 0x000c0000)
    pack_into("<II", header, 0x240, 6, total // 512)
    header[0x280:0x2a0] = digest(fs)
    header[0x400:0x600] = fs
    return header + body


def metadata():
    # The installer fills the two packaged content records after sealing.
    name = f"Application_{TITLE:016x}.cnmt".encode()
    names = align(name + bytes(1), 16)
    pfs = pack("<4sIIIQQII", b"PFS0", 1, len(names), 0, 0, 192, 0, 0) + names
    cnmt = bytearray(192)
    pack_into("<QIBBHH", cnmt, 0, TITLE, 0, 0x80, 0, 16, 2)
    pack_into("<Q", cnmt, 32, TITLE + 0x800)
    return nca(1, partition(pfs + cnmt)), len(pfs)


def build():
    exefs = (ROOT / "loader/onyxloader_app.nsp").read_bytes()
    if not exefs.startswith(b"PFS0") or pack("<Q", TITLE) not in exefs:
        raise ValueError("Unexpected application NPDM")
    program = nca(0, partition(exefs))
    with tempfile.TemporaryDirectory(dir=ROOT / "loader/build") as tmp:
        cwd = Path(tmp)
        control = cwd / "control"
        control.mkdir()
        subprocess.run(["nacptool", "--create", "Onyx Box", "onyxshell", "1.0.0",
                        "control/control.nacp", f"--titleid={TITLE:016X}"], cwd=cwd, check=True)
        nacp = control / "control.nacp"
        b = bytearray(nacp.read_bytes())
        if len(b) != 0x4000:
            raise ValueError("Unexpected NACP size")
        b[0x3025] = 0  # no user selector
        b[0x3080:0x30a0] = bytes(32)  # no account/device saves
        nacp.write_bytes(b)
        (control / "icon_AmericanEnglish.dat").write_bytes((ROOT / "assets/onyx-box.jpg").read_bytes())
        subprocess.run(["build_romfs", "control", "control.img"], cwd=cwd, check=True, stdout=subprocess.DEVNULL)
        icon = nca(2, integrity((cwd / "control.img").read_bytes()))
    meta, offset = metadata()
    package = pack("<8sQ4I", b"ONYXFWD1", TITLE, len(program), len(icon), len(meta), offset)
    payload = program + icon + meta
    result = package + digest(payload) + payload
    dest = ROOT / "romfs/onyxforward.bin"
    if not dest.exists() or dest.read_bytes() != result:
        dest.write_bytes(result)
    print(f"onyxforward {TITLE:016X}, {len(result)} bytes")


if __name__ == "__main__":
    build()
