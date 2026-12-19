"""The CIA's HOME Menu banner: art/banner 1.png (Nectar's own art, 2:1)
scaled to the banner's 256x128, and its sound, a short soft two-note chime
(generated: nothing from HuniePop goes in the CIA). bannertool takes both.
Usage: make-banner.py <banner art> <out dir>"""
import math, struct, sys, wave
from PIL import Image

art, out = sys.argv[1], sys.argv[2]
im = Image.open(art).convert('RGB')
im = im.resize((256, 128), Image.LANCZOS)
im.save(f'{out}/banner.png')

rate, dur = 32000, 1.2
frames = bytearray()
for i in range(int(rate * dur)):
    t = i / rate
    v = 0.0
    for start, f in ((0.0, 880.0), (0.18, 1318.5)):
        if t >= start:
            u = t - start
            v += 0.28 * math.sin(2 * math.pi * f * u) * math.exp(-u * 4.5)
    frames += struct.pack('<h', int(max(-1, min(1, v)) * 32767))
with wave.open(f'{out}/banner.wav', 'wb') as w:
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    w.writeframes(bytes(frames))
print('banner', f'{out}/banner.png', f'{out}/banner.wav')
