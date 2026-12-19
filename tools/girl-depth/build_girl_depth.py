# The girls in 3D as one picture each: each girl's depth file for the game,
# layouts/girl-depth/<girl>.txt (read through nectar/core/girl_depth.h).
#
# For each girl:
#   1. her looks drawn by the game's code alone (nectar-preview --girl
#      --girl-look --layers-out, 400px): every hairstyle, every outfit (both
#      extras shown), the bonus round's underwear, nude; for each, her picture
#      and each piece's coverage, back to front;
#   2. each look's depth: the depth model on her over grey, normalised inside
#      her, each shape rounded back to its edges (her outline among them), as
#      the gallery photos are; then lined up with her first look's on the skin
#      both show (a straight-line fit), and her touch-ups if she has a file
#      (touchups/<girl>-touchup.txt: bump, oval, cap; screen px of her place
#      on a talk);
#   3. each piece of art's depth from the look that shows most of it (where
#      something covers it there, its nearest shown point's), her face parts
#      with her head;
#   4. one grid over her, a point every 4 px (her stage units), and a patch of
#      it for each piece of art where it is.
#
#   work/depth-venv/Scripts/python.exe tools/girl-depth/build_girl_depth.py [girl ...]
#   (no names: all of them; work files go to work/girl-depth/)
import subprocess
import sys
import time
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.ndimage import distance_transform_edt, gaussian_filter, maximum_filter

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'tools/photo-depth'))
from depth_model import _session, apply_touchups  # noqa: E402

CONTENT = ROOT / 'work/t2'
WORK = ROOT / 'work/girl-depth'
OUT = ROOT / 'layouts/girl-depth'
TOUCHUPS = HERE / 'touchups'
PREVIEW = ROOT / 'build/host/tools/nectar-preview/nectar-preview.exe'
SPACING = 4.0                       # px between grid points
BASE, SPAN, NEAREST = 0.5, 1.6, 2.5  # shift = BASE + SPAN * depth, eased under NEAREST
STEPS = 60                          # the file's characters: '0' + depth * STEPS
MAX_DEPTH = (ord('~') - ord('0')) / STEPS
FACE = ('GirlFaceArt', 'GirlMouthArt', 'GirlEyesArt', 'GirlEyebrowsArt')  # with her head

HIDE = ['TransitionScreen', 'ActionMenuWindow', 'UIWindows', 'CellPhone', 'PhoneDim', 'PhoneTopStrip', 'GirlStatsUI', 'Tooltip',
        'GiftHeld', 'TapHintStylus', 'TapHintShadow', 'TapHintRipple', 'ItemTooltipContent', 'GirlUIItems', 'PhoneSettingsReloadNote',
        'MessagePhotoBack', 'PhotoGalleryUI', 'TitleUI', 'UICredits', 'RewardPop', 'CellNotifications', 'JackpotLabel',
        'PhoneHdrSideL', 'PhoneHdrSideR', 'PuzzleUI', 'AltGirl', 'Background', 'TopUI', 'GirlUI',
        'Girl/GirlSpeechBubbleNormal', 'Girl/GirlSpeechBubbleDate', 'Girl/GirlSpeechBubbleNormalPrompt', 'Girl/GirlSpeechBubbleDatePrompt']
PREFIX = ['RewardSurge', 'RewardSplash', 'ProfTop', 'MessagePhoto', 'FX_', 'Tip', 'PopLabel_', 'BurstLabel_', 'Menu']


def girls():
    # (name, hairstyle count, outfit count) from the converted girls.txt.
    out, cur = [], None
    for line in (CONTENT / 'content/girls.txt').read_text(encoding='utf-8').splitlines():
        w = line.split()
        if not w:
            continue
        if w[0] == 'girl':
            cur = [w[3].lower(), 0, 0]
            out.append(cur)
        elif w[0] == 'hairstyle' and cur:
            cur[1] += 1
        elif w[0] == 'outfit' and cur:
            cur[2] += 1
    return out


def looks(name, hairstyles, outfits):
    out = [(h, 0, 'x') for h in range(hairstyles)] + [(0, o, 'x') for o in range(1, outfits)]
    out += [(0, 0, 'b'), (0, 0, 'bu'), (0, 0, 'n')]
    if name == 'kyu':
        out.append((0, 0, 'dx'))  # her disguise at the bar
    return out


