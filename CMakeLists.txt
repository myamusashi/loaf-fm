cmake_minimum_required(VERSION 3.28)

project(
    loaf
    VERSION 0.6.0
    DESCRIPTION "Material 3 Expressive file manager in C++26, Qt 6, QML, and GLSL"
    LANGUAGES CXX
)

# Drop Nix store dirs from implicit include lists so compile_commands.json keeps
# real target includes explicit while re-injecting the GCC/glibc toolchain dirs.
set(LOAF_TOOLCHAIN_REGEX "nix/store.*(gcc|glibc)")
set(LOAF_NIX_TOOLCHAIN_DIRS ${CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES})
list(FILTER LOAF_NIX_TOOLCHAIN_DIRS INCLUDE REGEX "${LOAF_TOOLCHAIN_REGEX}")
list(FILTER CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES EXCLUDE REGEX "nix/store")
foreach(LOAF_DIR IN LISTS LOAF_NIX_TOOLCHAIN_DIRS)
    add_compile_options(-isystem${LOAF_DIR})
endforeach()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_AUTORCC ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_AUTOGEN_ORIGIN_DEPENDS OFF)
set(CMAKE_AUTOGEN_PARALLEL AUTO)

# Enforce GCC 16+
if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_VERSION VERSION_LESS "16.0")
    message(FATAL_ERROR
        "loaf requires GCC 16 or newer (found ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION})."
    )
endif()

# Build options
option(LOAF_PRODUCTION "Enable production defaults (LTO, contracts=ignore)" OFF)
option(LOAF_ENABLE_TESTS "Build Qt Test unit test suite" ON)
option(LOAF_QML_CACHEGEN "Enable QML AOT compilation via qmlcachegen" ON)
if(LOAF_PRODUCTION)
    set(LOAF_SHARED_CORE_DEFAULT OFF)
else()
    set(LOAF_SHARED_CORE_DEFAULT ON)
endif()
option(LOAF_SHARED_CORE "Build loaf_core_lib as a shared library in non-production builds for faster test relinking" ${LOAF_SHARED_CORE_DEFAULT})
if(LOAF_PRODUCTION)
    set(LOAF_SHARED_CORE OFF)
endif()
option(LOAF_ENABLE_SANITIZERS "Enable ASan and UBSan" OFF)
option(LOAF_ENABLE_ANALYZER "Enable GCC -fanalyzer static analysis" OFF)
option(LOAF_ENABLE_WERROR "Treat compiler warnings as errors (CI)" OFF)
set(LOAF_CONTRACTS "auto" CACHE STRING "C++26 contracts semantic (auto, enforce, observe, ignore, quick_enforce)")
set_property(CACHE LOAF_CONTRACTS PROPERTY STRINGS auto enforce observe ignore quick_enforce)

if(LOAF_CONTRACTS STREQUAL "auto")
    if(LOAF_PRODUCTION)
        set(LOAF_CONTRACTS_SEMANTIC "ignore")
    else()
        set(LOAF_CONTRACTS_SEMANTIC "enforce")
    endif()
else()
    set(LOAF_CONTRACTS_SEMANTIC "${LOAF_CONTRACTS}")
endif()

if(LOAF_PRODUCTION)
    set(LOAF_NO_PCH_DEFAULT OFF)
else()
    set(LOAF_NO_PCH_DEFAULT ON)
endif()
option(LOAF_NO_PCH "Disable precompiled headers (defaults ON in dev for ccache, OFF in production)" ${LOAF_NO_PCH_DEFAULT})
if(LOAF_ENABLE_ANALYZER)
    set(LOAF_NO_PCH ON)
endif()

# Optional ccache/sccache for fast iteration when PCH is disabled (GCC .gch PCH
# is uncacheable in ccache without sloppiness overrides).
if(LOAF_NO_PCH AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
    find_program(CCACHE_PROGRAM ccache)
    if(CCACHE_PROGRAM)
        set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
    else()
        find_program(SCCACHE_PROGRAM sccache)
        if(SCCACHE_PROGRAM)
            set(CMAKE_CXX_COMPILER_LAUNCHER "${SCCACHE_PROGRAM}")
        endif()
    endif()
endif()

find_program(MOLD_LINKER mold)
if(MOLD_LINKER)
    if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.29")
        if(NOT CMAKE_LINKER_TYPE)
            set(CMAKE_LINKER_TYPE MOLD)
        endif()
    else()
        add_link_options(-fuse-ld=mold)
    endif()
endif()

if(LOAF_PRODUCTION)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT ipo_supported OUTPUT ipo_error)
    if(ipo_supported)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
    endif()
endif()

# Build metadata (channel + short git commit)
if(DEFINED ENV{LOAF_CHANNEL} AND NOT "$ENV{LOAF_CHANNEL}" STREQUAL "")
    set(LOAF_CHANNEL "$ENV{LOAF_CHANNEL}")
else()
    set(LOAF_CHANNEL "stable")
endif()

if(DEFINED ENV{LOAF_BUILD_COMMIT} AND NOT "$ENV{LOAF_BUILD_COMMIT}" STREQUAL "")
    set(LOAF_BUILD_COMMIT "$ENV{LOAF_BUILD_COMMIT}")
else()
    find_package(Git QUIET)
    if(GIT_FOUND)
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" rev-parse --short=7 HEAD
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            OUTPUT_VARIABLE LOAF_BUILD_COMMIT
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
        )
    endif()
    if(NOT LOAF_BUILD_COMMIT)
        set(LOAF_BUILD_COMMIT "unknown")
    endif()
endif()

# Qt 6.12 & system dependencies
set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.12 REQUIRED COMPONENTS
    Core
    Gui
    Qml
    Quick
    QuickControls2
    Multimedia
    DBus
    Network
    ShaderTools
    LinguistTools
)

if(LOAF_ENABLE_TESTS)
    find_package(Qt6 6.12 REQUIRED COMPONENTS Test)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(QRENCODE REQUIRED IMPORTED_TARGET libqrencode)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil libswscale)
pkg_check_modules(MUPDF REQUIRED IMPORTED_TARGET mupdf)
pkg_check_modules(LIBPNG REQUIRED IMPORTED_TARGET libpng)
pkg_check_modules(GHOSTTY_VT REQUIRED IMPORTED_TARGET libghostty-vt)

qt_standard_project_setup(REQUIRES 6.12)

# Explicit -O0 in Debug overrides Nix gcc-wrapper's implicit -O2 from fortify hardening.
add_compile_options(
    $<$<CONFIG:Debug>:-O0>
    $<$<CONFIG:Debug>:-Wp,-U_FORTIFY_SOURCE>
)

include(GNUInstallDirs)

# Shared compile/link flags for Loaf targets
add_library(loaf_compile_options INTERFACE)
target_compile_options(loaf_compile_options INTERFACE
    -freflection
    -fcontracts
    -fcontract-evaluation-semantic=${LOAF_CONTRACTS_SEMANTIC}
    -Wall
    -Wextra
    -Wpedantic
    -Wshadow
    -Wnon-virtual-dtor
    -Woverloaded-virtual
    -Wformat=2
    -Werror=return-type
)
target_link_libraries(loaf_compile_options INTERFACE stdc++exp)
target_compile_definitions(loaf_compile_options INTERFACE
    LOAF_VERSION="${PROJECT_VERSION}"
    LOAF_CHANNEL="${LOAF_CHANNEL}"
    LOAF_BUILD_COMMIT="${LOAF_BUILD_COMMIT}"
    LOAF_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    LOAF_SHELL_INTEGRATION_INSTALL_DIR="${CMAKE_INSTALL_FULL_DATADIR}/loaf/shell-integration"
)

