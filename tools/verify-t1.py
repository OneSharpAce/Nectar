"""Checks the Unity reader against an AssetRipper export.

    python -I tools/verify-t1.py [--data <HuniePop_Data>] [--export <ExportedProject>]

1. `nectar-convert unity-check`: every supported object in the packed files
   reads exactly (no bytes left, no errors).
2. The title screen prefab (Resources/prefabs/ui/titlescreen): the same
   GameObject paths as the export, with the same transforms, and every
   script field of every component equal (references compared as
   null / non-null, since IDs differ between the two).
3. The title sprite collection: every sprite definition equal, and its
   atlas decoded by nectar-convert equal to the exported PNG, pixel for pixel.
4. One DXT5 texture decoded equal to its exported PNG.

Outputs go to work/t1/ (git-ignored). Needs Pillow and numpy. Exit code 0
only if everything matches.
"""

import argparse
import json
import math
import os
import re
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
TOOL = ROOT / "build" / "host" / "tools" / "nectar-convert" / "nectar-convert.exe"
MINGW = Path(os.environ.get("LOCALAPPDATA", "")) / "Programs" / "CLion" / "bin" / "mingw" / "bin"
WORK = ROOT / "work" / "t1"

# MonoBehaviour fields in the YAML that aren't script fields.
HEADER_KEYS = {
    "m_ObjectHideFlags", "m_PrefabParentObject", "m_PrefabInternal", "m_GameObject",
    "m_Enabled", "m_EditorHideFlags", "m_Script", "m_Name", "m_EditorClassIdentifier",
}

problems = []


def problem(text):
    problems.append(text)
    if len(problems) <= 40:
        print("  MISMATCH", text)


# ---- Unity YAML (the subset Unity/AssetRipper write) ----------------------------

def split_flow(text):
    """Split 'a: 1, b: {c: 2}' at top-level commas."""
    parts, depth, cur, quote = [], 0, "", None
    for ch in text:
        if quote:
            cur += ch
            if ch == quote:
                quote = None
            continue
        if ch in "'\"":
            quote = ch
        elif ch in "{[":
            depth += 1
        elif ch in "}]":
            depth -= 1
        elif ch == "," and depth == 0:
            parts.append(cur.strip())
            cur = ""
            continue
        cur += ch
    if cur.strip():
        parts.append(cur.strip())
    return parts


def scalar(text):
    text = text.strip()
    if text.startswith("{") and text.endswith("}"):
        out = {}
        for part in split_flow(text[1:-1]):
            k, _, v = part.partition(":")
            out[k.strip()] = scalar(v)
        return out
    if text.startswith("[") and text.endswith("]"):
        return [scalar(p) for p in split_flow(text[1:-1])]
    if len(text) >= 2 and text[0] == text[-1] and text[0] in "'\"":
        body = text[1:-1]
        return body.replace("''", "'") if text[0] == "'" else bytes(body, "utf-8").decode("unicode_escape")
    if re.fullmatch(r"[-+]?\d{1,18}", text):
        return int(text)
    if re.fullmatch(r"[0-9a-f]{19,}", text):
        return text  # packed array (see packed_ints); keep its leading zeros
    try:
        return float(text)
    except ValueError:
        return text


def indent_of(line):
    return len(line) - len(line.lstrip(" "))


