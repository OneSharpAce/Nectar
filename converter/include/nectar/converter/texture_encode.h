#pragma once
// Encodes a page into the 3DS GPU's tiled layout.
// The layout matches devkitPro's `tex3ds -r` output byte for byte
// (tools/verify-t2.py checks it).

#include "nectar/converter/image.h"
#include "nectar/formats/sheet.h"

#include <cstdint>
#include <vector>

namespace nectar::converter {

// Bytes a w x h page takes in this format.
std::size_t encoded_size(formats::PageFormat format, int w, int h);

// How ETC1A4 reduces alpha to 4 bits. Round (the default) lands closest to
// the PC's alpha; Truncate (a >> 4) is what tex3ds does, used only to check
// our layout against tex3ds byte for byte.
enum class Alpha4 { Round, Truncate };

// `page` is premultiplied RGBA8, sides powers of two from 8 to 1024.
// ETC1 ignores alpha (opaque art); ETC1A4 keeps 4 bits of it.
void encode_page(const Image& page, formats::PageFormat format, std::vector<std::uint8_t>* out,
                 Alpha4 alpha4 = Alpha4::Round);

} // namespace nectar::converter
