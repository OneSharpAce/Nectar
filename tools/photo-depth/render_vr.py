# The gallery photos in 3D as the game draws them, for a look in a VR headset:
# each photo's top screen drawn by nectar-preview once an eye at the full
# slider (--eye 1 the left, -1 the right; the photo bent by its
# layouts/depth file, Scene::load_depth_mesh), side by side, LEFT | RIGHT,
# 400 x 240 an eye (the 3DS's own pixels), into work/preview/vr/photos with
# its viewer (work/preview/vr/make_viewer.py).
#   work/depth-venv/Scripts/python.exe tools/photo-depth/render_vr.py [name ...]
#   py -m http.server 8000 --bind 127.0.0.1 --directory work/preview/vr
#   -> http://localhost:8000/photos/viewer.html
import shutil
import subprocess
import sys
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
from build_depth import CONTENT, HIDE, PREFIX, PREVIEW, photos  # noqa: E402

OUT = ROOT / 'work/preview/vr/photos'
TMP = ROOT / 'work/photo-depth'


def eye(collection, name, shift):
    out = TMP / ('eye-%s-%s.png' % (name, shift))
    args = [str(PREVIEW), '--root', str(CONTENT.relative_to(ROOT)), '--scene', 'location', '--console', 'old',
            '--layout', 'layouts/location.txt', '--photo', '%s.%s' % (collection, name),
            '--unhide', 'MessagePhoto', '--unhide', 'MessagePhotoBack', '--eye', str(shift), '--out', str(out)]
    for h in HIDE:
        args += ['--hide', h]
    for p in PREFIX:
        args += ['--hide-prefix', p]
    r = subprocess.run(args, capture_output=True, text=True, cwd=ROOT)
    if r.returncode:
        raise RuntimeError((r.stdout + r.stderr)[-300:])
    # The 400px top drawn 800 wide: back to the console's 400.
    return Image.open(TMP / ('eye-%s-%s-top.png' % (name, shift))).convert('RGB').resize((400, 240), Image.LANCZOS)


def main():
    # The depth files where the game finds them (under the preview's root, as
    # a deploy puts them on the SD card).
    dest = CONTENT / 'layouts/depth'
    dest.mkdir(parents=True, exist_ok=True)
    for f in (ROOT / 'layouts/depth').glob('*.txt'):
        shutil.copyfile(f, dest / f.name)
    OUT.mkdir(parents=True, exist_ok=True)
    TMP.mkdir(parents=True, exist_ok=True)
    wanted = set(sys.argv[1:])
    for k, (collection, name) in enumerate(photos()):
        if wanted and name not in wanted and name.replace('cg_photo_', '') not in wanted:
            continue
        left, right = eye(collection, name, 1.0), eye(collection, name, -1.0)
        sbs = Image.new('RGB', (800, 240))
        sbs.paste(left, (0, 0))
        sbs.paste(right, (400, 0))
        sbs.save(OUT / ('%02d_%s_LR.jpg' % (k + 1, name.replace('cg_photo_', ''))), quality=95)
        print(name, flush=True)
    subprocess.run([sys.executable, '-I', str(ROOT / 'work/preview/vr/make_viewer.py'), str(OUT)], check=True)


if __name__ == '__main__':
    main()