def capture(name, look):
    h, o, flags = look
    prefix = WORK / name / ('look-%d-%d-%s' % (h, o, flags))
    prefix.parent.mkdir(parents=True, exist_ok=True)
    args = [str(PREVIEW), '--root', str(CONTENT.relative_to(ROOT)), '--scene', 'location', '--console', '2ds',
            '--layout', 'layouts/location.txt', '--girl', name, '--girl-look', '%d,%d,%s' % (h, o, flags or '-'),
            '--layers-out', str(prefix.relative_to(ROOT).as_posix())]
    for x in HIDE:
        args += ['--hide', x]
    for p in PREFIX:
        args += ['--hide-prefix', p]
    r = subprocess.run(args, capture_output=True, text=True, cwd=ROOT)
    if r.returncode:
        raise RuntimeError('%s %s: %s' % (name, look, (r.stdout + r.stderr)[-400:]))
    arts, frame = [], None
    for line in r.stdout.splitlines():
        w = line.split()
        if w and w[0] == 'art':
            arts.append((w[1], w[2]))
        elif w and w[0] == 'frame':
            frame = tuple(float(v) for v in w[1:4])
    full = np.asarray(Image.open(str(prefix) + '-full.png').convert('RGBA'), np.float32) / 255
    masks = {node: np.asarray(Image.open(str(prefix) + '-%s.png' % node).convert('L'), np.float32) / 255 for node, _ in arts}
    return {'look': look, 'arts': arts, 'frame': frame, 'full': full, 'masks': masks}


def model_depth(full):
    a = full[..., 3]
    inside = a > 0.5
    h, w = a.shape
    rgb = full[..., :3] * a[..., None] + (1 - a[..., None]) * 0.5  # over grey
    sess = _session()
    inp = sess.get_inputs()[0]
    ys, xs = np.where(inside)
    x0, y0, x1, y1 = max(0, xs.min() - 8), max(0, ys.min() - 8), min(w, xs.max() + 9), min(h, ys.max() + 9)
    crop = rgb[y0:y1, x0:x1]
    s = 518.0 / max(crop.shape[:2])
    W, H = max(14, int(round(crop.shape[1] * s / 14)) * 14), max(14, int(round(crop.shape[0] * s / 14)) * 14)
    x = np.asarray(Image.fromarray((crop * 255).astype(np.uint8)).resize((W, H), Image.BICUBIC), np.float32) / 255
    x = ((x - np.array([0.485, 0.456, 0.406], np.float32)) / np.array([0.229, 0.224, 0.225], np.float32)).transpose(2, 0, 1)[None]
    dc = np.squeeze(sess.run(None, {inp.name: x})[0])
    dc = np.asarray(Image.fromarray(dc.astype(np.float32), 'F').resize((x1 - x0, y1 - y0), Image.BICUBIC), np.float32)
    d = np.zeros((h, w), np.float32)
    d[y0:y1, x0:x1] = dc
    lo, hi = np.percentile(d[inside], 2), np.percentile(d[inside], 98)
    d = np.clip((d - lo) / (hi - lo), 0, 1)
    # Rounding (depth_model.py's, scaled to each shape): her outline is an edge too.
    gy, gx = np.gradient(gaussian_filter(d, 1.5))
    edges = (np.hypot(gx, gy) > 0.045) | ~inside
    dist = distance_transform_edt(~edges)
    R = np.clip(maximum_filter(dist, size=61), 10.0, 45.0)
    A = 0.18 * 3.0 / SPAN * np.clip(R / 22.0, 0.6, 1.4)  # the photos' rounding, in px (0.18 of their 3 px span)
    t = np.clip(dist / R, 0, 1)
    return d + A * np.sqrt(1 - (1 - t) ** 2)


def topmost(cap):
    # Each pixel's front piece (an index into cap['arts']; -1 none), her face
    # parts counted as her head.
    names = [n for n, _ in cap['arts']]
    top = np.full(cap['full'].shape[:2], -1, np.int32)
    head = names.index('GirlHeadArt') if 'GirlHeadArt' in names else -1
    for k, n in enumerate(names):
        top[cap['masks'][n] > 0.5] = head if (n in FACE and head >= 0) else k
    return top


