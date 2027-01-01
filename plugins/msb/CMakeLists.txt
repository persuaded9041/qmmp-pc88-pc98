if(NOT BUILD_QMMP_PLUGINS)
    return()
endif()

function(add_msb_core)
    if(NOT EXISTS "${VENDOR}/libmbmus/CMakeLists.txt")
        message(FATAL_ERROR "Missing libmbmus. Run git submodule update --init --recursive or use the complete source archive.")
    endif()
    set(BUILD_TESTING OFF)
    set(MBMUS_BUILD_REFERENCE OFF)
    set(MBMUS_BUILD_TOOLS OFF)
    set(MBMUS_INSTALL OFF)
    add_subdirectory("${VENDOR}/libmbmus" "${CMAKE_CURRENT_BINARY_DIR}/libmbmus" EXCLUDE_FROM_ALL)
endfunction()
add_msb_core()

find_package(ZLIB REQUIRED)
set(VGM_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../vgm/src")
add_library(msb MODULE
    src/msb-factory.cpp src/msb-factory.h src/msb-capture.cpp
    "${VGM_SRC}/vgm-metadata.cpp")
set_target_properties(msb PROPERTIES AUTOMOC ON)
if(WIN32)
    set_target_properties(msb PROPERTIES PREFIX "")
endif()
target_include_directories(msb PRIVATE src "${VGM_SRC}" "${QMMP_INCLUDE_DIR}")
target_compile_definitions(msb PRIVATE MSB_PLUGIN_VERSION="${PROJECT_VERSION}")
target_link_libraries(msb PRIVATE pcm_cache album_metadata Qt6::Core Qt6::Widgets
    Threads::Threads ZLIB::ZLIB "${QMMP_LIBRARY}" mbmus::mbmus_vgm)
add_dependencies(msb qmmp-vgm-helper)

if(BUILD_TESTING)
    add_executable(msb-smoke-test tests/smoke-test.cpp)
    target_include_directories(msb-smoke-test PRIVATE "${QMMP_INCLUDE_DIR}")
    target_link_libraries(msb-smoke-test PRIVATE Qt6::Core Qt6::Widgets "${QMMP_LIBRARY}" mbmus::mbmus)
    add_test(NAME msb-plugin-smoke COMMAND "$<TARGET_FILE:msb-smoke-test>"
        "$<TARGET_FILE:msb>" "$<TARGET_FILE:qmmp-vgm-helper>")
    set_tests_properties(msb-plugin-smoke PROPERTIES TIMEOUT 30)
endif()
