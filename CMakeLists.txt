cmake_minimum_required(VERSION 3.21)
project(MDEditor VERSION 0.3.0 DESCRIPTION "Live-preview Markdown editor" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/utf-8 /W4)
else()
    add_compile_options(-Wall -Wextra)
endif()

option(MDEDITOR_BUILD_APP "Build the Qt application (disable to build only the parser and its tests)" ON)
include(CTest)

# Qt-independent Markdown parsing, shared by the app and the tests.
add_library(mdcore STATIC
    src/format/CodeFormatters.cpp
    src/markdown/BlockParser.cpp
    src/markdown/Entities.cpp
    src/markdown/InlineParser.cpp
    src/markdown/LineStyle.cpp
    src/markdown/NoteScan.cpp
    src/markdown/Completion.cpp
    src/markdown/LinkRewrite.cpp
    src/markdown/Mermaid.cpp
    src/markdown/Slides.cpp
    src/markdown/JsonCanvas.cpp
    src/markdown/Yaml.cpp
    src/markdown/BaseQuery.cpp
    src/markdown/MermaidLayout.cpp
    src/markdown/AutoPair.cpp
    src/markdown/Frontmatter.cpp
    src/markdown/TableEdit.cpp
    src/markdown/TableParser.cpp
    src/syntax/Syntax.cpp
)
target_include_directories(mdcore PUBLIC src)

