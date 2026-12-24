# The girls in 3D as the game draws them, for a look in a VR headset: talk
# and date scenes' top screens drawn by nectar-preview once an eye at the
# full slider (--girl-3d: each girl as one picture bent by
# her layouts/girl-depth file, Scene::set_composite; --eye 1 the left, -1 the
# right), side by side, LEFT | RIGHT, 400 x 240 an eye (400px, as the slider
# up draws: --console 2ds), into
# work/preview/vr/girls with its viewer (work/preview/vr/make_viewer.py).
# The UI's draw order as LocationScreen::setup_stereo_order sets it with the
# slider up (the chat boxes in front of both girls; the top bar and puzzle
# panel over them as the PC's, with the game's depth ceiling: --hud-ceiling).
#   work/depth-venv/Scripts/python.exe tools/girl-depth/render_vr.py [shot ...]
#   py -m http.server 8000 --bind 127.0.0.1 --directory work/preview/vr
#   -> http://localhost:8000/girls/viewer.html
import subprocess
import sys
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
from build_girl_depth import CONTENT, PREVIEW, girls  # noqa: E402

OUT = ROOT / 'work/preview/vr/girls'
TMP = ROOT / 'work/girl-depth/vr'
BUBBLES = ('GirlSpeechBubbleNormal', 'GirlSpeechBubbleDate', 'GirlSpeechBubbleNormalPrompt', 'GirlSpeechBubbleDatePrompt')
# setup_stereo_order's world z as own z (her parents' -218.75, the alt girl's -275).
ZS = ['--hud-ceiling'] + sum([['--set-z', x] for x in
          ['Girl/%s=%g' % (b, -300 + 218.75) for b in BUBBLES] + ['AltGirl/%s=%g' % (b, -302 + 275) for b in BUBBLES]], [])
HIDE = ['TransitionScreen', 'ActionMenuWindow', 'UIWindows', 'CellPhone', 'PhoneDim', 'PhoneTopStrip', 'GirlStatsUI', 'Tooltip',
        'GiftHeld', 'TapHintStylus', 'TapHintShadow', 'TapHintRipple', 'ItemTooltipContent', 'GirlUIItems', 'PhoneSettingsReloadNote',
        'MessagePhotoBack', 'PhotoGalleryUI', 'TitleUI', 'UICredits', 'RewardPop', 'CellNotifications', 'JackpotLabel',
        'PuzzleStatusEffectsContainer', 'PhoneHdrSideL', 'PhoneHdrSideR'] + ['%s/%s' % (g, b) for g in ('Girl', 'AltGirl') for b in BUBBLES[2:]]
PREFIX = ['RewardSurge', 'RewardSplash', 'ProfTop', 'MessagePhoto', 'FX_', 'Tip', 'PopLabel_', 'BurstLabel_', 'Menu']
CAFE = ['--lazy', 'Background/LocationBackgrounds/LocationBackground=cafe_afternoon:cafe_afternoon:BackgroundCafeSpriteCollection']
LOUNGE = ['--lazy', 'Background/LocationBackgrounds/LocationBackground=date_bg_outdoor_lounge:date_bg_outdoor_lounge:DateBackgroundLoungeSpriteCollection']


def talk(girl, look=None):
    return ['--girl', girl, '--hide', 'PuzzleUI', '--hide', 'Girl/GirlSpeechBubbleDate', '--hide', 'AltGirl'] + CAFE + (
        ['--girl-look', look] if look else []) + ['--text', 'Girl/GirlSpeechBubbleNormal/GirlSpeechBubbleLabel=Oh, hey! Fancy seeing you here.']


def duo(girl, alt, line):
    # A two-girl scene: the alt girl mirrored at the left. (The game puts
    # the chat boxes at the screen's bottom left and right; here hers sits
    # where the preview leaves it.)
    return ['--girl', girl, '--alt-girl', alt, '--hide', 'PuzzleUI', '--hide', 'Girl/GirlSpeechBubbleDate',
            '--hide', 'AltGirl/GirlSpeechBubbleNormal', '--hide', 'AltGirl/GirlSpeechBubbleDate'] + CAFE + [
        '--text', 'Girl/GirlSpeechBubbleNormal/GirlSpeechBubbleLabel=' + line]


DATE = ['--girl', 'kyu', '--hide', 'Girl/GirlSpeechBubbleNormal', '--hide', 'Girl/GirlSpeechBubbleDate', '--hide', 'AltGirl'] + LOUNGE + [
    '--text', 'PuzzleUI/PuzzleStatus/PuzzleStatusAffectionMeter/PuzzleStatusAffectionMeterLabel=84 / 200',
    '--text', 'PuzzleUI/PuzzleStatus/PuzzleStatusResources/PuzzleStatusResourceMoves/PuzzleStatusResourceMovesLabel=17']


def shots():
    out = [('duo_audrey_kyu', duo('audrey', 'kyu', 'Who is this?! What is going on here?')),
           ('duo_tiffany_beli', duo('tiffany', 'beli', 'It is so nice to meet you!')),
           ('date_kyu', DATE)]
    out += [('talk_%s' % name, talk(name)) for name, _, _ in girls()]
    # Some other looks: another outfit and hairstyle, the bonus round's underwear.
    out += [('look_aiko_outfit3_hair2', talk('aiko', '2,3,-')), ('look_audrey_bonus', talk('audrey', '0,0,b')),
            ('look_kyanna_outfit2', talk('kyanna', '0,2,-'))]
    return out


def eye(tag, args, shift):
    out = TMP / ('%s-%s.png' % (tag, shift))
    cmd = [str(PREVIEW), '--root', str(CONTENT.relative_to(ROOT)), '--scene', 'location', '--console', '2ds',
           '--layout', 'layouts/location.txt', '--girl-3d'] + args + ZS + ['--eye', str(shift), '--out', str(out)]
    for h in HIDE:
        cmd += ['--hide', h]
    for p in PREFIX:
        cmd += ['--hide-prefix', p]
    r = subprocess.run(cmd, capture_output=True, text=True, cwd=ROOT)
    bad = [l for l in (r.stdout + r.stderr).splitlines() if 'no node' in l or 'rror' in l or "can't" in l]
    if r.returncode or bad:
        raise RuntimeError('%s: %s' % (tag, (r.stdout + r.stderr)[-400:]))
    return Image.open(str(out)[:-4] + '-top.png').convert('RGB')


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    TMP.mkdir(parents=True, exist_ok=True)
    wanted = set(sys.argv[1:])
    if not wanted:
        for f in OUT.glob('*.jpg'):
            f.unlink()
    for k, (tag, args) in enumerate(shots()):
        if wanted and tag not in wanted:
            continue
        sbs = Image.new('RGB', (800, 240))
        sbs.paste(eye(tag, args, 1.0), (0, 0))
        sbs.paste(eye(tag, args, -1.0), (400, 0))
        sbs.save(OUT / ('%02d_%s_LR.jpg' % (k + 1, tag)), quality=95)
        print(tag, flush=True)
    subprocess.run([sys.executable, '-I', str(ROOT / 'work/preview/vr/make_viewer.py'), str(OUT)], check=True)


if __name__ == '__main__':
    main()
