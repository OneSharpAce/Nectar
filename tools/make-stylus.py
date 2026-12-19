"""Builds the tap hint's stylus (Talk With Her) from art/stylus.png
("Normal.cur" by globalreject, rw-designer.com, CC BY; art/CREDITS.md):
  art/stylus-2x.png         2x, smoothed: straightened along its axis, its stair
                            steps smoothed along the length only (outline,
                            shading bands and cap kept sharp across), put back
                            at its angle anti-aliased
  art/stylus-2x-shadow.png  its soft shadow (black, blurred 1.2 px, 4 px padding)
The tip is the bottom-left pixel: (1, h - 1) in stylus-2x.png, (5, h - 5) in
the shadow. Run from the repo root: python tools/make-stylus.py"""
import numpy as np
from PIL import Image

src = np.asarray(Image.open('art/stylus.png').convert('RGBA')).astype(np.float32) / 255
H, W = src.shape[:2]
ys, xs = np.nonzero(src[..., 3] > 0.5)
pts = np.stack([xs + 0.5, ys + 0.5], 1)
# The axis: the principal direction of its pixels, pointing from the tip to the cap.
c = pts.mean(0)
_, _, vt = np.linalg.svd(pts - c)
d = vt[0]
tip = pts[np.argmax(pts[:, 1] - pts[:, 0])]       # bottom-left
if np.dot(c - tip, d) < 0:
    d = -d
n = np.array([-d[1], d[0]])
u_all = (pts - tip) @ d
L = u_all.max() + 1.0

# 1. Straighten: sample the source (nearest) on a grid of (u along, v across).
K = 8                                              # samples per source pixel
us = np.arange(-1.5, L + 1.5, 1 / K)
vs = np.arange(-4.0, 4.0, 1 / K)
UU, VV = np.meshgrid(us, vs, indexing='xy')
X = tip[0] + UU * d[0] + VV * n[0]
Y = tip[1] + UU * d[1] + VV * n[1]
xi = np.clip(np.floor(X).astype(int), 0, W - 1)
yi = np.clip(np.floor(Y).astype(int), 0, H - 1)
inside = (X >= 0) & (X < W) & (Y >= 0) & (Y < H)
S = src[yi, xi] * inside[..., None]

# 2. Smooth along the length only (a box over 2.2 source px: a continuous
# outline, the cap kept; a narrower box leaves beads): the steps go.
def blur_u(a, width):
    k = np.ones(int(width * K)) / int(width * K)
    return np.apply_along_axis(lambda r: np.convolve(r, k, mode='same'), 1, a)
alpha = blur_u(S[..., 3], 2.2)
premul = np.stack([blur_u(S[..., i] * S[..., 3], 2.2) for i in range(3)], -1)
rgb = premul / np.maximum(alpha[..., None], 1e-4)
# a crisp edge again across the width (the smoothed coverage, steepened)
alpha = np.clip((alpha - 0.5) * 3 + 0.5, 0, 1)

# 3. Back at its angle at 2x, supersampled 4x for anti-aliasing.
OUT, SS = 2, 4
oh, ow = H * OUT, W * OUT
gy, gx = np.mgrid[0:oh * SS, 0:ow * SS]
px = (gx + 0.5) / (OUT * SS)
py = (gy + 0.5) / (OUT * SS)
pu = (px - tip[0]) * d[0] + (py - tip[1]) * d[1]
pv = (px - tip[0]) * n[0] + (py - tip[1]) * n[1]
iu = np.clip(((pu - us[0]) * K).astype(int), 0, len(us) - 1)
iv = np.clip(((pv - vs[0]) * K).astype(int), 0, len(vs) - 1)
a = alpha[iv, iu]
col = rgb[iv, iu]
img = np.concatenate([col * a[..., None], a[..., None]], -1)
img = img.reshape(oh, SS, ow, SS, 4).mean((1, 3))           # box down to 2x
rgb_out = img[..., :3] / np.maximum(img[..., 3:], 1e-4)
outimg = np.concatenate([rgb_out, img[..., 3:]], -1)
out = Image.fromarray((np.clip(outimg, 0, 1) * 255).astype(np.uint8), 'RGBA')
out.save('art/stylus-2x.png')
# Its shadow: the shape in black, padded, softened.
from PIL import ImageFilter
pad = 4
shadow = Image.new('RGBA', (out.width + 2 * pad, out.height + 2 * pad), (0, 0, 0, 0))
black = Image.new('RGBA', out.size, (0, 0, 0, 255))
black.putalpha(out.split()[3])
shadow.alpha_composite(black, (pad, pad))
shadow = shadow.filter(ImageFilter.GaussianBlur(1.2))
shadow.save('art/stylus-2x-shadow.png')
print('art/stylus-2x.png', out.size, 'art/stylus-2x-shadow.png', shadow.size)
