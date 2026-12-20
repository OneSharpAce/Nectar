# The PC game's save files: a .NET BinaryFormatter reader/writer and the
# save's typed view. No platform code; shared by the runtime and PC tools.
# Allocates at load/save time only.

add_library(nectar_save STATIC src/nrbf.cpp src/save_game.cpp src/hpbf.cpp)
target_include_directories(nectar_save PUBLIC include)
target_link_libraries(nectar_save PRIVATE nectar_build_flags)
