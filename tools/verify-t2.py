"""Checks the converter's writers.

    python -I tools/verify-t2.py [--data <HuniePop_Data>] [--reconvert]

1. Page encoding: a synthetic page encoded by nectar-convert equals tex3ds's
   output byte for byte in RGBA8, ETC1 and ETC1A4 (alpha truncated like
   tex3ds for this comparison only).
2. The title, converted to work/t2/content (reused unless --reconvert): every
   file parses with an independent reader here (container, alignment, pages,
   sprites, quads, names, nodes, components, cross-references).
3. Every page of the title as written: tex3ds encodes the same pixels (the
   dumped page PNG) and the bytes match. ETC1A4 color halves must match
   tex3ds; alpha halves must match the converter's rounding rule.

Needs Pillow, numpy, the host build and devkitPro's tex3ds. Exit code 0 only
if everything passes. Outputs stay in work/ (git-ignored).
"""

import argparse
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
TOOL = ROOT / "build" / "host" / "tools" / "nectar-convert" / "nectar-convert.exe"
TEX3DS = Path(r"C:\devkitPro\tools\bin\tex3ds.exe")
MINGW = Path(os.environ.get("LOCALAPPDATA", "")) / "Programs" / "CLion" / "bin" / "mingw" / "bin"
WORK = ROOT / "work" / "t2"

FORMATS = {0: "rgba8", 1: "etc1", 2: "etc1a4"}
BPP_X2 = {0: 8, 1: 1, 2: 2}  # bytes per pixel times two
problems = []


def problem(text):
    problems.append(text)
    if len(problems) <= 40:
        print("  PROBLEM", text)


def run(cmd, **kw):
    env = dict(os.environ)
    env["PATH"] = str(MINGW) + os.pathsep + env.get("PATH", "")
    return subprocess.run([str(c) for c in cmd], capture_output=True, text=True, env=env, **kw)


def tex3ds(png, fmt, out):
    r = run([TEX3DS, "-f", fmt, "-q", "high", "-z", "none", "-r", "-o", out, png])
    if r.returncode != 0:
        problem(f"tex3ds failed on {png}: {r.stderr.strip()}")
        return None
    return Path(out).read_bytes()[4:]  # 4-byte header even with -r


def fnv(s):
    h = 2166136261
    for b in s.encode("utf-8"):
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


# ---- Container reader (independent of the C++ one) ------------------------------------