if(MDEDITOR_BUILD_APP)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Qml Network)
    qt_standard_project_setup()

    add_subdirectory(third_party) # MicroTeX (math) with tinyxml2, Hunspell (spelling)

    # Everything but main(), so tests can link the real application code.
    qt_add_library(mdeditor_app STATIC
        src/app/AppSettings.cpp src/app/AppSettings.h
        src/app/AppUri.cpp src/app/AppUri.h
        src/app/Background.cpp src/app/Background.h
        src/app/Bookmarks.cpp src/app/Bookmarks.h
        src/app/CloudDrive.cpp src/app/CloudDrive.h
        src/app/CloudDrivePage.cpp src/app/CloudDrivePage.h
        src/app/EditorTab.cpp src/app/EditorTab.h
        src/app/ExternalChangeBar.cpp src/app/ExternalChangeBar.h
        src/app/Export.cpp src/app/Export.h
        src/app/FileActions.cpp src/app/FileActions.h
        src/app/Hotkeys.cpp src/app/Hotkeys.h
        src/app/HotkeysPage.cpp src/app/HotkeysPage.h
        src/app/FindBar.cpp src/app/FindBar.h
        src/app/SettingsDialog.cpp src/app/SettingsDialog.h
        src/app/MainWindow.cpp src/app/MainWindow.h
        src/app/NavigationHistory.cpp src/app/NavigationHistory.h
        src/notes/Completions.cpp src/notes/Completions.h
        src/notes/NoteEdits.cpp src/notes/NoteEdits.h
        src/notes/Snapshots.cpp src/notes/Snapshots.h
        src/notes/PropertyTypes.cpp src/notes/PropertyTypes.h
        src/app/PaletteDialog.cpp src/app/PaletteDialog.h
        src/app/PopoutWindow.cpp src/app/PopoutWindow.h
        src/app/PresentationWindow.cpp src/app/PresentationWindow.h
        src/canvas/CanvasView.cpp src/canvas/CanvasView.h
        src/bases/BaseData.cpp src/bases/BaseData.h
        src/bases/BaseView.cpp src/bases/BaseView.h
        src/app/RecentFiles.cpp src/app/RecentFiles.h
        src/app/SymbolPicker.cpp src/app/SymbolPicker.h
        src/app/SymbolSets.cpp src/app/SymbolSets.h
        src/app/TabCloseButton.cpp src/app/TabCloseButton.h
        src/app/Translation.cpp src/app/Translation.h
        src/app/TablePicker.cpp src/app/TablePicker.h
        src/app/UpdateController.cpp src/app/UpdateController.h
        src/app/VersionHistoryDialog.cpp src/app/VersionHistoryDialog.h
        src/app/Updater.cpp src/app/Updater.h
        src/app/Updates.cpp src/app/Updates.h
        src/document/Document.cpp src/document/Document.h
        src/document/Encodings.cpp src/document/Encodings.h
        src/editor/CompletionPopup.cpp src/editor/CompletionPopup.h
        src/editor/NotePreview.cpp src/editor/NotePreview.h
        src/editor/RemoteImages.cpp src/editor/RemoteImages.h
        src/editor/CodeHighlighter.cpp src/editor/CodeHighlighter.h
        src/editor/EditorTheme.cpp src/editor/EditorTheme.h
        src/editor/LivePreviewHighlighter.cpp src/editor/LivePreviewHighlighter.h
        src/editor/MarkdownEditor.cpp src/editor/MarkdownEditor.h
        src/editor/MathRenderer.cpp src/editor/MathRenderer.h
        src/editor/MermaidRenderer.cpp src/editor/MermaidRenderer.h
        src/editor/BaseBlock.cpp src/editor/BaseBlock.h
        src/editor/QueryBlock.cpp src/editor/QueryBlock.h
        src/notes/NoteIndex.cpp src/notes/NoteIndex.h
        src/pdf/PdfPages.cpp src/pdf/PdfPages.h
        src/pdf/PdfViewer.cpp src/pdf/PdfViewer.h
        src/notes/SearchQuery.cpp src/notes/SearchQuery.h
        src/notes/Templates.cpp src/notes/Templates.h
        src/format/FormatterRegistry.cpp src/format/FormatterRegistry.h
        src/panels/FolderPanel.cpp src/panels/FolderPanel.h
        src/panels/GraphView.cpp src/panels/GraphView.h
        src/panels/LinksPanel.cpp src/panels/LinksPanel.h
        src/panels/PropertiesPanel.cpp src/panels/PropertiesPanel.h
        src/panels/FilePropertiesPanel.cpp src/panels/FilePropertiesPanel.h
        src/panels/FlowLayout.cpp src/panels/FlowLayout.h
        src/panels/FootnotesPanel.cpp src/panels/FootnotesPanel.h
        src/panels/BookmarksPanel.cpp src/panels/BookmarksPanel.h
        src/panels/FileSidebar.cpp src/panels/FileSidebar.h
        src/panels/CalendarPanel.cpp src/panels/CalendarPanel.h
        src/panels/OutlinePanel.cpp src/panels/OutlinePanel.h
        src/panels/SearchPanel.cpp src/panels/SearchPanel.h
        src/panels/SideBar.cpp src/panels/SideBar.h
        src/panels/TagPanel.cpp src/panels/TagPanel.h
        src/plugins/PluginApi.cpp src/plugins/PluginApi.h
        src/plugins/PluginManager.cpp src/plugins/PluginManager.h
        src/spell/SpellChecker.cpp src/spell/SpellChecker.h
        src/theme/Theme.cpp src/theme/Theme.h
        src/theme/ThemeManager.cpp src/theme/ThemeManager.h
    )
    target_link_libraries(mdeditor_app PUBLIC mdcore microtex hunspell Qt6::Widgets Qt6::Qml Qt6::Network)
    # The PDF viewer needs Qt Pdf, an optional module: without it PDFs open in the system's viewer.
    find_package(Qt6 QUIET COMPONENTS Pdf PdfWidgets)
    if(TARGET Qt6::PdfWidgets)
        target_link_libraries(mdeditor_app PUBLIC Qt6::Pdf Qt6::PdfWidgets)
        target_compile_definitions(mdeditor_app PUBLIC MDEDITOR_HAS_PDF)
        message(STATUS "PDF viewer: on (Qt Pdf ${Qt6Pdf_VERSION})")
    else()
        message(STATUS "PDF viewer: off (Qt Pdf not found)")
    endif()
    # Compiled translations are committed (tools/update_translations.sh), so no Qt Linguist is needed to build.
    qt_add_resources(mdeditor_app "translations" PREFIX "/" FILES
        translations/mdeditor_en.qm translations/mdeditor_pl.qm)

    qt_add_executable(MDEditor WIN32 src/main.cpp)
    target_link_libraries(MDEditor PRIVATE mdeditor_app)
    target_compile_definitions(MDEditor PRIVATE MDEDITOR_VERSION="${PROJECT_VERSION}")
    if(WIN32)
        target_sources(MDEditor PRIVATE resources/windows/mdeditor.rc) # executable icon
    endif()
    # Window icon in all sizes.
    qt_add_resources(MDEditor "icons" PREFIX "/" BASE resources FILES
        resources/icons/mdeditor-16.png resources/icons/mdeditor-32.png resources/icons/mdeditor-48.png
        resources/icons/mdeditor-64.png resources/icons/mdeditor-128.png resources/icons/mdeditor-256.png)

    # The MinGW runtime of the compiler that built the app. It must win over the one windeployqt copies
    # from Qt's own MinGW, which may be an older, incompatible version (the app then hangs at startup).
    set(mingw_runtime_dlls "")
    if(MINGW)
        get_filename_component(compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
        foreach(dll libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll)
            if(EXISTS "${compiler_dir}/${dll}")
                list(APPEND mingw_runtime_dlls "${compiler_dir}/${dll}")
            endif()
        endforeach()
    endif()

    # Make a build-directory executable runnable as is (from an IDE or by double click) on Windows:
    # copy the Qt and compiler runtime DLLs next to it and point Qt at its plugins via qt.conf.
    # NO_QT_CONF: the target shares its output directory with one that already writes qt.conf.
    function(mdeditor_make_runnable target)
        cmake_parse_arguments(PARSE_ARGV 1 arg "NO_QT_CONF" "" "")
        if(NOT WIN32)
            return()
        endif()
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_RUNTIME_DLLS:${target}> ${mingw_runtime_dlls} $<TARGET_FILE_DIR:${target}>
            COMMAND_EXPAND_LISTS
        )
        if(NOT arg_NO_QT_CONF)
            file(GENERATE OUTPUT "$<TARGET_FILE_DIR:${target}>/qt.conf"
                CONTENT "[Paths]\nPrefix=${QT6_INSTALL_PREFIX}\n")
        endif()
    endfunction()
    mdeditor_make_runnable(MDEditor)

    include(GNUInstallDirs)
    include(cmake/Dictionaries.cmake)
    mdeditor_add_dictionaries(MDEditor)
    install(TARGETS MDEditor
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        BUNDLE DESTINATION .
    )
    if(UNIX AND NOT APPLE)
        install(FILES packaging/linux/mdeditor.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
        foreach(size 16 32 48 64 128 256 512)
            install(FILES resources/icons/mdeditor-${size}.png
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps RENAME mdeditor.png)
        endforeach()
        install(FILES resources/icons/mdeditor.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
    endif()
    if(MSVC)
        # The Visual C++ runtime DLLs, so the app runs without installing the VC++ redistributable.
        set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
        include(InstallRequiredSystemLibraries)
    endif()

    # `cmake --install` copies the Qt runtime next to the executable (windeployqt on Windows).
    qt_generate_deploy_app_script(
        TARGET MDEditor
        OUTPUT_SCRIPT deploy_script
        NO_UNSUPPORTED_PLATFORM_ERROR
    )
    install(SCRIPT ${deploy_script})
    if(mingw_runtime_dlls)
        install(FILES ${mingw_runtime_dlls} DESTINATION ${CMAKE_INSTALL_BINDIR}) # after deploy: overrides
    endif()

    include(cmake/Packaging.cmake) # installers: NSIS (.exe), DEB; AppImage is built in CI
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