if(LOAF_ENABLE_WERROR)
    target_compile_options(loaf_compile_options INTERFACE -Werror)
endif()

if(LOAF_ENABLE_ANALYZER)
    target_compile_options(loaf_compile_options INTERFACE
        -fanalyzer
        -Wno-analyzer-malloc-leak
    )
endif()

if(LOAF_ENABLE_SANITIZERS)
    target_compile_options(loaf_compile_options INTERFACE
        -fsanitize=address,undefined
        -fno-omit-frame-pointer
    )
    target_link_options(loaf_compile_options INTERFACE
        -fsanitize=address,undefined
    )
endif()

include(cmake/pch.cmake)

# Pure C++ backend library (SHARED in dev for fast test relinking, STATIC in production for LTO)
if(LOAF_SHARED_CORE)
    set(CMAKE_LINK_DEPENDS_NO_SHARED ON)
    qt_add_library(loaf_core_lib SHARED)
else()
    qt_add_library(loaf_core_lib STATIC)
endif()

target_sources(loaf_core_lib PRIVATE
    cpp/src/utils/ConstexprUtil.hpp
    cpp/src/utils/DbusUtil.hpp
    cpp/src/utils/DbusUtil.cpp
    cpp/src/utils/FileUtil.hpp
    cpp/src/utils/FileUtil.cpp
    cpp/src/utils/FormatUtil.hpp
    cpp/src/utils/FormatUtil.cpp
    cpp/src/utils/GuiDispatcher.hpp
    cpp/src/utils/JsonUtil.hpp
    cpp/src/utils/MountUtil.hpp
    cpp/src/utils/MountUtil.cpp
    cpp/src/utils/PngUtil.hpp
    cpp/src/utils/PngUtil.cpp
    cpp/src/utils/PosixInfoUtil.hpp
    cpp/src/utils/PosixInfoUtil.cpp
    cpp/src/utils/ProcessUtil.hpp
    cpp/src/utils/ProcessUtil.cpp
    cpp/src/utils/ReflectionUtil.hpp
    cpp/src/utils/ScopedFd.hpp
    cpp/src/utils/ScopedFd.cpp
    cpp/src/utils/StringHash.hpp
    cpp/src/utils/StringUtil.hpp
    cpp/src/utils/StringUtil.cpp
    cpp/src/utils/UriUtil.hpp
    cpp/src/utils/UriUtil.cpp
    cpp/src/core/Error.hpp
    cpp/src/core/Util.hpp
    cpp/src/core/Util.cpp
    cpp/src/core/WorkerThread.hpp
    cpp/src/core/WorkerThread.cpp
    cpp/src/core/AsyncProcess.hpp
    cpp/src/core/AsyncProcess.cpp
    cpp/src/core/Message.hpp
    cpp/src/core/Message.cpp
    cpp/src/core/AdminSnapshot.hpp
    cpp/src/core/AdminSnapshot.cpp
    cpp/src/core/SettingsStore.hpp
    cpp/src/core/SettingsStore.cpp
    cpp/src/core/VisitTracker.hpp
    cpp/src/core/VisitTracker.cpp
    cpp/src/core/Startup.hpp
    cpp/src/core/Startup.cpp
    cpp/src/core/UndoStack.hpp
    cpp/src/core/UndoStack.cpp
    cpp/src/core/CoreHelpers.hpp
    cpp/src/core/CoreHelpers.cpp
    cpp/src/core/OperationTracker.hpp
    cpp/src/core/OperationTracker.cpp
    cpp/src/core/ShareController.hpp
    cpp/src/core/ShareController.cpp
    cpp/src/core/DriveController.hpp
    cpp/src/core/DriveController.cpp
    cpp/src/core/UsbFlashController.hpp
    cpp/src/core/UsbFlashController.cpp
    cpp/src/core/DiskFormatController.hpp
    cpp/src/core/DiskFormatController.cpp
    cpp/src/core/AppearanceController.hpp
    cpp/src/core/AppearanceController.cpp
    cpp/src/core/AppLaunchService.hpp
    cpp/src/core/AppLaunchService.cpp
    cpp/src/core/NetworkController.hpp
    cpp/src/core/NetworkController.cpp
    cpp/src/core/PlacesController.hpp
    cpp/src/core/PlacesController.cpp
    cpp/src/core/ArchiveController.hpp
    cpp/src/core/ArchiveController.cpp
    cpp/src/core/FileInspectionController.hpp
    cpp/src/core/FileInspectionController.cpp
    cpp/src/core/FileOperationsController.hpp
    cpp/src/core/FileOperationsController.cpp
    cpp/src/core/DiskUsageController.hpp
    cpp/src/core/DiskUsageController.cpp
    cpp/src/core/LoafCore.hpp
    cpp/src/core/LoafCore.cpp
    cpp/src/fs/file/Entry.hpp
    cpp/src/fs/file/Classifier.hpp
    cpp/src/fs/file/Classifier.cpp
    cpp/src/fs/file/Filter.hpp
    cpp/src/fs/file/Filter.cpp
    cpp/src/fs/file/DateBucketing.hpp
    cpp/src/fs/file/DateBucketing.cpp
    cpp/src/fs/file/Sorter.hpp
    cpp/src/fs/file/Sorter.cpp
    cpp/src/fs/ListDiff.hpp
    cpp/src/fs/ListDiff.cpp
    cpp/src/fs/DirectoryScanner.hpp
    cpp/src/fs/DirectoryScanner.cpp
    cpp/src/fs/FolderWatcher.hpp
    cpp/src/fs/FolderWatcher.cpp
    cpp/src/fs/SizeTotals.hpp
    cpp/src/fs/SizeTotals.cpp
    cpp/src/fs/diskusage/Tree.hpp
    cpp/src/fs/diskusage/Tree.cpp
    cpp/src/fs/diskusage/Scanner.hpp
    cpp/src/fs/diskusage/Scanner.cpp
    cpp/src/fs/file/OperationRunner.hpp
    cpp/src/fs/file/OperationRunner.cpp
    cpp/src/fs/TrashService.hpp
    cpp/src/fs/TrashService.cpp
    cpp/src/fs/archive/Entries.hpp
    cpp/src/fs/archive/Entries.cpp
    cpp/src/fs/archive/CommandBuilder.hpp
    cpp/src/fs/archive/CommandBuilder.cpp
    cpp/src/fs/archive/SafeExtractor.hpp
    cpp/src/fs/archive/SafeExtractor.cpp
    cpp/src/fs/archive/Service.hpp
    cpp/src/fs/archive/Service.cpp
    cpp/src/fs/SearchService.hpp
    cpp/src/fs/SearchService.cpp
    cpp/src/fs/GroupedRowsModel.hpp
    cpp/src/fs/GroupedRowsModel.cpp
    cpp/src/fs/pane/Location.hpp
    cpp/src/fs/pane/Location.cpp
    cpp/src/fs/EntrySerializer.hpp
    cpp/src/fs/EntrySerializer.cpp
    cpp/src/fs/pane/Selection.hpp
    cpp/src/fs/pane/Selection.cpp
    cpp/src/fs/PickerFilter.hpp
    cpp/src/fs/PickerFilter.cpp
    cpp/src/fs/pane/BandHitTester.hpp
    cpp/src/fs/pane/BandHitTester.cpp
    cpp/src/fs/pane/DataLoader.hpp
    cpp/src/fs/pane/DataLoader.cpp
    cpp/src/fs/pane/MetadataCache.hpp
    cpp/src/fs/pane/MetadataCache.cpp
    cpp/src/fs/pane/SizeSummary.hpp
    cpp/src/fs/pane/SizeSummary.cpp
    cpp/src/fs/file/PaneModel.hpp
    cpp/src/fs/file/PaneModel.cpp
    cpp/src/desktop/SystemAppearance.hpp
    cpp/src/desktop/SystemAppearance.cpp
    cpp/src/desktop/SystemIdentity.hpp
    cpp/src/desktop/SystemIdentity.cpp
    cpp/src/desktop/ThemeEngine.hpp
    cpp/src/desktop/ThemeEngine.cpp
    cpp/src/desktop/AppDbusService.hpp
    cpp/src/desktop/AppDbusService.cpp
    cpp/src/desktop/ClipboardService.hpp
    cpp/src/desktop/ClipboardService.cpp
    cpp/src/desktop/InputEventFilter.hpp
    cpp/src/desktop/InputEventFilter.cpp
    cpp/src/desktop/NativeBridge.hpp
    cpp/src/desktop/NativeBridge.cpp
    cpp/src/desktop/MimeMatcher.hpp
    cpp/src/desktop/MimeMatcher.cpp
    cpp/src/desktop/thumbnail/Renderer.hpp
    cpp/src/desktop/ExternalThumbnailerRunner.hpp
    cpp/src/desktop/ExternalThumbnailerRunner.cpp
    cpp/src/desktop/FfmpegThumbnailRenderer.hpp
    cpp/src/desktop/FfmpegThumbnailRenderer.cpp
    cpp/src/desktop/mupdf/Document.hpp
    cpp/src/desktop/mupdf/Document.cpp
    cpp/src/desktop/mupdf/ThumbnailRenderer.hpp
    cpp/src/desktop/mupdf/ThumbnailRenderer.cpp
    cpp/src/desktop/DocumentPageProvider.hpp
    cpp/src/desktop/DocumentPageProvider.cpp
    cpp/src/desktop/AudioMetadataReader.hpp
    cpp/src/desktop/AudioMetadataReader.cpp
    cpp/src/desktop/LayeredImageExtractor.hpp
    cpp/src/desktop/LayeredImageExtractor.cpp
    cpp/src/desktop/thumbnail/MemoryCache.hpp
    cpp/src/desktop/thumbnail/MemoryCache.cpp
    cpp/src/desktop/thumbnail/DiskCache.hpp
    cpp/src/desktop/thumbnail/DiskCache.cpp
    cpp/src/desktop/thumbnail/PngCodec.hpp
    cpp/src/desktop/thumbnail/PngCodec.cpp
    cpp/src/desktop/thumbnail/Provider.hpp
    cpp/src/desktop/thumbnail/Provider.cpp
    cpp/src/desktop/thumbnail/Worker.hpp
    cpp/src/desktop/thumbnail/Worker.cpp
    cpp/src/desktop/CustomIconStore.hpp
    cpp/src/desktop/CustomIconStore.cpp
    cpp/src/desktop/IconResolver.hpp
    cpp/src/desktop/IconResolver.cpp
    cpp/src/desktop/xdg/CollectionsStore.hpp
    cpp/src/desktop/xdg/CollectionsStore.cpp
    cpp/src/desktop/xdg/UserDirs.hpp
    cpp/src/desktop/xdg/UserDirs.cpp
    cpp/src/desktop/AppRegistry.hpp
    cpp/src/desktop/AppRegistry.cpp
    cpp/src/desktop/MimeAppsStore.cpp
    cpp/src/desktop/Launcher.hpp
    cpp/src/desktop/Launcher.cpp
    cpp/src/desktop/TerminalResolver.hpp
    cpp/src/desktop/TerminalResolver.cpp
    cpp/src/desktop/Integration.hpp
    cpp/src/desktop/Integration.cpp
    cpp/src/desktop/udisks/Client.hpp
    cpp/src/desktop/udisks/Client.cpp
    cpp/src/desktop/udisks/Codec.hpp
    cpp/src/desktop/udisks/Codec.cpp
    cpp/src/desktop/udisks/FormatClient.cpp
    cpp/src/desktop/udisks/JobWatcher.hpp
    cpp/src/desktop/udisks/JobWatcher.cpp
    cpp/src/desktop/udisks/PrepareChain.hpp
    cpp/src/desktop/udisks/PrepareChain.cpp
    cpp/src/desktop/udisks/TargetUtil.hpp
    cpp/src/desktop/udisks/TargetUtil.cpp
    cpp/src/desktop/DiskImageService.hpp
    cpp/src/desktop/DiskImageService.cpp
    cpp/src/desktop/usbflash/Service.hpp
    cpp/src/desktop/usbflash/Targets.cpp
    cpp/src/desktop/usbflash/Service.cpp
    cpp/src/desktop/diskformat/Service.hpp
    cpp/src/desktop/diskformat/Targets.cpp
    cpp/src/desktop/diskformat/Service.cpp
    cpp/src/desktop/drive/Manager.hpp
    cpp/src/desktop/drive/Manager.cpp
    cpp/src/desktop/drive/Discovery.cpp
    cpp/src/desktop/FileInfoProvider.hpp
    cpp/src/desktop/FileInfoProvider.cpp
    cpp/src/desktop/MetadataExtractor.hpp
    cpp/src/desktop/MetadataExtractor.cpp
    cpp/src/desktop/QuickLookProvider.hpp
    cpp/src/desktop/QuickLookProvider.cpp
    cpp/src/desktop/portal/Filter.hpp
    cpp/src/desktop/portal/Filter.cpp
    cpp/src/desktop/portal/RequestNormalizer.hpp
    cpp/src/desktop/portal/RequestNormalizer.cpp
    cpp/src/desktop/portal/DbusCodec.hpp
    cpp/src/desktop/portal/DbusCodec.cpp
    cpp/src/desktop/portal/Service.hpp
    cpp/src/desktop/portal/Service.cpp
    cpp/src/network/keyring/Codec.hpp
    cpp/src/network/keyring/Codec.cpp
    cpp/src/network/keyring/Service.hpp
    cpp/src/network/keyring/Service.cpp
    cpp/src/network/RcloneService.hpp
    cpp/src/network/RcloneService.cpp
    cpp/src/network/Service.hpp
    cpp/src/network/Service.cpp
    cpp/src/network/mount/Uri.cpp
    cpp/src/network/mount/TableParser.cpp
    cpp/src/network/mount/GioRunner.hpp
    cpp/src/network/mount/GioRunner.cpp
    cpp/src/network/AvahiSmbBrowser.hpp
    cpp/src/network/AvahiSmbBrowser.cpp
    cpp/src/network/SmbDiscovery.hpp
    cpp/src/network/SmbDiscovery.cpp
    cpp/src/network/adb/Service.hpp
    cpp/src/network/adb/Parser.cpp
    cpp/src/network/adb/Service.cpp
    cpp/src/network/adb/DeviceWatcher.hpp
    cpp/src/network/adb/DeviceWatcher.cpp
    cpp/src/network/adb/FileOps.hpp
    cpp/src/network/adb/FileOps.cpp
    cpp/src/network/mtp/GvfsService.hpp
    cpp/src/network/mtp/GvfsService.cpp
    cpp/src/network/mtp/KmtpClient.hpp
    cpp/src/network/mtp/Location.cpp
    cpp/src/network/mtp/Codec.cpp
    cpp/src/network/mtp/KmtpClient.cpp
    cpp/src/network/ShareService.hpp
    cpp/src/network/ShareService.cpp
    cpp/src/graphics/qr/Encoder.hpp
    cpp/src/graphics/qr/Encoder.cpp
    cpp/src/graphics/SceneGraphGeometryUtil.hpp
    cpp/src/graphics/SceneGraphGeometryUtil.cpp
    cpp/src/graphics/qr/CodeItem.hpp
    cpp/src/graphics/qr/CodeItem.cpp
    cpp/src/graphics/SelectionOverlayItem.hpp
    cpp/src/graphics/SelectionOverlayItem.cpp
    cpp/src/graphics/DiskUsageChartItem.hpp
    cpp/src/graphics/DiskUsageChartItem.cpp
    cpp/src/ui/AppPreferences.hpp
    cpp/src/ui/AppPreferences.cpp
    cpp/src/ui/BatchRenameModel.hpp
    cpp/src/ui/BatchRenameModel.cpp
    cpp/src/ui/ContextMenuController.hpp
    cpp/src/ui/ContextMenuController.cpp
    cpp/src/ui/DiskUsageViewController.hpp
    cpp/src/ui/DiskUsageViewController.cpp
    cpp/src/ui/KeymapRegistry.hpp
    cpp/src/ui/KeymapRegistry.cpp
    cpp/src/ui/ListColumnsController.hpp
    cpp/src/ui/ListColumnsController.cpp
    cpp/src/ui/LoafFormat.hpp
    cpp/src/ui/LoafFormat.cpp
    cpp/src/ui/PcDashboardController.hpp
    cpp/src/ui/PcDashboardController.cpp
    cpp/src/ui/PickerController.hpp
    cpp/src/ui/PickerController.cpp
    cpp/src/ui/PropertiesController.hpp
    cpp/src/ui/PropertiesController.cpp
    cpp/src/ui/quicklook/Formatter.hpp
    cpp/src/ui/quicklook/Formatter.cpp
    cpp/src/ui/quicklook/Highlighter.hpp
    cpp/src/ui/quicklook/Highlighter.cpp
    cpp/src/ui/quicklook/Markdown.hpp
    cpp/src/ui/quicklook/Markdown.cpp
    cpp/src/ui/SessionController.hpp
    cpp/src/ui/SessionController.cpp
    cpp/src/ui/sidebar/Model.hpp
    cpp/src/ui/sidebar/Model.cpp
    cpp/src/ui/sidebar/Preferences.hpp
    cpp/src/ui/sidebar/Preferences.cpp
    cpp/src/terminal/ghostty/Handle.hpp
    cpp/src/terminal/ghostty/KeyMap.hpp
    cpp/src/terminal/ghostty/KeyMap.cpp
    cpp/src/terminal/ghostty/PngDecoder.hpp
    cpp/src/terminal/ghostty/PngDecoder.cpp
    cpp/src/terminal/ghostty/Terminal.hpp
    cpp/src/terminal/ghostty/Terminal.cpp
    cpp/src/terminal/ghostty/TerminalExtras.cpp
    cpp/src/terminal/PtySession.hpp
    cpp/src/terminal/PtySession.cpp
    cpp/src/terminal/Controller.hpp
    cpp/src/terminal/Controller.cpp
    cpp/src/terminal/Painter.hpp
    cpp/src/terminal/Painter.cpp
    cpp/src/terminal/Palette.hpp
    cpp/src/terminal/Palette.cpp
    cpp/src/terminal/Sync.hpp
    cpp/src/terminal/Sync.cpp
    cpp/src/terminal/ViewItem.hpp
    cpp/src/terminal/ViewItem.cpp
    cpp/src/terminal/ViewInput.cpp
    cpp/src/ui/ThemePalette.hpp
    cpp/src/ui/ThemePalette.cpp
    cpp/src/ui/ViewPrefsController.hpp
    cpp/src/ui/ViewPrefsController.cpp
)