class Container:
    def __init__(self, path, kind, version):
        self.path = path
        self.data = Path(path).read_bytes()
        d = self.data
        magic, k, ver, count, size, conv, src = struct.unpack_from("<4s4sHHIII", d, 0)
        self.ok = magic == b"NCTR" and k == kind and ver == version and size == len(d)
        if not self.ok:
            problem(f"{path}: bad header ({magic} {k} v{ver}, size {size} vs {len(d)})")
        self.sections = {}
        for i in range(count):
            sid, off, sz, _ = struct.unpack_from("<4sIII", d, 32 + 16 * i)
            if off % 128 or off + sz > len(d):
                problem(f"{path}: section {sid} at {off}+{sz} misaligned or outside the file")
            self.sections[sid] = (off, sz)

    def array(self, sid, fmt):
        off, sz = self.sections.get(sid, (0, 0))
        n = struct.calcsize(fmt)
        if sz % n:
            problem(f"{self.path}: section {sid} size {sz} isn't a multiple of {n}")
        return [struct.unpack_from(fmt, self.data, off + i * n) for i in range(sz // n)]

    def string(self, offset):
        off, sz = self.sections[b"STR "]
        end = self.data.index(b"\0", off + offset)
        return self.data[off + offset:end].decode("utf-8")


def check_sheet(path):
    c = Container(path, b"SHT ", 1)
    if not c.ok:
        return None
    (name, nsprites, npages, nquads, variant, _), = c.array(b"SHTI", "<IHHHBB")
    pages = c.array(b"PAGE", "<HHBBHII")
    sprites = c.array(b"SPRT", "<IIHHB3x4fI")
    quads = c.array(b"QUAD", "<BBH4f4H")
    names = c.array(b"NAME", "<IHH")
    pxl_off, pxl_size = c.sections.get(b"PXL ", (0, 0))
    if (len(pages), len(sprites), len(quads)) != (npages, nsprites, nquads):
        problem(f"{path}: counts in SHTI don't match the sections")
    shared = Path(path).with_name("shared.sht")
    for i, (w, h, fmt, flags, _, off, size) in enumerate(pages):
        if w & (w - 1) or h & (h - 1) or not (8 <= w <= 1024 and 8 <= h <= 1024):
            problem(f"{path}: page {i} is {w}x{h}")
        if flags & 2:
            # The scene's shared sheet's page (sprites.md §7): same size, no pixels here.
            if size or not shared.exists() or Path(path).name == "shared.sht":
                problem(f"{path}: page {i} is marked shared but has pixels or no shared sheet")
            else:
                spages = Container(shared, b"SHT ", 1).array(b"PAGE", "<HHBBHII")
                if off >= len(spages) or (spages[off][0], spages[off][1]) != (w, h):
                    problem(f"{path}: page {i} refers to shared page {off}, which isn't {w}x{h}")
            continue
        if fmt not in FORMATS or size != w * h * BPP_X2[fmt] // 2:
            problem(f"{path}: page {i} format {fmt} size {size} for {w}x{h}")
        if off % 128 or off < pxl_off or off + size > pxl_off + pxl_size:
            problem(f"{path}: page {i} data at {off} outside PXL or misaligned")
        if not flags & 1:
            problem(f"{path}: page {i} isn't marked premultiplied")
    present = 0
    for i, (nh, ns, first, count, flags, x0, y0, x1, y1, solid) in enumerate(sprites):
        if fnv(c.string(ns)) != nh:
            problem(f"{path}: sprite {i} name hash doesn't match its name")
        if flags & 2:
            present += 1
            if not flags & 1 and count == 0:
                problem(f"{path}: sprite {c.string(ns)} present but has no quads")
            if not (x0 < x1 and y0 < y1):
                problem(f"{path}: sprite {c.string(ns)} has empty bounds")
        if first + count > len(quads):
            problem(f"{path}: sprite {i} quads out of range")
        for q in quads[first:first + count]:
            page, _, _, qx0, qy0, qx1, qy1, u0, v0, u1, v1 = q
            if page >= len(pages) or not (u0 < u1 and v0 < v1):
                problem(f"{path}: sprite {c.string(ns)} has a bad quad {q}")
            if qx0 < x0 - 0.01 or qx1 > x1 + 0.01 or qy0 < y0 - 0.01 or qy1 > y1 + 0.01:
                problem(f"{path}: sprite {c.string(ns)} quad outside its bounds")
    hashes = [n[0] for n in names]
    if hashes != sorted(hashes) or len(names) != nsprites:
        problem(f"{path}: NAME isn't sorted or incomplete")
    return {"name": c.string(name), "sprites": nsprites, "present": present, "pages": pages}


def check_scene(path, sheets):
    c = Container(path, b"SCN ", 1)
    if not c.ok:
        return
    (name, nnodes, ncoll, nspr, ntxt, nbtn, _), = c.array(b"SCNI", "<IHHHHHH")
    nodes = c.array(b"NODE", "<IIhHBBHII3f2ff")
    colls = [c.string(o) for (o,) in c.array(b"COLL", "<I")]
    sprites = c.array(b"CSPR", "<HHI2f")
    buttons = c.array(b"CBTN", "<HHBBBB")
    transitions = c.array(b"BTRN", "<BBHHH2fIII")
    if (len(nodes), len(colls), len(sprites), len(buttons)) != (nnodes, ncoll, nspr, nbtn):
        problem(f"{path}: counts in SCNI don't match the sections")
    children = [0] * len(nodes)
    for i, n in enumerate(nodes):
        nh, ns, parent, child_count, active, comp, comp_index = n[:7]
        if fnv(c.string(ns)) != nh:
            problem(f"{path}: node {i} name hash")
        if not (-1 <= parent < i) or (parent == -1) != (i == 0):
            problem(f"{path}: node {i} parent {parent} isn't before it (depth-first)")
        if parent >= 0:
            children[parent] += 1
        if comp == 1 and comp_index >= len(sprites):
            problem(f"{path}: node {i} sprite component out of range")
    for i, n in enumerate(nodes):
        if n[3] != children[i]:
            problem(f"{path}: node {i} child count {n[3]} vs {children[i]}")
    # Nodes the layout hides keep their components but get no textures:
    # only visible sprites need a sheet.
    paths = []
    for i, n in enumerate(nodes):
        name = c.string(n[1])
        paths.append(name if n[2] < 0 else paths[n[2]] + "/" + name)
    hidden_paths = set()
    for line in (ROOT / "layouts" / "title.txt").read_text(encoding="utf-8").splitlines():
        parts = line.split("#", 1)[0].split() if not line.lstrip().startswith("fill") else []
        if len(parts) >= 3 and parts[0] == "node" and "hide" in parts[2:]:
            hidden_paths.add(parts[1])
    hidden = [False] * len(nodes)
    for i, n in enumerate(nodes):
        hidden[i] = paths[i] in hidden_paths or (n[2] >= 0 and hidden[n[2]])
    sprite_node = {n[6]: i for i, n in enumerate(nodes) if n[5] == 1}
    unused = 0
    for k, (coll, sprite, rgba, sx, sy) in enumerate(sprites):
        cname = colls[coll]
        if any(s["name"] == cname and sprite < s["sprites"] for s in sheets):
            continue
        if hidden[sprite_node.get(k, 0)]:
            unused += 1
            continue
        problem(f"{path}: sprite {sprite} of {cname} (visible) has no sheet")
    if unused:
        print(f"   {unused} sprite(s) only on nodes the layout hides: no textures, as intended")
    for node, first, over, down, disable, _ in buttons:
        if node >= len(nodes) or first + over + down + disable > len(transitions):
            problem(f"{path}: button out of range")
    print(f"   {Path(path).name}: {len(nodes)} nodes, {len(sprites)} sprites, {ntxt} texts, "
          f"{len(buttons)} buttons, {len(transitions)} transitions, collections {colls}")


def check_dumped_pages(dump):
    count = 0
    for png in sorted(dump.rglob("*.png")):
        fmt = png.stem.rsplit("_", 1)[1]
        ours = png.with_suffix(".bin").read_bytes()
        theirs = tex3ds(png, fmt, png.with_suffix(".tex3ds"))
        if theirs is None:
            continue
        count += 1
        if len(ours) != len(theirs):
            problem(f"{png.name}: {len(ours)} bytes vs tex3ds {len(theirs)}")
            continue
        if fmt != "etc1a4":
            if ours != theirs:
                problem(f"{png.name}: differs from tex3ds in {sum(a != b for a, b in zip(ours, theirs))} bytes")
            continue
        # ETC1A4: colors must match tex3ds; alpha must follow our rounding rule.
        o = np.frombuffer(ours, np.uint8).reshape(-1, 16)
        t = np.frombuffer(theirs, np.uint8).reshape(-1, 16)
        if not np.array_equal(o[:, 8:], t[:, 8:]):
            problem(f"{png.name}: ETC1 color blocks differ from tex3ds")
        img = np.asarray(Image.open(png).convert("RGBA")).astype(np.int64)
        h, w = img.shape[:2]
        expect = bytearray()
        for ty in range(0, h, 8):
            for tx in range(0, w, 8):
                for ox, oy in ((0, 0), (4, 0), (0, 4), (4, 4)):
                    block = img[ty + oy:ty + oy + 4, tx + ox:tx + ox + 4, 3]
                    a4 = (block * 15 + 127) // 255
                    bits = 0
                    for x in range(4):
                        for y in range(4):
                            bits |= int(a4[y, x]) << (4 * (x * 4 + y))
                    expect += bits.to_bytes(8, "little")
        if bytes(o[:, :8].tobytes()) != bytes(expect):
            problem(f"{png.name}: ETC1A4 alpha doesn't follow the rounding rule")
        png.with_suffix(".tex3ds").unlink(missing_ok=True)
    print(f"   {count} pages compared with tex3ds")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", default=r"C:\GOG Games\HuniePop\HuniePop_Data")
    ap.add_argument("--reconvert", action="store_true")
    args = ap.parse_args()
    if not TOOL.exists():
        sys.exit(f"build the host tools first ({TOOL} missing)")

    print("1. Synthetic page vs tex3ds")
    enc = WORK / "encode"
    enc.mkdir(parents=True, exist_ok=True)
    if run([TOOL, "encode-test", enc]).returncode != 0:
        problem("encode-test failed")
    for fmt in ("rgba8", "etc1", "etc1a4"):
        theirs = tex3ds(enc / "encode_test.png", fmt, enc / f"tex3ds_{fmt}.bin")
        ours = (enc / f"encode_test_{fmt}.bin").read_bytes()
        same = theirs == ours
        print(f"   {fmt:7s} {'identical' if same else 'DIFFERENT'} ({len(ours)} bytes)")
        if not same:
            problem(f"synthetic {fmt} differs from tex3ds")

    content, dump = WORK / "content", WORK / "dump"
    if args.reconvert:
        # Start empty: files from an older layout (e.g. sheets nothing uses
        # any more) would otherwise survive and be checked.
        for d in (content, dump):
            if d.exists():
                shutil.rmtree(d)
    if not (content / "scenes" / "title.scn").exists():
        print("   converting the title (a few minutes: ETC1 at high quality)...")
        r = run([TOOL, "convert-title", args.data, content, "--dump", dump], cwd=ROOT)
        if r.returncode != 0:
            problem(f"convert-title failed: {r.stderr.strip()}")
            return 1

    print("2. Converted files parse")
    Container(content / "manifest.bin", b"MAN ", 1)
    sheets = []
    for sht in sorted((content / "sheets").rglob("*.sht")):
        s = check_sheet(sht)
        if s:
            sheets.append(s)
            print(f"   {sht.relative_to(content)}: {s['present']} of {s['sprites']} sprites, "
                  f"{len(s['pages'])} pages ({', '.join(f'{w}x{h} {FORMATS[f]}' for w, h, f, *_ in s['pages'])})")
    check_scene(content / "scenes" / "title.scn", sheets)

    print("3. Real pages vs tex3ds")
    check_dumped_pages(dump)

    print(f"\n{'PASS' if not problems else 'FAIL'}: {len(problems)} problems")
    return 0 if not problems else 1


if __name__ == "__main__":
    sys.exit(main())
