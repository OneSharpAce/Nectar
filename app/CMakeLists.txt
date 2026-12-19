add_executable(nectar main.cpp)
target_link_libraries(nectar PRIVATE nectar_core nectar_platform nectar_build_flags)

if(NOT NECTAR_PLATFORM STREQUAL "3ds")
    nectar_copy_runtime(nectar)
endif()

if(NECTAR_PLATFORM STREQUAL "3ds")
    ctr_generate_smdh(nectar.smdh
        NAME "Nectar"
        DESCRIPTION "Unofficial HuniePop port"
        AUTHOR "Nectar"
        # 48 x 48
        ICON ${CMAKE_CURRENT_SOURCE_DIR}/icon.png)
    ctr_create_3dsx(nectar SMDH nectar.smdh)
endif()
