# File format structs and the layout parser: shared by the converter and the
# runtime, so plain C++ with no allocation (core/ rules).

add_library(nectar_formats STATIC src/layout.cpp)
target_include_directories(nectar_formats PUBLIC include)
target_link_libraries(nectar_formats PRIVATE nectar_build_flags)
