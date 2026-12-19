# Vendored, unmodified (README.md). Its own warnings are not ours to fix.
add_library(stb_image STATIC stb_image.cpp)
target_include_directories(stb_image PUBLIC .)
target_compile_options(stb_image PRIVATE -w)

# stb_vorbis: the converter decodes the game's Ogg Vorbis clips.
add_library(stb_vorbis STATIC stb_vorbis_impl.c)
target_include_directories(stb_vorbis PUBLIC .)
target_compile_options(stb_vorbis PRIVATE -w)
