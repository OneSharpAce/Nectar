# A gallery photo's depth (the photos in 3D): Depth Anything V2 Small (ONNX:
# work/depth-model/model.onnx, run from work/depth-venv) on the photo as the
# top screen shows it, normalised to 0 (far) .. 1 (near), rounded (each shape
# curves back to its edges) and touched up by hand
# (touchups/<photo>-touchup.txt). Saves <photo>-depth.npy (the map) and
# <photo>-depth.png (to look at). Used by build_depth.py.
import sys
from pathlib import Path

import numpy as np
import onnxruntime as ort
from PIL import Image
from scipy.ndimage import distance_transform_edt, gaussian_filter

ROOT = Path(__file__).resolve().parents[2]
TOUCHUPS = Path(__file__).resolve().parent / 'touchups'
_sess = None


def _session():
    global _sess
    if _sess is None:
        _sess = ort.InferenceSession(str(ROOT / 'work/depth-model/model.onnx'), providers=['CPUExecutionProvider'])
    return _sess


def depth_for(photo, quiet=False):
    photo = Path(photo)
    sess = _session()
    inp = sess.get_inputs()[0]
    # The model's input: multiples of 14; the photo's 4:3 at 518 x 392.
    W, H = 518, 392
    im = Image.open(photo).convert('RGB')
    x = np.asarray(im.resize((W, H), Image.BICUBIC), dtype=np.float32) / 255.0
    x = (x - np.array([0.485, 0.456, 0.406], np.float32)) / np.array([0.229, 0.224, 0.225], np.float32)
    x = x.transpose(2, 0, 1)[None]
    d = np.squeeze(sess.run(None, {inp.name: x})[0])
    # Relative inverse depth: larger is nearer. To 0..1, the extremes clipped.
    lo, hi = np.percentile(d, 2), np.percentile(d, 98)
    d = np.clip((d - lo) / (hi - lo), 0, 1)
    d = np.asarray(Image.fromarray(d.astype(np.float32), mode='F').resize(im.size, Image.BICUBIC), dtype=np.float32)
    # Inflation: the model's map is flat within a shape, so each nearer region
    # curves back toward its edges (the map's jumps: her outline, an arm over
    # her body, her face against her hair) in a circular profile, R px to full
    # height A. Edges only where the depth really jumps, found on a smoothed
    # map (on the raw map, small steps such as a clothing edge make sharp
    # creases). Objects too: from 0.15 of the map (full by 0.5); the far
    # background flat.
    gy, gx = np.gradient(gaussian_filter(d, 1.5))
    edges = np.hypot(gx, gy) > 0.045
    dist = distance_transform_edt(~edges)
    # Scaled to the shape: R is the shape's own half-width (the furthest any
    # point near it is from an edge), 10 .. 45 px, so a big shape rounds over
    # its whole width and a small one stays tight; the height A with it,
    # 0.6 .. 1.4 of 0.18 (a bigger shape stands further out).
    from scipy.ndimage import maximum_filter
    R = np.clip(maximum_filter(dist, size=61), 10.0, 45.0)
    A = 0.18 * np.clip(R / 22.0, 0.6, 1.4)
    t = np.clip(dist / R, 0, 1)
    profile = np.sqrt(1 - (1 - t) ** 2)
    weight = np.clip((d - 0.15) / 0.35, 0, 1)
    d = d + A * profile * weight
    # A wet photo: what it adds over the dry one (the liquid on her skin)
    # stands a little off her skin, everywhere it is.
    if photo.stem.endswith('_4_wet'):
        dry = photo.with_name(photo.stem[:-4] + '_dry.png')
        if dry.exists():
            a_ = np.asarray(Image.open(photo).convert('RGB'), np.float32)
            b_ = np.asarray(Image.open(dry).convert('RGB'), np.float32)
            m_ = gaussian_filter((np.abs(a_ - b_).sum(axis=2) > 60).astype(np.float32), 1.2)
            d = d + 0.06 * np.clip(m_ * 1.5, 0, 1) * weight
    # The touch-ups (touchups/<photo>-touchup.txt; see apply_touchups).
    d = apply_touchups(d, TOUCHUPS / (photo.stem.replace('cg_photo_', '') + '-touchup.txt'), quiet)
    np.save(photo.with_name(photo.stem + '-depth.npy'), d.astype(np.float32))
    Image.fromarray((np.clip(d, 0, 1) * 255).astype(np.uint8)).save(photo.with_name(photo.stem + '-depth.png'))
    if not quiet:
        print(photo.name, 'depth', d.shape)
    return d


def apply_touchups(d, touch, quiet=True):
    # The touch-ups (a <name>-touchup.txt): rounded domes where the model is
    # flat (bump x y radius height), ovals, caps; photo / screen px. Also
    # used by tools/girl-depth.
    if touch.exists():
        yy, xx = np.mgrid[0:d.shape[0], 0:d.shape[1]].astype(np.float32)
        for line in touch.read_text(encoding='utf-8').splitlines():
            w = line.split('#')[0].split()
            if len(w) == 5 and w[0] == 'bump':
                # (A negative height dents in.)
                bx, by, br, bh = (float(v) for v in w[1:])
                r2 = ((xx - bx) ** 2 + (yy - by) ** 2) / (br * br)
                d = d + bh * np.sqrt(np.clip(1 - r2, 0, 1))
                if not quiet:
                    print('  bump at', bx, by, 'radius', br, 'height', bh)
            elif len(w) in (6, 7) and w[0] == 'oval':
                # oval x y rx ry height [angle]: a dome stretched to an ellipse
                # (a dent taller than wide, a glass's bowl and stem),
                # turned by angle degrees (clockwise on the screen).
                bx, by, rx, ry, bh = (float(v) for v in w[1:6])
                a = np.radians(float(w[6])) if len(w) == 7 else 0.0
                u = (xx - bx) * np.cos(a) + (yy - by) * np.sin(a)
                v_ = -(xx - bx) * np.sin(a) + (yy - by) * np.cos(a)
                r2 = (u / rx) ** 2 + (v_ / ry) ** 2
                d = d + bh * np.sqrt(np.clip(1 - r2, 0, 1))
                if not quiet:
                    print('  oval at', bx, by, rx, ry, 'height', bh)
            elif len(w) in (6, 7) and w[0] == 'cap':
                # cap x0 y0 x1 y1 depth [soft px]: nothing in the rectangle
                # nearer than that depth (a bed the model joined to her dress),
                # its edges blending over `soft` px.
                x0, y0, x1, y1, v = (float(u) for u in w[1:6])
                soft = float(w[6]) if len(w) == 7 else 6.0
                inside = np.minimum(np.minimum(xx - x0, x1 - xx), np.minimum(yy - y0, y1 - yy))
                m = np.clip(inside / soft + 0.5, 0, 1)
                d = d * (1 - m) + np.minimum(d, v) * m
                if not quiet:
                    print('  cap', x0, y0, x1, y1, 'at', v)
    return d


if __name__ == '__main__':
    depth_for(sys.argv[1])
