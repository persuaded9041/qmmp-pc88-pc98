
set(PMDWIN_DIR "${VENDOR}/pmdmini/src/pmdwin")

add_library(pmd_native STATIC src/native-metadata.cpp)
target_include_directories(pmd_native PUBLIC src)
target_link_libraries(pmd_native PRIVATE helper_platform)

add_renderer(qmmp-pmd-helper
    src/pmd-helper.cpp
    ${PMDWIN_DIR}/opnaw.cpp
    ${PMDWIN_DIR}/p86drv.cpp
    ${PMDWIN_DIR}/pmdwincore.cpp
    ${PMDWIN_DIR}/ppsdrv.cpp
    ${PMDWIN_DIR}/ppz8l.cpp
    ${PMDWIN_DIR}/table.cpp
    ${PMDWIN_DIR}/util.cpp
    ${YMFM_DIR}/file_fmgen.cpp
    ${YMFM_DIR}/opna.cpp
    ${YMFM_DIR}/sjis2utf.cpp
)
if(WIN32)
    target_compile_definitions(qmmp-pmd-helper PRIVATE UNICODE _UNICODE NOMINMAX)
endif()
target_include_directories(qmmp-pmd-helper PRIVATE "${PMDWIN_DIR}" "${YMFM_DIR}")
target_link_libraries(qmmp-pmd-helper PRIVATE pmd_native ymfm_core m)

if(BUILD_QMMP_PLUGINS)
    add_library(pmd MODULE
        src/pmd-factory.cpp src/pmd-factory.h
        src/pmd-metadata.cpp src/pmd-metadata.h
    )
    set_target_properties(pmd PROPERTIES AUTOMOC ON)
    if(WIN32)
        set_target_properties(pmd PROPERTIES PREFIX "")
    endif()
    target_include_directories(pmd PRIVATE "${QMMP_INCLUDE_DIR}")
    target_compile_definitions(pmd PRIVATE PMD_PLUGIN_VERSION="${PROJECT_VERSION}")
    target_link_libraries(pmd PRIVATE pcm_cache album_metadata Qt6::Core Qt6::Widgets "${QMMP_LIBRARY}")
endif()

if(BUILD_TESTING)
    add_executable(pmd-playback-timing-test tests/playback-timing-test.cpp)
    target_include_directories(pmd-playback-timing-test PRIVATE src)
    add_test(NAME pmd-playback-timing COMMAND pmd-playback-timing-test)

    add_executable(pmd-native-metadata-test tests/native-metadata-test.cpp)
    target_link_libraries(pmd-native-metadata-test PRIVATE pmd_native)
    add_test(NAME pmd-native-metadata COMMAND pmd-native-metadata-test)

    if(BUILD_QMMP_PLUGINS)
        add_executable(pmd-album-metadata-test tests/album-metadata-test.cpp src/pmd-metadata.cpp)
        target_include_directories(pmd-album-metadata-test PRIVATE src "${QMMP_INCLUDE_DIR}")
        target_link_libraries(pmd-album-metadata-test PRIVATE album_metadata Qt6::Core)
        add_test(NAME pmd-album-metadata COMMAND pmd-album-metadata-test)
    endif()
endif()

if(BUILD_TESTING AND BUILD_QMMP_PLUGINS)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME pmd-plugin-smoke COMMAND "$<TARGET_FILE:plugin-smoke-test>" "$<TARGET_FILE:pmd>" pmd "$<TARGET_FILE:diagnostic-helper>"
        "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/diagnostic-fixture.py")
    set_tests_properties(pmd-plugin-smoke PROPERTIES TIMEOUT 30)
endif()
