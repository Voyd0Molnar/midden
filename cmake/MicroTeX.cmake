# MicroTeX (MIT): native LaTeX math rendering through its Qt backend.
set(MICROTEX_DIR ${PROJECT_SOURCE_DIR}/third_party/microtex)

file(GLOB_RECURSE MICROTEX_SOURCES CONFIGURE_DEPENDS ${MICROTEX_DIR}/src/*.cpp)
list(FILTER MICROTEX_SOURCES EXCLUDE REGEX "/src/platform/")
list(FILTER MICROTEX_SOURCES EXCLUDE REGEX "/src/samples/")
# Patched copies (third_party/microtex-patches/) replace the originals.
list(FILTER MICROTEX_SOURCES EXCLUDE REGEX "/src/(latex|core/parser|core/macro_def|atom/colors_def)\\.cpp$")
list(APPEND MICROTEX_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/third_party/microtex-patches/graphic_qt.cpp
                             ${CMAKE_CURRENT_SOURCE_DIR}/third_party/microtex-patches/latex.cpp
                             ${CMAKE_CURRENT_SOURCE_DIR}/third_party/microtex-patches/parser.cpp
                             ${CMAKE_CURRENT_SOURCE_DIR}/third_party/microtex-patches/core/macro_def.cpp
                             ${CMAKE_CURRENT_SOURCE_DIR}/third_party/microtex-patches/atom/colors_def.cpp)

add_library(microtex STATIC ${MICROTEX_SOURCES})
target_include_directories(microtex PUBLIC ${MICROTEX_DIR}/src)
# Before src/, so that a patched header wins wherever MicroTeX is included.
target_include_directories(microtex BEFORE PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/microtex-patches/include)
target_compile_definitions(microtex PUBLIC BUILD_QT)
set_target_properties(microtex PROPERTIES AUTOMOC OFF POSITION_INDEPENDENT_CODE ON)
if (NOT MSVC)
    # third-party code: keep our build log readable
    target_compile_options(microtex PRIVATE -w)
endif ()

# pkg-config on Linux and the BSDs; vcpkg's CMake package on Windows.
find_package(PkgConfig QUIET)
if (PkgConfig_FOUND)
    pkg_check_modules(TINYXML2 QUIET IMPORTED_TARGET tinyxml2)
endif ()
if (TINYXML2_FOUND)
    target_link_libraries(microtex PRIVATE PkgConfig::TINYXML2)
else ()
    find_package(tinyxml2 CONFIG REQUIRED)
    target_link_libraries(microtex PRIVATE tinyxml2::tinyxml2)
endif ()
target_link_libraries(microtex PRIVATE Qt6::Gui)

# Fonts and symbol tables MicroTeX loads at runtime.
set(MICROTEX_RES_DIR ${CMAKE_BINARY_DIR}/microtex-res)
add_custom_target(microtex_res ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${MICROTEX_DIR}/res ${MICROTEX_RES_DIR}
    COMMENT "Copying MicroTeX resources")