target_include_directories(loaf_core_lib
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/cpp/src"
)

target_link_libraries(loaf_core_lib
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::DBus
    PRIVATE
        Qt6::Network
        PkgConfig::QRENCODE
        PkgConfig::FFMPEG
        PkgConfig::MUPDF
        PkgConfig::LIBPNG
        PkgConfig::GHOSTTY_VT
        loaf_compile_options
)

qt_extract_metatypes(loaf_core_lib)
# No .cpp in loaf_core_lib declares Q_OBJECT/Q_GADGET or includes .moc files;
# skipping AUTOMOC on .cpp avoids re-scanning moc on implementation-only edits.
get_target_property(LOAF_CORE_SOURCES loaf_core_lib SOURCES)
foreach(LOAF_SRC IN LISTS LOAF_CORE_SOURCES)
    if(LOAF_SRC MATCHES "\\.cpp$")
        set_source_files_properties("${LOAF_SRC}" PROPERTIES SKIP_AUTOMOC ON)
    endif()
endforeach()
loaf_pch(loaf_core_lib)

# Acyclic QML sub-modules:
# Loaf.Core -> Loaf.Theme -> Loaf.Shaders -> Loaf.Components -> {Loaf.FilePane, Loaf.Dialogs, Loaf.Settings} -> Loaf.App -> Loaf
set(QT_QML_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
if(NOT LOAF_QML_CACHEGEN)
    set(QT_QML_NO_CACHEGEN ON)
endif()

qt_add_library(loaf_qml_core STATIC)
target_link_libraries(loaf_qml_core PUBLIC loaf_core_lib PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_core)
qt_add_qml_module(loaf_qml_core
    URI Loaf.Core
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Core"
    DEPENDENCIES QtQuick
    SOURCES
        cpp/src/QmlTypes.hpp
)

qt_add_library(loaf_qml_theme STATIC)
target_link_libraries(loaf_qml_theme PUBLIC loaf_qml_core PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_theme SET qml)
qt_add_qml_module(loaf_qml_theme
    URI Loaf.Theme
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Theme"
    DEPENDENCIES Loaf.Core
    QML_FILES
        qml/theme/Messages.qml
        qml/theme/Theme.qml
)

qt_add_library(loaf_qml_shaders STATIC)
target_link_libraries(loaf_qml_shaders PUBLIC Qt6::Qml Qt6::Quick PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_shaders SET qml)
qt_add_qml_module(loaf_qml_shaders
    URI Loaf.Shaders
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Shaders"
    QML_FILES
        qml/shaders/AlphaMask.qml
        qml/shaders/CircularProgress.qml
        qml/shaders/RoundedImage.qml
        qml/shaders/WavyUsageBar.qml
)
qt_add_shaders(loaf_qml_shaders "loaf_shaders"
    PREFIX "/qt/qml/Loaf/Shaders"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES
        shaders/alpha_mask.frag
        shaders/wavy_usage_bar.frag
        shaders/rounded_image.frag
        shaders/circular_progress.frag
    GLSL "100 es,120,150"
)

# M3Shapes QML plugin module (preserved as a plugin per architecture rules)
qt_add_library(m3shapes_lib STATIC)
qt_add_qml_module(m3shapes_lib
    URI M3Shapes
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/M3Shapes"
    SOURCES
        cpp/m3shapes/CornerRounding.h
        cpp/m3shapes/Cubic.h
        cpp/m3shapes/Cubic.cpp
        cpp/m3shapes/Feature.h
        cpp/m3shapes/FloatMapping.h
        cpp/m3shapes/FloatMapping.cpp
        cpp/m3shapes/RoundedPolygon.h
        cpp/m3shapes/RoundedPolygon.cpp
        cpp/m3shapes/Morph.h
        cpp/m3shapes/Morph.cpp
        cpp/m3shapes/Shapes.h
        cpp/m3shapes/Shapes.cpp
        cpp/m3shapes/MaterialShape.h
        cpp/m3shapes/MaterialShape.cpp
)
target_include_directories(m3shapes_lib
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/cpp"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/cpp/m3shapes"
)
target_link_libraries(m3shapes_lib PUBLIC Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick)
loaf_pch(m3shapes_lib SET m3shapes)

qt_add_library(loaf_qml_components_loaf STATIC)
target_link_libraries(loaf_qml_components_loaf PUBLIC loaf_qml_core loaf_qml_theme m3shapes_lib PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_components_loaf SET qml)
qt_add_qml_module(loaf_qml_components_loaf
    URI Loaf.Components.Loaf
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Components/Loaf"
    DEPENDENCIES Loaf.Core Loaf.Theme M3Shapes
    QML_FILES
        qml/components/loaf/Button.qml
        qml/components/loaf/ButtonGroup.qml
        qml/components/loaf/CheckBox.qml
        qml/components/loaf/Dialog.qml
        qml/components/loaf/Icon.qml
        qml/components/loaf/ListGroup.qml
        qml/components/loaf/ListRow.qml
        qml/components/loaf/Menu.qml
        qml/components/loaf/MenuItem.qml
        qml/components/loaf/Popup.qml
        qml/components/loaf/QrCode.qml
        qml/components/loaf/Radio.qml
        qml/components/loaf/ScrollBar.qml
        qml/components/loaf/Segmented.qml
        qml/components/loaf/Select.qml
        qml/components/loaf/Slider.qml
        qml/components/loaf/Switch.qml
        qml/components/loaf/TextField.qml
        qml/components/loaf/TextPrompt.qml
        qml/components/loaf/Tooltip.qml
)

qt_add_library(loaf_qml_components STATIC)
target_link_libraries(loaf_qml_components PUBLIC loaf_qml_components_loaf loaf_qml_shaders PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_components SET qml)
qt_add_qml_module(loaf_qml_components
    URI Loaf.Components
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Components"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Shaders Loaf.Components.Loaf M3Shapes
    QML_FILES
        qml/components/ExpressiveSpinner.qml
        qml/components/InlineRename.qml
        qml/components/LazyOverlayLoader.qml
        qml/components/PathBar.qml
        qml/components/PopInBehavior.qml
        qml/components/RubberBandArea.qml
        qml/components/SectionHeader.qml
        qml/components/ThemedIcon.qml
        qml/components/TopIconButton.qml
        qml/components/UsageBar.qml
)

qt_add_library(loaf_qml_components_diskusage STATIC)
target_link_libraries(loaf_qml_components_diskusage PUBLIC loaf_qml_components PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_components_diskusage SET qml)
qt_add_qml_module(loaf_qml_components_diskusage
    URI Loaf.Components.DiskUsage
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Components/DiskUsage"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Components.Loaf Loaf.Components
    QML_FILES
        qml/components/diskusage/Breadcrumbs.qml
        qml/components/diskusage/Chart.qml
        qml/components/diskusage/EntryList.qml
        qml/components/diskusage/View.qml
)

qt_add_library(loaf_qml_filepane_grid STATIC)
target_link_libraries(loaf_qml_filepane_grid PUBLIC loaf_qml_components PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_filepane_grid SET qml)
qt_add_qml_module(loaf_qml_filepane_grid
    URI Loaf.FilePane.Grid
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/FilePane/Grid"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Components.Loaf Loaf.Components
    QML_FILES
        qml/filepane/grid/Card.qml
        qml/filepane/grid/View.qml
)

qt_add_library(loaf_qml_filepane_list STATIC)
target_link_libraries(loaf_qml_filepane_list PUBLIC loaf_qml_components PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_filepane_list SET qml)
qt_add_qml_module(loaf_qml_filepane_list
    URI Loaf.FilePane.List
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/FilePane/List"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Components.Loaf Loaf.Components
    QML_FILES
        qml/filepane/list/Header.qml
        qml/filepane/list/Row.qml
        qml/filepane/list/View.qml
)

qt_add_library(loaf_qml_filepane STATIC)
target_link_libraries(loaf_qml_filepane PUBLIC loaf_qml_filepane_grid loaf_qml_filepane_list PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_filepane SET qml)
qt_add_qml_module(loaf_qml_filepane
    URI Loaf.FilePane
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/FilePane"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Shaders Loaf.Components.Loaf Loaf.Components Loaf.FilePane.Grid Loaf.FilePane.List M3Shapes
    QML_FILES
        qml/filepane/ColumnPickerDialog.qml
        qml/filepane/EmptyState.qml
        qml/filepane/GroupedGridView.qml
        qml/filepane/Header.qml
        qml/filepane/HeaderColumnMenu.qml
        qml/filepane/PaneViewLoader.qml
        qml/filepane/SelectionCanvas.qml
        qml/filepane/View.qml
)

qt_add_library(loaf_qml_dialogs STATIC)
target_link_libraries(loaf_qml_dialogs PUBLIC loaf_qml_components PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_dialogs SET qml)
qt_add_qml_module(loaf_qml_dialogs
    URI Loaf.Dialogs
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Dialogs"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Shaders Loaf.Components.Loaf Loaf.Components M3Shapes
    QML_FILES
        qml/dialogs/BatchRenameDialog.qml
        qml/dialogs/ConfirmDialog.qml
        qml/dialogs/ConflictDialog.qml
        qml/dialogs/IconPickerDialog.qml
        qml/dialogs/MainTextPrompts.qml
        qml/dialogs/NetworkDriveDialog.qml
        qml/dialogs/PasswordDialog.qml
        qml/dialogs/PlaceEditDialog.qml
        qml/dialogs/ShareLinkDialog.qml
        qml/dialogs/SymlinkDialog.qml
)

qt_add_library(loaf_qml_dialogs_customize_sidebar STATIC)
target_link_libraries(loaf_qml_dialogs_customize_sidebar PUBLIC loaf_qml_components PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_dialogs_customize_sidebar SET qml)
qt_add_qml_module(loaf_qml_dialogs_customize_sidebar
    URI Loaf.Dialogs.Customize.Sidebar
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Dialogs/Customize/Sidebar"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Components.Loaf Loaf.Components
    QML_FILES
        qml/dialogs/customize/sidebar/CustomTabsTab.qml
        qml/dialogs/customize/sidebar/DrivesTab.qml
        qml/dialogs/customize/sidebar/NetworkTab.qml
        qml/dialogs/customize/sidebar/PlacesTab.qml
)

qt_add_library(loaf_qml_dialogs_customize STATIC)
target_link_libraries(loaf_qml_dialogs_customize PUBLIC loaf_qml_components loaf_qml_dialogs_customize_sidebar PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_dialogs_customize SET qml)
qt_add_qml_module(loaf_qml_dialogs_customize
    URI Loaf.Dialogs.Customize
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Dialogs/Customize"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Components.Loaf Loaf.Components Loaf.Dialogs.Customize.Sidebar
    QML_FILES
        qml/dialogs/customize/ContextMenuDialog.qml
        qml/dialogs/customize/SidebarDialog.qml
)

qt_add_library(loaf_qml_dialogs_usbflash STATIC)
target_link_libraries(loaf_qml_dialogs_usbflash PUBLIC loaf_qml_components PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_dialogs_usbflash SET qml)
qt_add_qml_module(loaf_qml_dialogs_usbflash
    URI Loaf.Dialogs.UsbFlash
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Dialogs/UsbFlash"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Components.Loaf Loaf.Components M3Shapes
    QML_FILES
        qml/dialogs/usbflash/ConfirmView.qml
        qml/dialogs/usbflash/Dialog.qml
        qml/dialogs/usbflash/ProgressView.qml
        qml/dialogs/usbflash/SetupView.qml
        qml/dialogs/usbflash/TargetList.qml
)

qt_add_library(loaf_qml_dialogs_diskformat STATIC)
target_link_libraries(loaf_qml_dialogs_diskformat PUBLIC loaf_qml_components PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_dialogs_diskformat SET qml)
qt_add_qml_module(loaf_qml_dialogs_diskformat
    URI Loaf.Dialogs.DiskFormat
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Dialogs/DiskFormat"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Components.Loaf Loaf.Components M3Shapes
    QML_FILES
        qml/dialogs/diskformat/ConfirmView.qml
        qml/dialogs/diskformat/Dialog.qml
        qml/dialogs/diskformat/EncryptionSection.qml
        qml/dialogs/diskformat/ProgressView.qml
        qml/dialogs/diskformat/SetupView.qml
        qml/dialogs/diskformat/TargetPicker.qml
)

qt_add_library(loaf_qml_dialogs_properties STATIC)
target_link_libraries(loaf_qml_dialogs_properties PUBLIC loaf_qml_dialogs loaf_qml_components_diskusage PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_dialogs_properties SET qml)
qt_add_qml_module(loaf_qml_dialogs_properties
    URI Loaf.Dialogs.Properties
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Dialogs/Properties"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Components.Loaf Loaf.Components Loaf.Components.DiskUsage Loaf.Dialogs
    QML_FILES
        qml/dialogs/properties/ChecksumsTab.qml
        qml/dialogs/properties/DetailsTab.qml
        qml/dialogs/properties/Dialog.qml
        qml/dialogs/properties/HeroCard.qml
        qml/dialogs/properties/InfoRow.qml
        qml/dialogs/properties/OpenWithTab.qml
        qml/dialogs/properties/OverviewTab.qml
        qml/dialogs/properties/PermissionsTab.qml
        qml/dialogs/properties/StatTile.qml
        qml/dialogs/properties/StorageTab.qml
)

qt_add_library(loaf_qml_dialogs_quicklook STATIC)
target_link_libraries(loaf_qml_dialogs_quicklook PUBLIC loaf_qml_components Qt6::Multimedia PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_dialogs_quicklook SET qml)
qt_add_qml_module(loaf_qml_dialogs_quicklook
    URI Loaf.Dialogs.QuickLook
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Dialogs/QuickLook"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Shaders Loaf.Components.Loaf Loaf.Components QtMultimedia
    QML_FILES
        qml/dialogs/quicklook/DocumentView.qml
        qml/dialogs/quicklook/FallbackView.qml
        qml/dialogs/quicklook/FloatingFrame.qml
        qml/dialogs/quicklook/FolderView.qml
        qml/dialogs/quicklook/ImageView.qml
        qml/dialogs/quicklook/MediaControls.qml
        qml/dialogs/quicklook/MediaView.qml
        qml/dialogs/quicklook/Preview.qml
        qml/dialogs/quicklook/PreviewBodyHost.qml
        qml/dialogs/quicklook/PropertiesCard.qml
        qml/dialogs/quicklook/TextView.qml
)

qt_add_library(loaf_qml_settings_controls STATIC)
target_link_libraries(loaf_qml_settings_controls PUBLIC loaf_qml_components PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_settings_controls SET qml)
qt_add_qml_module(loaf_qml_settings_controls
    URI Loaf.Settings.Controls
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Settings/Controls"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Components.Loaf Loaf.Components
    QML_FILES
        qml/settings/controls/Card.qml
        qml/settings/controls/Divider.qml
        qml/settings/controls/Row.qml
)

qt_add_library(loaf_qml_settings_appearance STATIC)
target_link_libraries(loaf_qml_settings_appearance PUBLIC loaf_qml_components loaf_qml_settings_controls PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_settings_appearance SET qml)
qt_add_qml_module(loaf_qml_settings_appearance
    URI Loaf.Settings.Appearance
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Settings/Appearance"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Components.Loaf Loaf.Components Loaf.Settings.Controls
    QML_FILES
        qml/settings/appearance/IconsCard.qml
        qml/settings/appearance/SidebarMenusCard.qml
        qml/settings/appearance/SurfacesCard.qml
        qml/settings/appearance/ThemeCard.qml
        qml/settings/appearance/TopBarCard.qml
)

set_source_files_properties(qml/settings/Search.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_library(loaf_qml_settings STATIC)
target_link_libraries(loaf_qml_settings PUBLIC loaf_qml_components loaf_qml_settings_controls loaf_qml_settings_appearance PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_settings SET qml)
qt_add_qml_module(loaf_qml_settings
    URI Loaf.Settings
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Settings"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Shaders Loaf.Components.Loaf Loaf.Components Loaf.Settings.Controls Loaf.Settings.Appearance M3Shapes
    QML_FILES
        qml/settings/AboutTab.qml
        qml/settings/AccessibilityTab.qml
        qml/settings/AppearanceTab.qml
        qml/settings/BehaviorTab.qml
        qml/settings/DefaultAppsTab.qml
        qml/settings/ExperimentalTab.qml
        qml/settings/FilesTab.qml
        qml/settings/NavButton.qml
        qml/settings/NavRail.qml
        qml/settings/NetworkTab.qml
        qml/settings/Search.qml
        qml/settings/ShareTab.qml
        qml/settings/ShortcutsTab.qml
        qml/settings/TextTab.qml
        qml/settings/View.qml
)

qt_add_library(loaf_qml_app_menus STATIC)
target_link_libraries(loaf_qml_app_menus PUBLIC loaf_qml_components PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_app_menus SET qml)
qt_add_qml_module(loaf_qml_app_menus
    URI Loaf.App.Menus
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/App/Menus"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Components.Loaf Loaf.Components
    QML_FILES
        qml/app/menus/CrumbMenu.qml
        qml/app/menus/DriveMenu.qml
        qml/app/menus/FileContextMenuBuilder.qml
        qml/app/menus/PlaceMenu.qml
        qml/app/menus/RmbDropMenu.qml
        qml/app/menus/SidebarMenu.qml
)

qt_add_library(loaf_qml_app_pc STATIC)
target_link_libraries(loaf_qml_app_pc PUBLIC loaf_qml_components loaf_qml_app_menus PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_app_pc SET qml)
qt_add_qml_module(loaf_qml_app_pc
    URI Loaf.App.Pc
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/App/Pc"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Components.Loaf Loaf.Components Loaf.App.Menus M3Shapes
    QML_FILES
        qml/app/pc/CustomizePanel.qml
        qml/app/pc/DriveCard.qml
        qml/app/pc/FrequentSection.qml
        qml/app/pc/HeroHeader.qml
        qml/app/pc/NetworkSection.qml
        qml/app/pc/PlacesSection.qml
        qml/app/pc/RemoteCard.qml
        qml/app/pc/RemoteMenu.qml
        qml/app/pc/View.qml
)

qt_add_library(loaf_qml_app_search STATIC)
target_link_libraries(loaf_qml_app_search PUBLIC loaf_qml_components PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_app_search SET qml)
qt_add_qml_module(loaf_qml_app_search
    URI Loaf.App.Search
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/App/Search"
    DEPENDENCIES Loaf.Theme Loaf.Components.Loaf Loaf.Components
    QML_FILES
        qml/app/search/Bar.qml
        qml/app/search/SettingsMenu.qml
)

qt_add_library(loaf_qml_app_sidebar STATIC)
target_link_libraries(loaf_qml_app_sidebar PUBLIC loaf_qml_components PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_app_sidebar SET qml)
qt_add_qml_module(loaf_qml_app_sidebar
    URI Loaf.App.Sidebar
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/App/Sidebar"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Components.Loaf Loaf.Components
    QML_FILES
        qml/app/sidebar/HeaderToggle.qml
        qml/app/sidebar/Rail.qml
        qml/app/sidebar/RailButton.qml
        qml/app/sidebar/ResizeHandle.qml
        qml/app/sidebar/RowDelegate.qml
        qml/app/sidebar/SectionDivider.qml
        qml/app/sidebar/TrashItem.qml
)

qt_add_library(loaf_qml_app_picker STATIC)
target_link_libraries(loaf_qml_app_picker PUBLIC loaf_qml_filepane loaf_qml_app_sidebar PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_app_picker SET qml)
qt_add_qml_module(loaf_qml_app_picker
    URI Loaf.App.Picker
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/App/Picker"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Components.Loaf Loaf.Components Loaf.FilePane Loaf.App.Sidebar
    QML_FILES
        qml/app/picker/Footer.qml
        qml/app/picker/Host.qml
        qml/app/picker/OverwriteDialog.qml
        qml/app/picker/SearchBox.qml
        qml/app/picker/Window.qml
)

qt_add_library(loaf_qml_app_toolbar STATIC)
target_link_libraries(loaf_qml_app_toolbar PUBLIC loaf_qml_components PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_app_toolbar SET qml)
qt_add_qml_module(loaf_qml_app_toolbar
    URI Loaf.App.Toolbar
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/App/Toolbar"
    DEPENDENCIES Loaf.Theme Loaf.Components.Loaf Loaf.Components
    QML_FILES
        qml/app/toolbar/TrashActionChip.qml
        qml/app/toolbar/ViewModeGroup.qml
)

qt_add_library(loaf_qml_app STATIC)
target_link_libraries(loaf_qml_app
    PUBLIC
        loaf_qml_filepane
        loaf_qml_dialogs
        loaf_qml_dialogs_customize
        loaf_qml_dialogs_usbflash
        loaf_qml_dialogs_diskformat
        loaf_qml_dialogs_properties
        loaf_qml_dialogs_quicklook
        loaf_qml_settings
        loaf_qml_app_pc
        loaf_qml_app_search
        loaf_qml_app_menus
        loaf_qml_app_toolbar
    PRIVATE
        loaf_compile_options
)
loaf_pch(loaf_qml_app SET qml)
qt_add_qml_module(loaf_qml_app
    URI Loaf.App
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/App"
    DEPENDENCIES
        Loaf.Core
        Loaf.Theme
        Loaf.Shaders
        Loaf.Components.Loaf
        Loaf.Components
        Loaf.FilePane
        Loaf.Dialogs
        Loaf.Dialogs.Customize
        Loaf.Dialogs.UsbFlash
        Loaf.Dialogs.DiskFormat
        Loaf.Dialogs.Properties
        Loaf.Dialogs.QuickLook
        Loaf.Settings.Controls
        Loaf.Settings.Appearance
        Loaf.Settings
        Loaf.App.Pc
        Loaf.App.Search
        Loaf.App.Menus
        Loaf.App.Toolbar
        M3Shapes
    QML_FILES
        qml/app/ContextMenuHost.qml
        qml/app/DragCoordinator.qml
        qml/app/DriveCoordinator.qml
        qml/app/FileActionCoordinator.qml
        qml/app/GlobalShortcuts.qml
        qml/app/OperationsPanel.qml
        qml/app/OverlayHost.qml
        qml/app/TabSessionCoordinator.qml
        qml/app/TabStrip.qml
        qml/app/Toast.qml
        qml/app/TopToolbar.qml
        qml/app/ViewOptionsMenu.qml
        qml/app/ViewPrefsCoordinator.qml
        qml/app/WorkspaceStage.qml
)

# App.Terminal QML module ("Loaf.App.Terminal")
qt_add_library(loaf_qml_app_terminal STATIC)
target_link_libraries(loaf_qml_app_terminal
    PUBLIC
        loaf_qml_core
        loaf_qml_theme
        loaf_qml_components_loaf
    PRIVATE
        loaf_compile_options
)
loaf_pch(loaf_qml_app_terminal SET qml)
qt_add_qml_module(loaf_qml_app_terminal
    URI Loaf.App.Terminal
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/App/Terminal"
    DEPENDENCIES
        Loaf.Core
        Loaf.Theme
        Loaf.Components.Loaf
    QML_FILES
        qml/app/terminal/DockHost.qml
        qml/app/terminal/Header.qml
        qml/app/terminal/Panel.qml
        qml/app/terminal/SearchBar.qml
)

# Entry QML module ("Loaf") — main.qml + translations
qt_add_library(loaf_backend STATIC)
target_link_libraries(loaf_backend
    PUBLIC
        loaf_qml_app
        loaf_qml_app_sidebar
        loaf_qml_app_picker
        loaf_qml_app_terminal
    PRIVATE
        loaf_compile_options
)
loaf_pch(loaf_backend SET qml)

qt_add_qml_module(loaf_backend
    URI Loaf
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf"
    DEPENDENCIES
        Loaf.Core
        Loaf.Theme
        Loaf.Shaders
        Loaf.Components.Loaf
        Loaf.Components
        Loaf.Components.DiskUsage
        Loaf.FilePane.Grid
        Loaf.FilePane.List
        Loaf.FilePane
        Loaf.Dialogs
        Loaf.Dialogs.Customize.Sidebar
        Loaf.Dialogs.Customize
        Loaf.Dialogs.UsbFlash
        Loaf.Dialogs.DiskFormat
        Loaf.Dialogs.Properties
        Loaf.Dialogs.QuickLook
        Loaf.Settings.Controls
        Loaf.Settings.Appearance
        Loaf.Settings
        Loaf.App.Pc
        Loaf.App.Search
        Loaf.App.Sidebar
        Loaf.App.Picker
        Loaf.App.Terminal
        Loaf.App.Menus
        Loaf.App.Toolbar
        Loaf.App
        M3Shapes
    QML_FILES
        qml/main.qml
)

# Translations (translations/*.ts -> embedded under :/i18n)
file(GLOB LOAF_TS_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/translations/*.ts")
if(LOAF_TS_FILES)
    qt_add_translations(loaf_backend
        TS_FILES ${LOAF_TS_FILES}
        RESOURCE_PREFIX "/i18n"
    )
endif()

foreach(LOAF_QML_MOD IN ITEMS
    loaf_qml_core
    loaf_qml_theme
    loaf_qml_shaders
    m3shapes_lib
    loaf_qml_components_loaf
    loaf_qml_components
    loaf_qml_components_diskusage
    loaf_qml_filepane_grid
    loaf_qml_filepane_list
    loaf_qml_filepane
    loaf_qml_dialogs
    loaf_qml_dialogs_customize_sidebar
    loaf_qml_dialogs_customize
    loaf_qml_dialogs_usbflash
    loaf_qml_dialogs_diskformat
    loaf_qml_dialogs_properties
    loaf_qml_dialogs_quicklook
    loaf_qml_settings_controls
    loaf_qml_settings_appearance
    loaf_qml_settings
    loaf_qml_app_pc
    loaf_qml_app_search
    loaf_qml_app_sidebar
    loaf_qml_app_picker
    loaf_qml_app_terminal
    loaf_qml_app_menus
    loaf_qml_app_toolbar
    loaf_qml_app
    loaf_backend
)
    if(TARGET "${LOAF_QML_MOD}plugin")
        loaf_pch("${LOAF_QML_MOD}plugin" SET qtplugin)
    endif()
    if(TARGET "${LOAF_QML_MOD}plugin_init")
        loaf_pch("${LOAF_QML_MOD}plugin_init" SET qtplugin)
    endif()
endforeach()

# Main executable
qt_add_executable(loaf
    cpp/src/Main.cpp
    assets/resources.qrc
)
set_target_properties(loaf PROPERTIES
    AUTOMOC OFF
    QT_QML_MODULE_NO_IMPORT_SCAN TRUE
)

target_link_libraries(loaf
    PRIVATE
        loaf_backend
        loaf_backendplugin
        loaf_qml_core
        loaf_qml_coreplugin
        loaf_qml_theme
        loaf_qml_themeplugin
        loaf_qml_shaders
        loaf_qml_shadersplugin
        loaf_qml_components_loaf
        loaf_qml_components_loafplugin
        loaf_qml_components
        loaf_qml_componentsplugin
        loaf_qml_components_diskusage
        loaf_qml_components_diskusageplugin
        loaf_qml_filepane_grid
        loaf_qml_filepane_gridplugin
        loaf_qml_filepane_list
        loaf_qml_filepane_listplugin
        loaf_qml_filepane
        loaf_qml_filepaneplugin
        loaf_qml_dialogs
        loaf_qml_dialogsplugin
        loaf_qml_dialogs_customize_sidebar
        loaf_qml_dialogs_customize_sidebarplugin
        loaf_qml_dialogs_customize
        loaf_qml_dialogs_customizeplugin
        loaf_qml_dialogs_usbflash
        loaf_qml_dialogs_usbflashplugin
        loaf_qml_dialogs_diskformat
        loaf_qml_dialogs_diskformatplugin
        loaf_qml_dialogs_properties
        loaf_qml_dialogs_propertiesplugin
        loaf_qml_dialogs_quicklook
        loaf_qml_dialogs_quicklookplugin
        loaf_qml_settings_controls
        loaf_qml_settings_controlsplugin
        loaf_qml_settings_appearance
        loaf_qml_settings_appearanceplugin
        loaf_qml_settings
        loaf_qml_settingsplugin
        loaf_qml_app_pc
        loaf_qml_app_pcplugin
        loaf_qml_app_search
        loaf_qml_app_searchplugin
        loaf_qml_app_sidebar
        loaf_qml_app_sidebarplugin
        loaf_qml_app_picker
        loaf_qml_app_pickerplugin
        loaf_qml_app_terminal
        loaf_qml_app_terminalplugin
        loaf_qml_app_menus
        loaf_qml_app_menusplugin
        loaf_qml_app_toolbar
        loaf_qml_app_toolbarplugin
        loaf_qml_app
        loaf_qml_appplugin
        m3shapes_lib
        m3shapes_libplugin
        loaf_compile_options
        Qt6::QuickControls2
        Qt6::Multimedia
)
loaf_pch(loaf)

# Unit tests
if(LOAF_ENABLE_TESTS)
    enable_testing()
    add_subdirectory(cpp/tests)
endif()

# Install rules
include(GNUInstallDirs)
install(TARGETS loaf RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES packaging/assets/loaf.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES packaging/assets/loaf.portal DESTINATION "${CMAKE_INSTALL_DATADIR}/xdg-desktop-portal/portals")
install(DIRECTORY packaging/assets/icons/hicolor DESTINATION "${CMAKE_INSTALL_DATADIR}/icons")
install(DIRECTORY assets/shell-integration DESTINATION "${CMAKE_INSTALL_DATADIR}/loaf")

install(CODE "
    if(IS_ABSOLUTE \"${CMAKE_INSTALL_BINDIR}\")
        set(LOAF_EXEC_BINDIR \"${CMAKE_INSTALL_BINDIR}\")
    else()
        set(LOAF_EXEC_BINDIR \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}\")
    endif()
    if(IS_ABSOLUTE \"${CMAKE_INSTALL_DATADIR}\")
        set(LOAF_DBUS_DIR \"\$ENV{DESTDIR}${CMAKE_INSTALL_DATADIR}/dbus-1/services\")
    else()
        set(LOAF_DBUS_DIR \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_DATADIR}/dbus-1/services\")
    endif()
    file(READ \"${CMAKE_CURRENT_SOURCE_DIR}/packaging/assets/org.freedesktop.impl.portal.desktop.loaf.service\" LOAF_DBUS_CONTENT)
    string(REPLACE \"Exec=/usr/bin/loaf\" \"Exec=\${LOAF_EXEC_BINDIR}/loaf\" LOAF_DBUS_CONTENT \"\${LOAF_DBUS_CONTENT}\")
    file(MAKE_DIRECTORY \"\${LOAF_DBUS_DIR}\")
    file(WRITE \"\${LOAF_DBUS_DIR}/org.freedesktop.impl.portal.desktop.loaf.service\" \"\${LOAF_DBUS_CONTENT}\")
")

# Convenience format-check target
find_program(CLANG_FORMAT_PROGRAM clang-format)
if(CLANG_FORMAT_PROGRAM)
    file(GLOB_RECURSE LOAF_CPP_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/cpp/src/*.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/cpp/src/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/cpp/pch/*.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/cpp/tests/*.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/cpp/tests/*.cpp"
    )
    add_custom_target(format_check
        COMMAND "${CLANG_FORMAT_PROGRAM}" --dry-run --Werror ${LOAF_CPP_SOURCES}
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Checking C++ formatting with clang-format"
    )
endif()

find_program(QMLFORMAT_PROGRAM qmlformat)
if(QMLFORMAT_PROGRAM)
    add_custom_target(qml_format_check
        COMMAND "${CMAKE_COMMAND}"
            "-DQMLFORMAT_PROGRAM=${QMLFORMAT_PROGRAM}"
            "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_qmlformat.cmake"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Checking QML formatting with qmlformat"
    )
endif()

message(STATUS "loaf ${PROJECT_VERSION} (${LOAF_CHANNEL}, commit ${LOAF_BUILD_COMMIT})")
message(STATUS "  Compiler:   ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "  Qt:         ${Qt6_VERSION}")
message(STATUS "  PCH disabled: ${LOAF_NO_PCH}")
message(STATUS "  QML cachegen: ${LOAF_QML_CACHEGEN}")
message(STATUS "  Contracts:  ${LOAF_CONTRACTS_SEMANTIC}")
message(STATUS "  Sanitizers: ${LOAF_ENABLE_SANITIZERS}")
message(STATUS "  Analyzer:   ${LOAF_ENABLE_ANALYZER}")
