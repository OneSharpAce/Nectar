# stb_image (vendored, unmodified)

Sean Barrett's single-file image loader: JPEG and PNG reading for the PC
converter (Audrey's 10th-anniversary pictures, the mod patches). Not on the
console.

- Source: https://github.com/nothings/stb, commit
  f58f558c120e9b32c217290b80bad1a0729fbb2c (stb_image v2.30), fetched 2026-12-03
- SHA-256: `stb_image.h` 594c2fe35d49488b4382dbfaec8f98366defca819d916ac95becf3e75f4200b3
- License: public domain or MIT, your choice (at the end of `stb_image.h`)
- `stb_image.cpp` is ours: the implementation, JPEG and PNG only

# stb_vorbis (vendored, unmodified)

Sean Barrett's Ogg Vorbis decoder: the PC converter decodes the game's audio
clips with it, then encodes them as DSP-ADPCM. Not on the console.

- Source: https://github.com/nothings/stb, the same commit
  f58f558c120e9b32c217290b80bad1a0729fbb2c (stb_vorbis v1.22), fetched 2026-12-05
- SHA-256: `stb_vorbis.c` 4c7cb2ff1f7011e9d67950446b7eb9ca044f2e464d76bfbb0b84dd2e23e65636
- License: public domain or MIT, your choice (at the end of `stb_vorbis.c`)
- `stb_vorbis_impl.c` is ours: builds it as a library
