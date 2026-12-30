# The original MBMUSic driver is supplied by the user.
if(NOT BUILD_QMMP_PLUGINS)
    return()
endif()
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
    Threads::Threads ZLIB::ZLIB "${QMMP_LIBRARY}")
add_dependencies(msb qmmp-vgm-helper)
if(BUILD_TESTING)
    add_executable(msb-smoke-test tests/smoke-test.cpp)
    target_include_directories(msb-smoke-test PRIVATE "${QMMP_INCLUDE_DIR}")
    target_link_libraries(msb-smoke-test PRIVATE Qt6::Core Qt6::Widgets "${QMMP_LIBRARY}")
    add_test(NAME msb-plugin-smoke COMMAND "$<TARGET_FILE:msb-smoke-test>"
        "$<TARGET_FILE:msb>" "$<TARGET_FILE:qmmp-vgm-helper>")
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME msb-capture-protocol COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/capture-test.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/scripts/msb-capture.py")
endif()