def parse_block(lines, i, indent):
    """Parse a mapping or sequence whose lines start at `indent`."""
    if i < len(lines) and indent_of(lines[i]) == indent and lines[i].lstrip().startswith("- "):
        seq = []
        while i < len(lines) and indent_of(lines[i]) == indent and lines[i].lstrip().startswith("- "):
            item = lines[i][indent + 2:]
            if re.match(r"^[^{\['\"][^:]*:( |$)", item):
                # A mapping item: re-read its first line as a key at indent + 2.
                lines[i] = " " * (indent + 2) + item
                value, i = parse_block(lines, i, indent + 2)
            else:
                value, i = scalar(item), i + 1
            seq.append(value)
        return seq, i
    out = {}
    while i < len(lines) and indent_of(lines[i]) == indent and not lines[i].lstrip().startswith("- "):
        key, _, rest = lines[i].strip().partition(":")
        rest = rest.strip()
        i += 1
        if rest and rest[0] in "'\"" and (len(rest) == 1 or rest[-1] != rest[0]):
            # Quoted scalar folded over several lines.
            while i < len(lines) and not (rest[-1] == rest[0] and len(rest) > 1):
                rest += " " + lines[i].strip()
                i += 1
            out[key] = scalar(rest)
        elif rest:
            # Plain scalar, possibly continued on more-indented lines.
            while i < len(lines) and indent_of(lines[i]) > indent and not lines[i].lstrip().startswith("- ") \
                    and ":" not in lines[i]:
                rest += " " + lines[i].strip()
                i += 1
            out[key] = scalar(rest)
        elif i < len(lines) and indent_of(lines[i]) > indent:
            out[key], i = parse_block(lines, i, indent_of(lines[i]))
        elif i < len(lines) and indent_of(lines[i]) == indent and lines[i].lstrip().startswith("- "):
            out[key], i = parse_block(lines, i, indent)
        else:
            out[key] = ""
    return out, i


def read_unity_yaml(path):
    """{file_id: (class_name, fields)} for every document in a Unity YAML file."""
    docs = {}
    text = Path(path).read_text(encoding="utf-8")
    for chunk in re.split(r"^--- ", text, flags=re.M)[1:]:
        head, _, body = chunk.partition("\n")
        m = re.match(r"!u!(\d+) &(-?\d+)", head)
        if not m:
            continue
        lines = [l for l in body.split("\n") if l.strip()]
        if not lines:
            continue
        class_name = lines[0].rstrip(":")
        fields, _ = parse_block(lines, 1, 2) if len(lines) > 1 else ({}, 1)
        docs[int(m.group(2))] = (class_name, fields)
    return docs


# ---- Comparison ---------------------------------------------------------------

def packed_ints(text, count):
    """AssetRipper writes int arrays as one hex string of little-endian int32s
    (short ones can lose leading zeros if read as a number: pad back)."""
    text = text.rjust(count * 8, "0")
    if len(text) != count * 8 or not re.fullmatch(r"[0-9a-f]*", text):
        return text
    return [int.from_bytes(bytes.fromhex(text[i:i + 8]), "little", signed=True) for i in range(0, len(text), 8)]


def close(a, b):
    return math.isclose(float(a), float(b), rel_tol=1e-6, abs_tol=1e-6)


def compare(ours, theirs, where):
    """Our JSON value against the YAML value."""
    if isinstance(ours, dict) and set(ours) == {"fileID", "pathID"}:
        theirs_null = isinstance(theirs, dict) and theirs.get("fileID", 0) == 0
        if (ours["pathID"] == 0) != theirs_null:
            problem(f"{where}: reference null-ness differs ({ours} vs {theirs})")
        return
    if isinstance(ours, list) and isinstance(theirs, dict):
        theirs = list(theirs.values())  # vectors, colors, rects
    if isinstance(ours, list) and isinstance(theirs, (str, int)) and theirs != "":
        theirs = packed_ints(str(theirs), len(ours))
    if isinstance(ours, dict) and isinstance(theirs, dict):
        for k, v in ours.items():
            if k not in theirs:
                problem(f"{where}.{k}: missing from the export")
                continue
            compare(v, theirs[k], f"{where}.{k}")
        for k in theirs:
            if k not in ours and k not in HEADER_KEYS:
                problem(f"{where}.{k}: in the export, not read by us")
        return
    if isinstance(ours, list):
        if theirs == "" or theirs is None:
            theirs = []
        if not isinstance(theirs, list) or len(ours) != len(theirs):
            problem(f"{where}: list length {len(ours)} vs {len(theirs) if isinstance(theirs, list) else theirs!r}")
            return
        for n, (a, b) in enumerate(zip(ours, theirs)):
            compare(a, b, f"{where}[{n}]")
        return
    if isinstance(ours, bool):
        ours = int(ours)
    if isinstance(ours, str):
        if " ".join(ours.split()) != " ".join(str(theirs).split()):
            problem(f"{where}: {ours[:60]!r} vs {str(theirs)[:60]!r}")
        return
    if isinstance(theirs, str) or not close(ours, theirs):
        problem(f"{where}: {ours!r} vs {theirs!r}")


