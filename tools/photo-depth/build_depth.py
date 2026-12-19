# The gallery photos in 3D: every photo's depth file for the game,
# layouts/depth/<photo>.txt (read through nectar/core/photo_depth.h).
#
# For each photo (the censored "_cen" copies share their uncensored one's):
#   1. the photo as the top screen shows it (nectar-preview, from converted
#      content: work/t2 by default), 320 x 240;
#   2. its depth (depth_model.py: the model, the rounding, touchups/);
#   3. the depth over the picture's own place (inside any letterbox bars) as
#      a grid of points, each its shift per eye at the full 3D slider:
#      FAR px at depth 0 .. NEAR px at depth 1; the side columns pinned at 0
#      (the frame's edges straight: a window onto the picture);
#   4. the grid's cells merged greedily into rectangles wherever every point
#      inside lies within TOL px of the rectangle's own bilinear surface
#      (flat or evenly sloped parts become one quad; the game draws a flat
#      copy under the mesh, so the hairline seams where a big cell meets
#      small ones never show the backdrop).
#
#   work/depth-venv/Scripts/python.exe tools/photo-depth/build_depth.py [name ...]
#   (no names: all of them; work files go to work/photo-depth/)
import subprocess
import sys
import time
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
from depth_model import depth_for  # noqa: E402

CONTENT = ROOT / 'work/t2'
WORK = ROOT / 'work/photo-depth'
OUT = ROOT / 'layouts/depth'
PREVIEW = ROOT / 'build/host/tools/nectar-preview/nectar-preview.exe'
NEAR, FAR = 1.5, -1.5    # px an eye at the full slider, depth 1 and 0
STEPS, BASE = 12, -2.0   # the file's characters: '0' + (px - BASE) * STEPS
SPACING = 4.0            # px between grid points (81 x 61 over a full photo)
TOL = 1.0 / 8            # px a merged cell may stray from the grid inside it (sub-pixel; 1/8 keeps about 17% of the cells)
BACKDROP = (0x1e, 0x5e, 0x79)  # MessagePhotoBack's colour, round a letterboxed photo

HIDE = ['TransitionScreen', 'ActionMenuWindow', 'UIWindows', 'CellPhone', 'PhoneDim', 'PhoneTopStrip', 'GirlUI', 'TopUI', 'Tooltip',
        'GiftHeld', 'PuzzleUI', 'AltGirl', 'Girl', 'PhotoGalleryUI', 'TitleUI', 'UICredits', 'CellNotifications', 'JackpotLabel', 'RewardPop',
        'TapHintStylus', 'TapHintShadow', 'TapHintRipple', 'PhoneHdrSideL', 'PhoneHdrSideR']
PREFIX = ['FX_', 'Tip', 'ProfTop', 'Menu', 'PopLabel_', 'BurstLabel_', 'RewardSurge', 'RewardSplash']


def photos():
    folder = CONTENT / 'content/sheets/top400/gallery/photos'
    return sorted(p.name[:-4].split('.', 1) for p in folder.glob('*.sht')
                  if '_cen' not in p.name and 'thumb' not in p.name and 'small' not in p.name)


def flat(collection, name):
    # The photo as the top screen shows it (the 400px top, drawn 800 wide), cut to x 40..360.
    out = WORK / ('flat-%s.png' % name)
    args = [str(PREVIEW), '--root', str(CONTENT.relative_to(ROOT)), '--scene', 'location', '--console', 'old',
            '--layout', 'layouts/location.txt', '--photo', '%s.%s' % (collection, name),
            '--unhide', 'MessagePhoto', '--unhide', 'MessagePhotoBack', '--out', str(out)]
    for h in HIDE:
        args += ['--hide', h]
    for p in PREFIX:
        args += ['--hide-prefix', p]
    r = subprocess.run(args, capture_output=True, text=True, cwd=ROOT)
    if r.returncode:
        raise RuntimeError((r.stdout + r.stderr)[-300:])
    im = Image.open(WORK / ('flat-%s-top.png' % name)).convert('RGB').crop((80, 0, 720, 240)).resize((320, 240), Image.LANCZOS)
    im.save(WORK / ('%s.png' % name))
    return im


def picture_box(im):
    # The picture inside any letterbox bars (the anniversary cover's): rows and
    # columns that aren't mostly the backdrop. (x0, y0, x1, y1), exclusive ends.
    a = np.asarray(im, dtype=np.int32)
    bar = np.abs(a - np.array(BACKDROP)).sum(axis=2) < 30
    rows = np.where(bar.mean(axis=1) < 0.9)[0]
    cols = np.where(bar.mean(axis=0) < 0.9)[0]
    return int(cols.min()), int(rows.min()), int(cols.max()) + 1, int(rows.max()) + 1


