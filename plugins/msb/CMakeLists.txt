# The original MBMUSic driver is supplied by the user.
include(FetchContent)
set(BUILD_SHARED_LIBS OFF)
set(UNICORN_ARCH x86 CACHE STRING "Enabled Unicorn architectures" FORCE)
set(UNICORN_LEGACY_STATIC_ARCHIVE OFF CACHE BOOL "" FORCE)
set(UNICORN_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(UNICORN_INSTALL OFF CACHE BOOL "" FORCE)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(unicorn
    URL https://codeload.github.com/unicorn-engine/unicorn/tar.gz/refs/tags/2.1.4
    URL_HASH SHA256=ea8863f095a0136388694e5a6063afd9bb7650e30243dd6251af59c5ce5601f4)
FetchContent_MakeAvailable(unicorn)
if(NOT TARGET Qt6::Core)
    find_package(Qt6 REQUIRED COMPONENTS Core)
endif()
add_renderer(qmmp-msb-helper src/msb-helper.cpp src/msb-driver.cpp)
target_link_libraries(qmmp-msb-helper PRIVATE unicorn Qt6::Core)
if(BUILD_TESTING)
    add_test(NAME msb-capture-protocol COMMAND "$<TARGET_FILE:qmmp-msb-helper>" --self-test)
endif()

if(NOT BUILD_QMMP_PLUGINS)
    return()
endif()
find_package(ZLIB REQUIRED)
set(VGM_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../vgm/src")
add_library(msb MODULE
    src/msb-factory.cpp src/msb-factory.h src/msb-capture.cpp src/msb-driver-location.cpp
    "${VGM_SRC}/vgm-metadata.cpp")
set_target_properties(msb PROPERTIES AUTOMOC ON)
if(WIN32)
    set_target_properties(msb PROPERTIES PREFIX "")
endif()
target_include_directories(msb PRIVATE src "${VGM_SRC}" "${QMMP_INCLUDE_DIR}")
target_compile_definitions(msb PRIVATE MSB_PLUGIN_VERSION="${PROJECT_VERSION}")
target_link_libraries(msb PRIVATE pcm_cache album_metadata Qt6::Core Qt6::Widgets
    Threads::Threads ZLIB::ZLIB "${QMMP_LIBRARY}")
add_dependencies(msb qmmp-vgm-helper qmmp-msb-helper)
if(BUILD_TESTING)
    add_executable(msb-driver-location-test tests/driver-location-test.cpp src/msb-driver-location.cpp)
    target_include_directories(msb-driver-location-test PRIVATE src)
    target_link_libraries(msb-driver-location-test PRIVATE Qt6::Core)
    add_test(NAME msb-driver-location COMMAND "$<TARGET_FILE:msb-driver-location-test>")
    add_executable(msb-smoke-test tests/smoke-test.cpp)
    target_include_directories(msb-smoke-test PRIVATE "${QMMP_INCLUDE_DIR}")
    target_link_libraries(msb-smoke-test PRIVATE Qt6::Core Qt6::Widgets "${QMMP_LIBRARY}")
    add_test(NAME msb-plugin-smoke COMMAND "$<TARGET_FILE:msb-smoke-test>"
        "$<TARGET_FILE:msb>" "$<TARGET_FILE:qmmp-vgm-helper>")
    set_tests_properties(msb-plugin-smoke PROPERTIES
        TIMEOUT 30
        ENVIRONMENT "QMMP_MSB_HELPER=$<TARGET_FILE:qmmp-msb-helper>")
endif()
