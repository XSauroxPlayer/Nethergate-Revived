"""Unpack a Setup Factory 4 installer (Spiderweb's NethFullWinInstaller.exe, the CD INSTALL.EXE, the 1.0.2 demo) without running it.

    python tools/unpack_sf4.py INSTALL.EXE outdir
"""
import os
import re
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(__file__))
import blast  # noqa: E402

MAGIC = bytes(range(0xE0, 0xE7))
PATH_RE = re.compile(rb"(.{4})(.{4})(.)([a-zA-Z]:\\)", re.S)


def unpack(d, outdir):
    """Unpacks the installer bytes d into outdir; returns the relative paths written."""
    import pefile
    pe = pefile.PE(data=d, fast_load=True)
    p = max(s.PointerToRawData + s.SizeOfRawData for s in pe.sections)
    assert d[p:p + 7] == MAGIC, "not a Setup Factory 4 installer"
    n = d[p + 7]
    p += 8
    setup = {}
    for _ in range(n):
        name = d[p:p + 16].split(b"\0")[0].decode()
        size = struct.unpack_from("<I", d, p + 16)[0]
        setup[name], _ = blast.explode(d, p + 24)
        p += 24 + size
    script = setup["irsetup.dat"]
    start = script.find(b"CFileInfo")
    files = []
    for m in PATH_RE.finditer(script, start):
        ln = m.group(3)[0]
        path = script[m.start(4):m.start(4) + ln].decode("latin-1")
        size, crc = struct.unpack("<II", m.group(1) + m.group(2))
        files.append((path, size, crc))
    root = os.path.commonpath([f[0].lower() for f in files])
    written = []
    for path, size, crc in files:
        rel = path[len(root) + 1:].replace("\\", "/")
        data, end = blast.explode(d, p)
        assert end - p == size, (rel, end - p, size)
        if zlib.crc32(data) != crc:
            raise ValueError(f"CRC mismatch: {rel}")
        p += size
        out = os.path.join(outdir, rel)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        with open(out, "wb") as f:
            f.write(data)
        written.append(rel)
    print(f"{len(files)} files, end {p:#x} of {len(d):#x}")
    return written


if __name__ == "__main__":
    unpack(open(sys.argv[1], "rb").read(), sys.argv[2])
