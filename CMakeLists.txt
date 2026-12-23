# SPDX-License-Identifier: MPL-2.0
cmake_minimum_required(VERSION 3.21)
project(midden VERSION 0.3.2 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(MIDDEN_BUILD_TESTS "Build the unit tests" ON)
option(MIDDEN_PACKAGING_TOOLS "Build the MSIX pictures tool, the example builder and the Store pictures tool (not installed)" OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Pdf PdfWidgets Sql Concurrent Multimedia Network LinguistTools)
find_package(KF6SyntaxHighlighting REQUIRED)
find_package(md4c REQUIRED)
# Snowball stemmers (BSD): word endings for search, Polish included.
find_path(STEMMER_INCLUDE_DIR libstemmer.h PATH_SUFFIXES libstemmer REQUIRED)
find_library(STEMMER_LIBRARY NAMES stemmer libstemmer REQUIRED)
# Version history: a plain local git repository, without the git program (GPL-2.0 with linking exception).
# pkg-config on Linux and the BSDs; vcpkg's CMake package on Windows.
find_package(PkgConfig QUIET)
if (PkgConfig_FOUND)
    pkg_check_modules(LIBGIT2 QUIET IMPORTED_TARGET libgit2)
endif ()
if (LIBGIT2_FOUND)
    set(MIDDEN_LIBGIT2 PkgConfig::LIBGIT2)
else ()
    find_package(unofficial-libgit2 CONFIG QUIET)
    find_package(libgit2 CONFIG QUIET)
    if (TARGET unofficial::libgit2::libgit2)
        set(MIDDEN_LIBGIT2 unofficial::libgit2::libgit2)
    elseif (TARGET libgit2::libgit2package)
        set(MIDDEN_LIBGIT2 libgit2::libgit2package)
    else ()
        find_path(LIBGIT2_INCLUDE git2.h REQUIRED)
        find_library(LIBGIT2_LIB NAMES git2 libgit2 REQUIRED)
        add_library(midden_libgit2 INTERFACE)
        target_include_directories(midden_libgit2 INTERFACE ${LIBGIT2_INCLUDE})
        target_link_libraries(midden_libgit2 INTERFACE ${LIBGIT2_LIB})
        set(MIDDEN_LIBGIT2 midden_libgit2)
    endif ()
endif ()

# Spelling: the system's own checker on Windows and macOS, Hunspell (MPL 1.1) elsewhere.
if (WIN32)
    set(MIDDEN_SPELL src/spell/WindowsDictionary.cpp)
    set(MIDDEN_SPELL_LIBS ole32)
elseif (APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 20)
    set(MIDDEN_SPELL src/spell/MacDictionary.mm)
    set(MIDDEN_SPELL_LIBS "-framework AppKit")
else ()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(HUNSPELL REQUIRED IMPORTED_TARGET hunspell)
    set(MIDDEN_SPELL src/spell/HunspellDictionary.cpp)
    set(MIDDEN_SPELL_LIBS PkgConfig::HUNSPELL)
endif ()

include(cmake/MicroTeX.cmake)

# The vi mode is its own MIT-licensed library, usable outside MIDDEN.
add_library(midden_vimode STATIC
    src/vimode/ViMode.cpp src/vimode/ViMode.h)
target_include_directories(midden_vimode PUBLIC src/vimode)
target_link_libraries(midden_vimode PUBLIC Qt6::Widgets)

# Everything except main(): shared by the app and the tests.
add_library(midden_core STATIC
    src/app/Themes.cpp src/app/Themes.h
    src/app/StagesBar.cpp src/app/StagesBar.h
    src/app/StandardButtons.cpp src/app/StandardButtons.h
    src/app/MainWindow.cpp src/app/MainWindow.h
    src/app/ContextMenus.cpp src/app/WorkTools.cpp src/app/Transcription.cpp
    src/check/WorkCheck.cpp src/check/WorkCheck.h src/check/CheckWindow.cpp src/check/CheckWindow.h
    src/editor/CompletionList.cpp src/editor/CompletionList.h
    src/app/WelcomePage.cpp src/app/WelcomePage.h
    src/app/Shortcuts.cpp src/app/Shortcuts.h
    src/app/LicencesDialog.cpp src/app/LicencesDialog.h
    src/editor/Editor.cpp src/editor/Editor.h
    src/editor/FindBar.cpp src/editor/FindBar.h
    src/project/ProjectData.cpp src/project/ProjectData.h
    src/sources/Bibliography.cpp src/sources/Bibliography.h
    src/sources/Citations.cpp src/sources/Citations.h
    src/sources/PdfImport.cpp src/sources/PdfImport.h
    src/sources/DocumentConvert.cpp src/sources/DocumentConvert.h
    src/sources/SourceLocator.cpp src/sources/SourceLocator.h
    src/sources/SourceView.cpp src/sources/SourceView.h
    src/sources/SourcesPanel.cpp src/sources/SourcesPanel.h
    src/sources/ImportDialog.cpp src/sources/ImportDialog.h
    src/sources/Zotero.cpp src/sources/Zotero.h
    src/sources/ZoteroDialog.cpp src/sources/ZoteroDialog.h
    src/map/LinkGraph.cpp src/map/LinkGraph.h
    src/map/MapView.cpp src/map/MapView.h
    src/map/MapPanel.cpp src/map/MapPanel.h
    src/interviews/Transcript.cpp src/interviews/Transcript.h
    src/interviews/Whisper.cpp src/interviews/Whisper.h
    src/interviews/PlayerBar.cpp src/interviews/PlayerBar.h
    src/interviews/ModelDownload.cpp src/interviews/ModelDownload.h
    src/interviews/ModelsDialog.cpp src/interviews/ModelsDialog.h
    src/interviews/SetupDialog.cpp src/interviews/SetupDialog.h
    src/interviews/InterviewDialog.cpp src/interviews/InterviewDialog.h
    src/coding/Anchors.cpp src/coding/Anchors.h
    src/coding/Picker.cpp src/coding/Picker.h
    src/claims/Claims.cpp src/claims/Claims.h
    src/search/Words.cpp src/search/Words.h
    src/search/SearchIndex.cpp src/search/SearchIndex.h
    src/search/SearchPanel.cpp src/search/SearchPanel.h
    src/ai/LocalModels.cpp src/ai/LocalModels.h
    src/ai/AskSources.cpp src/ai/AskSources.h
    src/history/History.cpp src/history/History.h
    src/history/Diff.cpp src/history/Diff.h
    src/history/HistoryDialog.cpp src/history/HistoryDialog.h
    src/claims/ClaimMapView.cpp src/claims/ClaimMapView.h
    src/claims/ClaimsPanel.cpp src/claims/ClaimsPanel.h
    src/coding/CodePicker.cpp src/coding/CodePicker.h
    src/coding/CodesPanel.cpp src/coding/CodesPanel.h
    src/project/Project.cpp src/project/Project.h
    src/preview/MarkdownRenderer.cpp src/preview/MarkdownRenderer.h
    src/preview/MathRenderer.cpp src/preview/MathRenderer.h
    src/preview/LatexBlocks.cpp src/preview/LatexBlocks.h
    src/preview/PreviewPanel.cpp src/preview/PreviewPanel.h
    src/export/Exporter.cpp src/export/Exporter.h
    src/review/Remarks.cpp src/review/Remarks.h
    src/review/RemarksPanel.cpp src/review/RemarksPanel.h
    src/sources/QuoteFinder.cpp src/sources/QuoteFinder.h
    src/spell/SpellChecker.cpp src/spell/SpellChecker.h ${MIDDEN_SPELL}
    src/Tools.cpp src/Tools.h)
target_include_directories(midden_core PUBLIC src)
target_link_libraries(midden_core PUBLIC
    Qt6::Widgets Qt6::Pdf Qt6::PdfWidgets Qt6::Sql Qt6::Concurrent Qt6::Multimedia Qt6::Network
    KF6::SyntaxHighlighting md4c::md4c-html
    microtex midden_vimode ${STEMMER_LIBRARY} ${MIDDEN_LIBGIT2} ${MIDDEN_SPELL_LIBS})
target_include_directories(midden_core PRIVATE ${STEMMER_INCLUDE_DIR})
add_dependencies(midden_core microtex_res)

set(MIDDEN_APP_ID io.github.re_v0.Midden)
if (WIN32)
    add_executable(midden WIN32 src/main.cpp packaging/windows/midden.rc packaging/windows/midden.manifest)
elseif (APPLE)
    set(MIDDEN_ICNS ${PROJECT_SOURCE_DIR}/packaging/macos/midden.icns)
    if (EXISTS ${MIDDEN_ICNS}) # made by packaging/macos/make-icns.sh
        set_source_files_properties(${MIDDEN_ICNS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    else ()
        unset(MIDDEN_ICNS)
    endif ()
    add_executable(midden MACOSX_BUNDLE src/main.cpp ${MIDDEN_ICNS})
    configure_file(packaging/macos/Info.plist.in ${CMAKE_BINARY_DIR}/Info.plist @ONLY)
    set_target_properties(midden PROPERTIES OUTPUT_NAME MIDDEN MACOSX_BUNDLE_INFO_PLIST ${CMAKE_BINARY_DIR}/Info.plist)
else ()
    add_executable(midden src/main.cpp)
endif ()
target_link_libraries(midden PRIVATE midden_core)
qt_add_resources(midden midden_resources PREFIX "/" BASE resources FILES resources/themes.json resources/icons/midden.svg)
target_compile_definitions(midden PRIVATE MIDDEN_VERSION="${PROJECT_VERSION}" MIDDEN_APP_ID="${MIDDEN_APP_ID}")

qt_add_translations(TARGETS midden SOURCE_TARGETS midden midden_core midden_vimode
    TS_FILES translations/midden_pl.ts translations/midden_en.ts translations/midden_ru.ts
        translations/midden_da.ts translations/midden_zh_CN.ts translations/midden_ja.ts RESOURCE_PREFIX /i18n LUPDATE_OPTIONS -no-obsolete)

if (MIDDEN_PACKAGING_TOOLS)
    # The MSIX package's pictures from the one square icon (tools/windows/msix-windows.ps1).
    qt_add_executable(midden-msix-assets tools/windows/msix-assets/main.cpp)
    target_link_libraries(midden-msix-assets PRIVATE Qt6::Gui)
    # The example projects in examples/ from tools/example-builder/<language>/.
    qt_add_executable(midden-example-builder tools/example-builder/main.cpp)
    target_link_libraries(midden-example-builder PRIVATE midden_core)
    target_include_directories(midden-example-builder PRIVATE src)
    # Store pictures of a menu and a window (tools/store-screenshots.sh).
    qt_add_executable(midden-store-shots tools/store-shots/main.cpp)
    target_link_libraries(midden-store-shots PRIVATE midden_core)
    target_include_directories(midden-store-shots PRIVATE src)
endif ()

if (MIDDEN_BUILD_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    enable_testing()
    foreach (t test_markdown test_vimode test_latexdoc test_export test_mainwindow test_sources test_map test_interviews test_claims test_search test_history test_review test_spell test_worktools test_shortcuts)
        add_executable(${t} tests/${t}.cpp)
        target_link_libraries(${t} PRIVATE midden_core Qt6::Test)
        target_compile_definitions(${t} PRIVATE MIDDEN_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
        add_test(NAME ${t} COMMAND ${t})
        set_tests_properties(${t} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach ()
endif ()

# Installation: the program, MicroTeX's fonts, and on Linux the desktop entry, icon
# and AppStream data. On Windows and macOS Qt's deploy script copies the Qt libraries
# and plugins next to the program (windeployqt / macdeployqt).
include(GNUInstallDirs)
# The example projects, one per interface language (Tools::exampleFor), built by
# tools/example-builder; Kant was made before the builder existed.
set(MIDDEN_EXAMPLES examples/Mill-example examples/Kant-przyklad examples/Solovyov-primer
    examples/Kierkegaard-eksempel examples/Mengzi-shili examples/Nishida-rei)
if (APPLE)
    install(TARGETS midden BUNDLE DESTINATION .)
    install(DIRECTORY ${MICROTEX_DIR}/res/ DESTINATION MIDDEN.app/Contents/Resources/microtex-res)
    # Licences of everything in the bundle; complete-bundle.sh adds those of Homebrew's libraries.
    install(FILES LICENSE packaging/macos/THIRD-PARTY-NOTICES.txt DESTINATION MIDDEN.app/Contents/Resources)
    install(DIRECTORY packaging/windows/licenses/ DESTINATION MIDDEN.app/Contents/Resources/licenses)
    install(FILES ${MICROTEX_DIR}/LICENSE DESTINATION MIDDEN.app/Contents/Resources/licenses/microtex)
    install(DIRECTORY ${MIDDEN_EXAMPLES} DESTINATION MIDDEN.app/Contents/Resources/examples PATTERN ".midden" EXCLUDE PATTERN "private" EXCLUDE PATTERN "export" EXCLUDE)
elseif (WIN32)
    # bin/ beside Qt's DLLs (where Qt's deploy script puts them, with plugins/ next to bin/).
    install(TARGETS midden RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(DIRECTORY ${MICROTEX_DIR}/res/ DESTINATION microtex-res)
    install(DIRECTORY ${MIDDEN_EXAMPLES} DESTINATION examples PATTERN ".midden" EXCLUDE PATTERN "private" EXCLUDE PATTERN "export" EXCLUDE)
else ()
    install(TARGETS midden RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(DIRECTORY ${MICROTEX_DIR}/res/ DESTINATION ${CMAKE_INSTALL_DATADIR}/midden/microtex-res)
    install(DIRECTORY ${MIDDEN_EXAMPLES} DESTINATION ${CMAKE_INSTALL_DATADIR}/midden/examples PATTERN ".midden" EXCLUDE PATTERN "private" EXCLUDE PATTERN "export" EXCLUDE)
    install(FILES packaging/linux/${MIDDEN_APP_ID}.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES packaging/linux/${MIDDEN_APP_ID}.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
    install(FILES resources/icons/midden.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
            RENAME ${MIDDEN_APP_ID}.svg)
endif ()
if (WIN32)
    # The VC runtime comes from InstallRequiredSystemLibraries (zip) or the Store's VCLibs
    # framework (MSIX): no vc_redist installer in the folder.
    qt_generate_deploy_app_script(TARGET midden OUTPUT_SCRIPT midden_deploy NO_UNSUPPORTED_PLATFORM_ERROR
                                  DEPLOY_TOOL_OPTIONS --no-compiler-runtime)
    install(SCRIPT ${midden_deploy})
elseif (APPLE)
    # Libraries outside Qt's own prefix (Homebrew's md4c, libgit2 and theirs; KDE
    # Frameworks built by hand) are found through these folders, separated by ";".
    set(MIDDEN_MACOS_LIBPATH "" CACHE STRING "Folders macdeployqt searches for libraries")
    set(midden_libpath_options)
    foreach (dir IN LISTS MIDDEN_MACOS_LIBPATH)
        list(APPEND midden_libpath_options "-libpath=${dir}")
    endforeach ()
    qt_generate_deploy_app_script(TARGET midden OUTPUT_SCRIPT midden_deploy NO_UNSUPPORTED_PLATFORM_ERROR
                                  DEPLOY_TOOL_OPTIONS ${midden_libpath_options})
    install(SCRIPT ${midden_deploy})
endif ()
if (WIN32)
    # Licences of everything in the folder, and tools MIDDEN runs shipped beside it
    # (bin/tools/pandoc.exe: Tools::findExecutable looks there first).
    install(FILES LICENSE packaging/windows/THIRD-PARTY-NOTICES.txt DESTINATION .)
    install(DIRECTORY packaging/windows/licenses/ DESTINATION licenses)
    install(FILES ${MICROTEX_DIR}/LICENSE DESTINATION licenses/microtex)
    set(MIDDEN_BUNDLE_TOOLS "" CACHE PATH "A folder of programs to ship in bin/tools (pandoc.exe …)")
    if (MIDDEN_BUNDLE_TOOLS)
        install(DIRECTORY "${MIDDEN_BUNDLE_TOOLS}/" DESTINATION ${CMAKE_INSTALL_BINDIR}/tools)
    endif ()
    # windeployqt copies Qt and its plugins, but not every Qt module MIDDEN links (Qt PDF
    # Widgets was missing) and nothing outside Qt (KF6, libgit2, md4c, tinyxml2): every DLL
    # the program needs, found by walking its imports through the folders they come from.
    # The Visual C++ runtime beside the program, for computers without the redistributable
    # (a Store package gets it from the VCLibs framework instead).
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
    set(CMAKE_INSTALL_OPENMP_LIBRARIES TRUE) # for the whisper.cpp program MIDDEN sets up
    include(InstallRequiredSystemLibraries)
    file(TO_CMAKE_PATH "$ENV{SystemRoot}/System32" MIDDEN_SYSTEM32)
    set(MIDDEN_DLL_DIRS "$<TARGET_FILE_DIR:Qt6::Core>" "$<TARGET_FILE_DIR:KF6::SyntaxHighlighting>" "${MIDDEN_SYSTEM32}")
    if (DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
        list(APPEND MIDDEN_DLL_DIRS "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin")
    endif ()
    install(CODE "
        file(GET_RUNTIME_DEPENDENCIES
            EXECUTABLES \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}/$<TARGET_FILE_NAME:midden>\"
            RESOLVED_DEPENDENCIES_VAR midden_deps
            UNRESOLVED_DEPENDENCIES_VAR midden_missing
            CONFLICTING_DEPENDENCIES_PREFIX midden_conflict
            DIRECTORIES ${MIDDEN_DLL_DIRS}
            PRE_EXCLUDE_REGEXES [[api-ms-.*]] [[ext-ms-.*]]
            POST_EXCLUDE_REGEXES [[.*[/\\\\][Ss]ystem32[/\\\\].*]] [[.*[/\\\\][Ww]in[Ss]x[Ss][/\\\\].*]])
        # Found twice (one copy already beside the program, put there by windeployqt): kept.
        foreach (dll IN LISTS midden_deps)
            cmake_path(GET dll FILENAME name)
            if (EXISTS \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}/\${name}\")
                list(REMOVE_ITEM midden_deps \"\${dll}\")
            endif ()
        endforeach ()
        foreach (dll IN LISTS midden_deps)
            file(INSTALL \"\${dll}\" DESTINATION \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}\")
        endforeach ()
        if (midden_missing)
            message(WARNING \"DLLs not found: \${midden_missing}\")
        endif ()
    ")
endif ()