# ---- Steps ----------------------------------------------------------------------

def run_tool(*args, capture=True):
    env = dict(os.environ)
    env["PATH"] = str(MINGW) + os.pathsep + env.get("PATH", "")
    result = subprocess.run([str(TOOL), *args], capture_output=capture, text=True, env=env)
    return result


def yaml_tree(docs):
    """{path: (gameobject_fields, transform_fields, [component docs])} from a prefab's documents."""
    transforms = {fid: f for fid, (c, f) in docs.items() if c == "Transform"}
    by_go = {f["m_GameObject"]["fileID"]: (fid, f) for fid, f in transforms.items()}
    out = {}

    def walk(tid, parent):
        t = transforms[tid]
        go_id = t["m_GameObject"]["fileID"]
        go = docs[go_id][1]
        path = go["m_Name"] if not parent else parent + "/" + go["m_Name"]
        comps = []
        for entry in go["m_Component"]:
            (cls, ref), = entry.items()
            if int(cls) != 4:
                comps.append((int(cls), docs.get(ref["fileID"], (None, {}))[1]))
        if path in out:
            problem(f"duplicate path in export: {path}")
        out[path] = (go, t, comps)
        for child in t.get("m_Children") or []:
            walk(child["fileID"], path)

    roots = [fid for fid, f in transforms.items() if f["m_Father"]["fileID"] == 0]
    for r in roots:
        walk(r, "")
    return out


def check_title_tree(data, export):
    print("2. Title screen prefab vs export")
    res = run_tool("unity-tree", str(data), "res:prefabs/ui/titlescreen")
    if res.returncode != 0:
        problem(f"unity-tree failed: {res.stderr.strip()}")
        return None
    ours = {node["path"]: node for node in json.loads(res.stdout)}
    theirs = yaml_tree(read_unity_yaml(export / "Assets" / "Resources" / "prefabs" / "ui" / "TitleScreen.prefab"))

    if set(ours) != set(theirs):
        for p in sorted(set(ours) - set(theirs)):
            problem(f"path only in ours: {p}")
        for p in sorted(set(theirs) - set(ours)):
            problem(f"path only in export: {p}")

    fields_compared = 0
    for path in sorted(set(ours) & set(theirs)):
        node = ours[path]
        go, t, comps = theirs[path]
        compare(node["active"], go["m_IsActive"], f"{path}.active")
        compare(node["position"], t["m_LocalPosition"], f"{path}.position")
        compare(node["rotation"], t["m_LocalRotation"], f"{path}.rotation")
        compare(node["scale"], t["m_LocalScale"], f"{path}.scale")
        if len(node["components"]) != len(comps):
            problem(f"{path}: {len(node['components'])} components vs {len(comps)}")
            continue
        for mine, (cls, doc) in zip(node["components"], comps):
            if mine.get("class") != cls:
                problem(f"{path}: component class {mine.get('class')} vs {cls}")
                continue
            if cls == 114:
                if not mine.get("exact"):
                    problem(f"{path}: {mine.get('script')} not read exactly ({mine.get('error', '')})")
                compare(mine["fields"], doc, f"{path}<{mine.get('script')}>")
                fields_compared += len(mine["fields"])
    print(f"   {len(ours)} objects, {fields_compared} script fields compared")
    return ours


