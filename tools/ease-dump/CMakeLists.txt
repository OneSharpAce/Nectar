add_executable(ease-dump main.cpp)
target_link_libraries(ease-dump PRIVATE nectar_core nectar_build_flags)
nectar_copy_runtime(ease-dump)
