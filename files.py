# Makes a disk in RYGAN's own format (kernel/files.c), with a list of files in it: python3 files.py files.img compiler=build/compiler
# RYGAN's CD has one with everything that RYGAN copies to its own disk when it needs that.
import os
import struct
import sys

FILES, SECTOR, CD_SECTOR = 4096, 512, 2048
image, folders = sys.argv[1], [folder.split("=", 1) for folder in sys.argv[2:]]
label = b"This disk belongs to the operating system RYGAN and has files on it, version 2.\n"
entries, data = [], b""
start = CD_SECTOR + FILES * 128  # each file starts with a new sector of the CD, so that RYGAN can copy them straight from there
for folder, place in folders:
    for path, inner, names in os.walk(place):
        inner.sort()
        for name in sorted(names):
            file = os.path.join(path, name)
            with open(file, "rb") as f:
                content = f.read()
            name = f"{folder}/{os.path.relpath(file, place)}".encode()
            assert len(name) < 104, f"{name} is too long for RYGAN"
            entries.append(struct.pack("<104sQQQ", name, len(content), (start + len(data)) // SECTOR, int(os.path.getmtime(file))))
            data += content + bytes(-len(content) % CD_SECTOR)
assert len(entries) <= FILES, "these are more files than fit in RYGAN's list"
with open(image, "wb") as f:
    f.write(struct.pack("<384x112sQ8x", label, CD_SECTOR // SECTOR).ljust(CD_SECTOR, b"\0"))
    f.write(b"".join(entries).ljust(FILES * 128, b"\0") + data)
