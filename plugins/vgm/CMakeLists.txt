find_package(ZLIB REQUIRED)
set(ENGINE_DIR "${OPNA_DIR}")

add_renderer(qmmp-vgm-helper src/vgm-helper.cpp src/opn-renderer.cpp)
target_link_libraries(qmmp-vgm-helper PRIVATE opna_core ymfm_core ZLIB::ZLIB m)

if(BUILD_QMMP_PLUGINS)
    add_library(vgm MODULE
        src/vgm-factory.cpp src/vgm-factory.h
        src/vgm-metadata.cpp src/vgm-metadata.h
    )
    set_target_properties(vgm PROPERTIES AUTOMOC ON OUTPUT_NAME vgmopna)
    if(WIN32)
        set_target_properties(vgm PROPERTIES PREFIX "")
    endif()
    target_include_directories(vgm PRIVATE "${QMMP_INCLUDE_DIR}")
    target_compile_definitions(vgm PRIVATE VGM_PLUGIN_VERSION="${PROJECT_VERSION}")
    target_link_libraries(vgm PRIVATE pcm_cache album_metadata Qt6::Core Qt6::Widgets Threads::Threads ZLIB::ZLIB "${QMMP_LIBRARY}")
endif()

if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME vgm-renderer COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/renderer-test.py" "$<TARGET_FILE:qmmp-vgm-helper>")
    if(BUILD_QMMP_PLUGINS)
        add_executable(vgm-album-metadata-test tests/album-metadata-test.cpp src/vgm-metadata.cpp)
        target_include_directories(vgm-album-metadata-test PRIVATE src "${QMMP_INCLUDE_DIR}")
        target_link_libraries(vgm-album-metadata-test PRIVATE album_metadata Qt6::Core ZLIB::ZLIB)
        add_test(NAME vgm-album-metadata COMMAND vgm-album-metadata-test)
    endif()
endif()

if(BUILD_TESTING AND BUILD_QMMP_PLUGINS)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME vgm-plugin-smoke COMMAND "$<TARGET_FILE:plugin-smoke-test>" "$<TARGET_FILE:vgm>" vgmopna "$<TARGET_FILE:qmmp-vgm-helper>"
        "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/diagnostic-fixture.py")
    set_tests_properties(vgm-plugin-smoke PROPERTIES TIMEOUT 30)
endif()
