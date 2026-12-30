set(ENGINE_DIR "${OPNA_DIR}")

add_library(fmp_engine STATIC
    src/fmp-engine.c
    ${ENGINE_DIR}/fmdriver/fmdriver_fmp.c
    ${ENGINE_DIR}/fmdriver/fmdriver_common.c
    ${ENGINE_DIR}/fmdriver/ppz8.c
    ${ENGINE_DIR}/libopna/opnatimer.c
)
target_include_directories(fmp_engine PRIVATE "${ENGINE_DIR}" PUBLIC src)
target_link_libraries(fmp_engine PUBLIC opna_core PRIVATE m helper_platform)

add_renderer(qmmp-fmp-helper src/fmp-helper.c)
target_link_libraries(qmmp-fmp-helper PRIVATE fmp_engine m)

if(BUILD_QMMP_PLUGINS)
    add_library(fmp MODULE
        src/fmp-factory.cpp src/fmp-factory.h
        src/fmp-metadata.cpp src/fmp-metadata.h
    )
    set_target_properties(fmp PROPERTIES AUTOMOC ON)
    if(WIN32)
        set_target_properties(fmp PROPERTIES PREFIX "")
    endif()
    target_include_directories(fmp PRIVATE "${QMMP_INCLUDE_DIR}")
    target_compile_definitions(fmp PRIVATE FMP_PLUGIN_VERSION="${PROJECT_VERSION}")
    target_link_libraries(fmp PRIVATE pcm_cache album_metadata Qt6::Core Qt6::Widgets Threads::Threads "${QMMP_LIBRARY}")
endif()

if(BUILD_TESTING)
    add_executable(fmp-playback-timing-test tests/playback-timing-test.c)
    target_include_directories(fmp-playback-timing-test PRIVATE src)
    add_test(NAME fmp-playback-timing COMMAND fmp-playback-timing-test)
    add_executable(fmp-header-test tests/header-test.cpp)
    target_include_directories(fmp-header-test PRIVATE src)
    add_test(NAME fmp-header COMMAND fmp-header-test)
    if(BUILD_QMMP_PLUGINS)
        add_executable(fmp-album-metadata-test tests/album-metadata-test.cpp src/fmp-metadata.cpp)
        target_include_directories(fmp-album-metadata-test PRIVATE src "${QMMP_INCLUDE_DIR}")
        target_link_libraries(fmp-album-metadata-test PRIVATE album_metadata Qt6::Core)
        add_test(NAME fmp-album-metadata COMMAND fmp-album-metadata-test)
    endif()
endif()

if(BUILD_TESTING AND BUILD_QMMP_PLUGINS)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME fmp-plugin-smoke COMMAND "$<TARGET_FILE:plugin-smoke-test>" "$<TARGET_FILE:fmp>" fmp "$<TARGET_FILE:diagnostic-helper>"
        "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/diagnostic-fixture.py")
    set_tests_properties(fmp-plugin-smoke PROPERTIES TIMEOUT 30)
endif()
