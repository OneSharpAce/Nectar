# Host unit tests: one executable, own tiny framework (test.h), no dependencies.

add_executable(nectar_tests
    test_main.cpp
    test_core.cpp
    test_converter.cpp
    test_frame.cpp
    test_mockup.cpp
    test_tween.cpp
    test_save.cpp
    test_puzzle.cpp)
target_include_directories(nectar_tests PRIVATE .)
target_link_libraries(nectar_tests PRIVATE nectar_core nectar_platform nectar_converter nectar_formats nectar_build_flags)

# The headless content root (fs.h): an empty sdroot/ next to the tests.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/sdroot)
add_test(NAME unit COMMAND nectar_tests WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

# Smoke test: the headless app starts, runs 120 frames and exits cleanly.
add_test(NAME smoke_headless COMMAND nectar --frames 120)
set_tests_properties(smoke_headless PROPERTIES PASS_REGULAR_EXPRESSION "Ran 120 frames")
nectar_copy_runtime(nectar_tests)