def grid(d, box):
    # The map sampled at the grid's points over the picture (bilinear).
    x0, y0, x1, y1 = box
    cols = int(round((x1 - x0) / SPACING)) + 1
    rows = int(round((y1 - y0) / SPACING)) + 1
    xs = np.clip(x0 + (x1 - x0) * np.arange(cols) / (cols - 1) - 0.5, 0, d.shape[1] - 1.001)
    ys = np.clip(y0 + (y1 - y0) * np.arange(rows) / (rows - 1) - 0.5, 0, d.shape[0] - 1.001)
    xi, yi = np.floor(xs).astype(int), np.floor(ys).astype(int)
    fx, fy = xs - xi, ys - yi
    g = (d[np.ix_(yi, xi)] * np.outer(1 - fy, 1 - fx) + d[np.ix_(yi, xi + 1)] * np.outer(1 - fy, fx) +
         d[np.ix_(yi + 1, xi)] * np.outer(fy, 1 - fx) + d[np.ix_(yi + 1, xi + 1)] * np.outer(fy, fx))
    shift = FAR + (NEAR - FAR) * g
    shift[:, 0] = 0
    shift[:, -1] = 0
    q = np.clip(np.round((shift - BASE) * STEPS), 0, ord('~') - ord('0')).astype(int)
    return q  # rows x cols, in steps


def merge(q):
    # Greedy: from each cell not yet covered (row by row), as wide as fits,
    # then as tall as fits at that width. Fits: every point inside within TOL
    # of the rectangle's bilinear surface, and no cell already covered.
    v = BASE + q / STEPS
    rows, cols = v.shape
    used = np.zeros((rows - 1, cols - 1), bool)

    def fits(c, r, w, h):
        if used[r:r + h, c:c + w].any():
            return False
        p = v[r:r + h + 1, c:c + w + 1]
        s = np.linspace(0, 1, w + 1)[None, :]
        t = np.linspace(0, 1, h + 1)[:, None]
        b = (p[0, 0] * (1 - s) * (1 - t) + p[0, -1] * s * (1 - t) + p[-1, 0] * (1 - s) * t + p[-1, -1] * s * t)
        return np.abs(p - b).max() <= TOL + 1e-6

    cells = []
    for r in range(rows - 1):
        for c in range(cols - 1):
            if used[r, c]:
                continue
            w = 1
            while c + w < cols - 1 and fits(c, r, w + 1, 1):
                w += 1
            h = 1
            while r + h < rows - 1 and fits(c, r, w, h + 1):
                h += 1
            used[r:r + h, c:c + w] = True
            cells.append((c, r, w, h))
    return cells


def write(name, q, cells, box):
    rows, cols = q.shape
    lines = ['# Nectar: %s in 3D.' % name,
             '# Grid points over the picture (x %d..%d, y %d..%d of the 320 x 240 photo); each character is its' % (box[0], box[2], box[1], box[3]),
             "# shift an eye at the full 3D slider: px = %g + (char - '0') / %d. Then the merged cells:" % (BASE, STEPS),
             '# column, row, width, height (in grid cells).',
             'points %d %d %d %g' % (cols, rows, STEPS, BASE)]
    lines += [''.join(chr(ord('0') + int(x)) for x in row) for row in q]
    lines.append('cells %d' % len(cells))
    lines += ['%d %d %d %d' % c for c in cells]
    (OUT / ('%s.txt' % name)).write_text('\n'.join(lines) + '\n', encoding='ascii', newline='\n')


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    OUT.mkdir(parents=True, exist_ok=True)
    wanted = set(sys.argv[1:])
    todo = [p for p in photos() if not wanted or p[1] in wanted or p[1].replace('cg_photo_', '') in wanted]
    # The dry photos first: a wet one's depth reads its dry one (depth_model.py).
    todo.sort(key=lambda p: (p[1].endswith('_wet'), p[1]))
    start, total, full = time.time(), 0, 0
    for collection, name in todo:
        im = flat(collection, name)
        d = depth_for(WORK / ('%s.png' % name), quiet=True)
        box = picture_box(im)
        q = grid(d, box)
        cells = merge(q)
        write(name, q, cells, box)
        total += len(cells)
        full += (q.shape[0] - 1) * (q.shape[1] - 1)
        print('%-28s %4d cells (of %d)' % (name, len(cells), (q.shape[0] - 1) * (q.shape[1] - 1)), flush=True)
    if todo:
        print('%d photos in %.0f s: %d cells, %.0f%% of the full grids' % (len(todo), time.time() - start, total, 100.0 * total / full))


if __name__ == '__main__':
    main()