def check_collection(data, export, tree):
    print("3. Title sprite collection and atlas vs export")
    # The collection the title's sprites use (most common reference).
    refs = {}
    for node in tree.values():
        for c in node["components"]:
            col = (c.get("fields") or {}).get("collection")
            if isinstance(col, dict) and col.get("pathID"):
                key = (c["file"], col["fileID"], col["pathID"])
                refs[key] = refs.get(key, 0) + 1
    (file, file_id, path_id), count = max(refs.items(), key=lambda kv: kv[1])
    # fileID 1 in resources.assets is its first external, sharedassets0.assets.
    target_file = file if file_id == 0 else "sharedassets0.assets"
    res = run_tool("unity-object", str(data), f"{target_file}:{path_id}")
    if res.returncode != 0:
        problem(f"collection read failed: {res.stderr.strip()}")
        return
    collection = json.loads(res.stdout)
    if not collection.get("exact"):
        problem("collection not read exactly")

    docs = read_unity_yaml(export / "Assets" / "GameObject" / "TitleScreenSpriteCollection.prefab")
    yaml_collection = next(f for c, f in docs.values() if c == "MonoBehaviour")
    compare(collection["fields"], yaml_collection, "TitleScreenSpriteCollection")
    print(f"   {len(collection['fields']['spriteDefinitions'])} sprite definitions compared "
          f"({count} title components use it)")

    # The atlas: textures[0], against the PNG whose .meta has the guid the export references.
    tex_ref = collection["fields"]["textures"][0]
    tex_file = target_file if tex_ref["fileID"] == 0 else "sharedassets0.assets"
    WORK.mkdir(parents=True, exist_ok=True)
    out_png = WORK / "title_atlas.png"
    res = run_tool("unity-texture", str(data), f"{tex_file}:{tex_ref['pathID']}", str(out_png))
    if res.returncode != 0:
        problem(f"atlas decode failed: {res.stderr.strip()}")
        return
    guid = yaml_collection["textures"][0]["guid"]
    meta = next(p for p in (export / "Assets" / "Texture2D").glob("*.meta")
                if f"guid: {guid}" in p.read_text(encoding="utf-8"))
    ref_png = meta.with_suffix("")
    a = np.asarray(Image.open(out_png).convert("RGBA"))
    b = np.asarray(Image.open(ref_png).convert("RGBA"))
    if a.shape != b.shape:
        problem(f"atlas size {a.shape} vs {ref_png.name} {b.shape}")
        return
    diff = np.abs(a.astype(np.int16) - b.astype(np.int16))
    if diff.max() != 0:
        problem(f"atlas differs from {ref_png.name}: {int((diff.max(axis=2) > 0).sum())} pixels, max {diff.max()}")
    print(f"   atlas {a.shape[1]}x{a.shape[0]} vs {ref_png.name}: "
          f"{'identical' if diff.max() == 0 else 'DIFFERENT'}")


def check_dxt5(data, export):
    """One DXT5 (format 12) texture, decoded by us, against the export: the
    title atlas is uncompressed, so this covers the BC3 decoder."""
    print("4. DXT5 decode vs export")
    res = run_tool("unity-object", str(data), "resources.assets:53")
    info = json.loads(res.stdout) if res.returncode == 0 else {}
    if info.get("format") != 12:
        problem(f"resources.assets:53 is no longer a DXT5 texture: {info}")
        return
    out_png = WORK / "dxt5_sample.png"
    WORK.mkdir(parents=True, exist_ok=True)
    if run_tool("unity-texture", str(data), "resources.assets:53", str(out_png)).returncode != 0:
        problem("DXT5 decode failed")
        return
    a = np.asarray(Image.open(out_png).convert("RGBA")).astype(np.int16)
    # AssetRipper's file names don't say which object they came from: find
    # the export PNG of the same size that matches.
    for p in sorted((export / "Assets" / "Texture2D").glob("*.png")):
        im = Image.open(p)
        if im.size == (a.shape[1], a.shape[0]) and \
                np.array_equal(a, np.asarray(im.convert("RGBA")).astype(np.int16)):
            print(f"   {info['width']}x{info['height']} identical to {p.name}")
            return
    problem("DXT5 sample matches no exported PNG exactly")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", default=r"C:\GOG Games\HuniePop\HuniePop_Data")
    ap.add_argument("--export", default=r"C:\GOG Games\HuniePopAssets\ExportedProject")
    args = ap.parse_args()
    data, export = Path(args.data), Path(args.export)
    if not TOOL.exists():
        sys.exit(f"build the host tools first: ./tools/build.ps1 test ({TOOL} missing)")

    print("1. unity-check")
    res = run_tool("unity-check", str(data))
    print("   " + res.stdout.strip().replace("\n", "\n   "))
    if res.returncode != 0:
        problem("unity-check reported problems")

    tree = check_title_tree(data, export)
    if tree:
        check_collection(data, export, tree)
    check_dxt5(data, export)

    print(f"\n{'PASS' if not problems else 'FAIL'}: {len(problems)} mismatches")
    return 0 if not problems else 1


if __name__ == "__main__":
    sys.exit(main())