def build(name, hairstyles, outfits):
    caps = [capture(name, lk) for lk in looks(name, hairstyles, outfits)]
    touch = TOUCHUPS / ('%s-touchup.txt' % name)
    ref = None
    for cap in caps:
        d = model_depth(cap['full'])
        cap['top'] = topmost(cap)
        names = [n for n, _ in cap['arts']]
        if ref is None:
            ref = (d, cap['top'], names)
        else:
            # Lined up with the first look on her skin both show (body, head).
            rd, rtop, rnames = ref
            same = np.zeros(d.shape, bool)
            for part in ('GirlBodyArt', 'GirlHeadArt'):
                if part in names and part in rnames:
                    same |= (cap['top'] == names.index(part)) & (rtop == rnames.index(part))
            if same.sum() > 400:
                a, b = np.polyfit(d[same], rd[same], 1)
                if 0.5 < a < 2.0:
                    d = a * d + b
        cap['depth'] = apply_touchups(d, touch)
        Image.fromarray((np.clip(cap['depth'] / MAX_DEPTH, 0, 1) * 255 * (cap['full'][..., 3] > 0.5)).astype(np.uint8)).save(
            WORK / name / ('depth-%d-%d-%s.png' % cap['look']))
    # Each art: from the look that shows most of it.
    best = {}
    for cap in caps:
        for k, (node, sprite) in enumerate(cap['arts']):
            if node in FACE:
                continue
            shown = int((cap['top'] == k).sum())
            if shown > best.get(sprite, (-1, None, None))[0]:
                best[sprite] = (shown, cap, k)
    fx, fy, scale = caps[0]['frame']
    # The grid: over every art's coverage, a point every SPACING px.
    union = np.zeros(caps[0]['full'].shape[:2], bool)
    for cap in caps:
        for m in cap['masks'].values():
            union |= m > 0.5
    ys, xs = np.where(union)
    bx0, by0 = float(xs.min()), float(ys.min())
    cols = int(np.ceil((xs.max() + 1 - bx0) / SPACING)) + 1
    rows = int(np.ceil((ys.max() + 1 - by0) / SPACING)) + 1
    px = bx0 + SPACING * np.arange(cols)
    py = by0 + SPACING * np.arange(rows)
    H, W = union.shape
    ix = np.clip(np.floor(px).astype(int), 0, W - 1)
    iy = np.clip(np.floor(py).astype(int), 0, H - 1)
    onscreen = (px[None, :] < W) & (py[:, None] < H)
    lines = ['# Nectar: %s in 3D as one picture.' % name,
             '# Her grid in stage units (her art\'s space): first point, step, columns, rows; then each piece',
             "# of art's patch: its place on the grid and depth = (char - '0') / %d, '.' where it isn't." % STEPS,
             'girl-depth 1',
             'grid %.3f %.3f %.4f %d %d' % ((bx0 - fx) / scale, (by0 - fy) / scale, SPACING / scale, cols, rows),
             'shift %g %g %g' % (BASE, SPAN, NEAREST)]
    patches = 0
    for sprite in sorted(best):
        shown, cap, k = best[sprite]
        node = cap['arts'][k][0]
        mask = cap['masks'][node].copy()
        if node == 'GirlHeadArt':
            for f in FACE:
                if f in cap['masks']:
                    mask = np.maximum(mask, cap['masks'][f])
        region = mask > 0.5
        # Where it shows in that look its own depth; covered, the nearest shown.
        mine = cap['top'] == k
        if not mine.any():
            continue
        _, (ny, nx) = distance_transform_edt(~mine, return_indices=True)
        d = cap['depth'][ny, nx]
        g = d[np.ix_(iy, ix)]
        m = region[np.ix_(iy, ix)] & onscreen
        if not m.any():
            continue
        rr, cc = np.where(m)
        r0, r1, c0, c1 = rr.min(), rr.max() + 1, cc.min(), cc.max() + 1
        q = np.clip(np.round(g[r0:r1, c0:c1] * STEPS), 0, ord('~') - ord('0')).astype(int)
        mm = m[r0:r1, c0:c1]
        lines.append('patch %s %d %d %d %d' % (sprite, c0, r0, c1 - c0, r1 - r0))
        lines += [''.join(chr(ord('0') + int(v)) if on else '.' for v, on in zip(row, mrow)) for row, mrow in zip(q, mm)]
        patches += 1
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / ('%s.txt' % name)).write_text('\n'.join(lines) + '\n', encoding='ascii', newline='\n')
    return len(caps), patches, cols, rows


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    wanted = set(sys.argv[1:])
    start = time.time()
    for name, hairstyles, outfits in girls():
        if wanted and name not in wanted:
            continue
        t = time.time()
        n, patches, cols, rows = build(name, hairstyles, outfits)
        print('%-8s %2d looks, %2d pieces of art, grid %dx%d (%.0f s)' % (name, n, patches, cols, rows, time.time() - t), flush=True)
    print('%.0f s' % (time.time() - start))


if __name__ == '__main__':
    main()
