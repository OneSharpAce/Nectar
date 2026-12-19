# Vendored, unmodified (README.md). Its own warnings are not ours to fix.
add_library(rg_etc1 STATIC rg_etc1.cpp)
target_include_directories(rg_etc1 PUBLIC .)
target_compile_options(rg_etc1 PRIVATE -w)
