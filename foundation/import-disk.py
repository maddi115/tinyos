# import-disk.py - copy the files out of an old maddis-os disk.img. The disk is only read.
import os, re, struct, sys

disk, out = sys.argv[1], sys.argv[2]
raw = open(disk, "rb").read()
FOLDER, FILE = 20, 1052                                  # see `fs` in kernel.c
if len(raw) < 8 + 8 * FOLDER + 16 * FILE or raw[:4] != b"MDOS":
    sys.exit(0)

def word(b):
    s = b.split(b"\0")[0].decode("ascii", "replace")
    return re.sub(r"[^A-Za-z0-9._-]", "_", s).lstrip(".") or "unnamed"

folders = {0: ""}
for i in range(1, 8):
    used, name = struct.unpack_from("<i16s", raw, 8 + i * FOLDER)
    if used: folders[i] = word(name)
n = 0
for i in range(16):
    used, folder, name, data, size = struct.unpack_from("<ii16s1024si", raw, 8 + 8 * FOLDER + i * FILE)
    if not used or folder not in folders: continue
    d = os.path.join(out, folders[folder])
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, word(name)), "wb") as f: f.write(data[:max(0, min(size, 1023))])
    n += 1
if n: print(f"copied {n} files from the old maddis-os into files/from-maddis-os")
