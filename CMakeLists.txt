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

qt_standard_project_setup(REQUIRES 6.12)

# Explicit -O0 in Debug overrides Nix gcc-wrapper's implicit -O2 from fortify hardening.
add_compile_options(
    $<$<CONFIG:Debug>:-O0>
    $<$<CONFIG:Debug>:-Wp,-U_FORTIFY_SOURCE>
)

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
    cpp/src/core/Error.hpp
    cpp/src/core/ReflectionUtil.hpp
    cpp/src/core/ScopedFd.hpp
    cpp/src/core/StringHash.hpp
    cpp/src/core/Util.hpp
    cpp/src/core/Util.cpp
    cpp/src/core/MountUriUtil.hpp
    cpp/src/core/MountUriUtil.cpp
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
    cpp/src/core/AppearanceController.hpp
    cpp/src/core/AppearanceController.cpp
    cpp/src/core/AppLaunchService.hpp
    cpp/src/core/AppLaunchService.cpp
    cpp/src/core/NetworkController.hpp
    cpp/src/core/NetworkController.cpp
    cpp/src/core/PlacesController.hpp
    cpp/src/core/PlacesController.cpp
    cpp/src/core/FileOperationsController.hpp
    cpp/src/core/FileOperationsController.cpp
    cpp/src/core/DiskUsageController.hpp
    cpp/src/core/DiskUsageController.cpp
    cpp/src/core/LoafCore.hpp
    cpp/src/core/LoafCore.cpp
    cpp/src/fs/file/FileEntry.hpp
    cpp/src/fs/file/FileClassifier.hpp
    cpp/src/fs/file/FileClassifier.cpp
    cpp/src/fs/file/FileFilter.hpp
    cpp/src/fs/file/FileFilter.cpp
    cpp/src/fs/file/FileSorter.hpp
    cpp/src/fs/file/FileSorter.cpp
    cpp/src/fs/ListDiff.hpp
    cpp/src/fs/ListDiff.cpp
    cpp/src/fs/DirectoryScanner.hpp
    cpp/src/fs/DirectoryScanner.cpp
    cpp/src/fs/FolderWatcher.hpp
    cpp/src/fs/FolderWatcher.cpp
    cpp/src/fs/SizeTotals.hpp
    cpp/src/fs/SizeTotals.cpp
    cpp/src/fs/diskusage/DiskUsageTree.hpp
    cpp/src/fs/diskusage/DiskUsageTree.cpp
    cpp/src/fs/diskusage/DiskUsageScanner.hpp
    cpp/src/fs/diskusage/DiskUsageScanner.cpp
    cpp/src/fs/file/FileOperationRunner.hpp
    cpp/src/fs/file/FileOperationRunner.cpp
    cpp/src/fs/TrashService.hpp
    cpp/src/fs/TrashService.cpp
    cpp/src/fs/archive/ArchiveEntries.hpp
    cpp/src/fs/archive/ArchiveEntries.cpp
    cpp/src/fs/archive/ArchiveService.hpp
    cpp/src/fs/archive/ArchiveService.cpp
    cpp/src/fs/SearchService.hpp
    cpp/src/fs/SearchService.cpp
    cpp/src/fs/GroupedRowsModel.hpp
    cpp/src/fs/GroupedRowsModel.cpp
    cpp/src/fs/pane/PaneLocation.hpp
    cpp/src/fs/pane/PaneLocation.cpp
    cpp/src/fs/EntrySerializer.hpp
    cpp/src/fs/EntrySerializer.cpp
    cpp/src/fs/pane/PaneSelection.hpp
    cpp/src/fs/pane/PaneSelection.cpp
    cpp/src/fs/PickerFilter.hpp
    cpp/src/fs/PickerFilter.cpp
    cpp/src/fs/pane/PaneDataLoader.hpp
    cpp/src/fs/pane/PaneDataLoader.cpp
    cpp/src/fs/file/FilePaneModel.hpp
    cpp/src/fs/file/FilePaneModel.cpp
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
    cpp/src/desktop/thumbnail/ThumbnailRenderer.hpp
    cpp/src/desktop/ExternalThumbnailerRunner.hpp
    cpp/src/desktop/ExternalThumbnailerRunner.cpp
    cpp/src/desktop/FfmpegThumbnailRenderer.hpp
    cpp/src/desktop/FfmpegThumbnailRenderer.cpp
    cpp/src/desktop/mupdf/MupdfDocument.hpp
    cpp/src/desktop/mupdf/MupdfDocument.cpp
    cpp/src/desktop/mupdf/MupdfThumbnailRenderer.hpp
    cpp/src/desktop/mupdf/MupdfThumbnailRenderer.cpp
    cpp/src/desktop/DocumentPageProvider.hpp
    cpp/src/desktop/DocumentPageProvider.cpp
    cpp/src/desktop/AudioMetadataReader.hpp
    cpp/src/desktop/AudioMetadataReader.cpp
    cpp/src/desktop/LayeredImageExtractor.hpp
    cpp/src/desktop/LayeredImageExtractor.cpp
    cpp/src/desktop/thumbnail/ThumbnailMemoryCache.hpp
    cpp/src/desktop/thumbnail/ThumbnailMemoryCache.cpp
    cpp/src/desktop/thumbnail/ThumbnailDiskCache.hpp
    cpp/src/desktop/thumbnail/ThumbnailDiskCache.cpp
    cpp/src/desktop/thumbnail/ThumbnailPngCodec.hpp
    cpp/src/desktop/thumbnail/ThumbnailPngCodec.cpp
    cpp/src/desktop/thumbnail/ThumbnailProvider.hpp
    cpp/src/desktop/thumbnail/ThumbnailProvider.cpp
    cpp/src/desktop/CustomIconStore.hpp
    cpp/src/desktop/CustomIconStore.cpp
    cpp/src/desktop/IconResolver.hpp
    cpp/src/desktop/IconResolver.cpp
    cpp/src/desktop/xdg/XdgCollectionsStore.hpp
    cpp/src/desktop/xdg/XdgCollectionsStore.cpp
    cpp/src/desktop/xdg/XdgUserDirs.hpp
    cpp/src/desktop/xdg/XdgUserDirs.cpp
    cpp/src/desktop/DesktopAppRegistry.hpp
    cpp/src/desktop/DesktopAppRegistry.cpp
    cpp/src/desktop/DesktopLauncher.hpp
    cpp/src/desktop/DesktopLauncher.cpp
    cpp/src/desktop/TerminalResolver.hpp
    cpp/src/desktop/TerminalResolver.cpp
    cpp/src/desktop/DesktopIntegration.hpp
    cpp/src/desktop/DesktopIntegration.cpp
    cpp/src/desktop/UdisksClient.hpp
    cpp/src/desktop/UdisksClient.cpp
    cpp/src/desktop/DriveManager.hpp
    cpp/src/desktop/DriveManager.cpp
    cpp/src/desktop/FileInfoProvider.hpp
    cpp/src/desktop/FileInfoProvider.cpp
    cpp/src/desktop/MetadataExtractor.hpp
    cpp/src/desktop/MetadataExtractor.cpp
    cpp/src/desktop/QuickLookProvider.hpp
    cpp/src/desktop/QuickLookProvider.cpp
    cpp/src/desktop/portal/PortalFilter.hpp
    cpp/src/desktop/portal/PortalFilter.cpp
    cpp/src/desktop/portal/PortalRequestNormalizer.hpp
    cpp/src/desktop/portal/PortalRequestNormalizer.cpp
    cpp/src/desktop/portal/PortalDbusCodec.hpp
    cpp/src/desktop/portal/PortalDbusCodec.cpp
    cpp/src/desktop/portal/PortalService.hpp
    cpp/src/desktop/portal/PortalService.cpp
    cpp/src/network/NetworkKeyring.hpp
    cpp/src/network/NetworkKeyring.cpp
    cpp/src/network/NetworkService.hpp
    cpp/src/network/NetworkService.cpp
    cpp/src/network/AvahiSmbBrowser.hpp
    cpp/src/network/AvahiSmbBrowser.cpp
    cpp/src/network/SmbDiscovery.hpp
    cpp/src/network/SmbDiscovery.cpp
    cpp/src/network/MtpService.hpp
    cpp/src/network/MtpService.cpp
    cpp/src/network/ShareService.hpp
    cpp/src/network/ShareService.cpp
    cpp/src/graphics/qr/QrEncoder.hpp
    cpp/src/graphics/qr/QrEncoder.cpp
    cpp/src/graphics/SceneGraphGeometryUtil.hpp
    cpp/src/graphics/SceneGraphGeometryUtil.cpp
    cpp/src/graphics/qr/QrCodeItem.hpp
    cpp/src/graphics/qr/QrCodeItem.cpp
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
    cpp/src/ui/quicklook/QuickLookFormatter.hpp
    cpp/src/ui/quicklook/QuickLookFormatter.cpp
    cpp/src/ui/quicklook/QuickLookHighlighter.hpp
    cpp/src/ui/quicklook/QuickLookHighlighter.cpp
    cpp/src/ui/quicklook/QuickLookMarkdown.hpp
    cpp/src/ui/quicklook/QuickLookMarkdown.cpp
    cpp/src/ui/SessionController.hpp
    cpp/src/ui/SessionController.cpp
    cpp/src/ui/sidebar/SidebarModel.hpp
    cpp/src/ui/sidebar/SidebarModel.cpp
    cpp/src/ui/sidebar/SidebarPreferences.hpp
    cpp/src/ui/sidebar/SidebarPreferences.cpp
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

qt_add_library(loaf_qml_components STATIC)
target_link_libraries(loaf_qml_components PUBLIC loaf_qml_core loaf_qml_theme loaf_qml_shaders m3shapes_lib PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_components SET qml)
qt_add_qml_module(loaf_qml_components
    URI Loaf.Components
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Components"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Shaders M3Shapes
    QML_FILES
        qml/components/diskusage/DiskUsageBreadcrumbs.qml
        qml/components/diskusage/DiskUsageChart.qml
        qml/components/diskusage/DiskUsageEntryList.qml
        qml/components/diskusage/DiskUsageView.qml
        qml/components/ExpressiveSpinner.qml
        qml/components/InlineRename.qml
        qml/components/LazyOverlayLoader.qml
        qml/components/loaf/LoafButton.qml
        qml/components/loaf/LoafButtonGroup.qml
        qml/components/loaf/LoafCheckBox.qml
        qml/components/loaf/LoafDialog.qml
        qml/components/loaf/LoafIcon.qml
        qml/components/loaf/LoafListGroup.qml
        qml/components/loaf/LoafListRow.qml
        qml/components/loaf/LoafMenu.qml
        qml/components/loaf/LoafMenuItem.qml
        qml/components/loaf/LoafPopup.qml
        qml/components/loaf/LoafQrCode.qml
        qml/components/loaf/LoafRadio.qml
        qml/components/loaf/LoafScrollBar.qml
        qml/components/loaf/LoafSegmented.qml
        qml/components/loaf/LoafSelect.qml
        qml/components/loaf/LoafSlider.qml
        qml/components/loaf/LoafSwitch.qml
        qml/components/loaf/LoafTextField.qml
        qml/components/loaf/LoafTextPrompt.qml
        qml/components/loaf/LoafTooltip.qml
        qml/components/PathBar.qml
        qml/components/PopInBehavior.qml
        qml/components/SectionHeader.qml
        qml/components/ThemedIcon.qml
        qml/components/TopIconButton.qml
        qml/components/UsageBar.qml
)

qt_add_library(loaf_qml_filepane STATIC)
target_link_libraries(loaf_qml_filepane PUBLIC loaf_qml_components PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_filepane SET qml)
qt_add_qml_module(loaf_qml_filepane
    URI Loaf.FilePane
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/FilePane"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Shaders Loaf.Components M3Shapes
    QML_FILES
        qml/filepane/ColumnPickerDialog.qml
        qml/filepane/grid/FileGridCard.qml
        qml/filepane/grid/FileGridView.qml
        qml/filepane/FileGroupedGridView.qml
        qml/filepane/list/FileListHeader.qml
        qml/filepane/list/FileListRow.qml
        qml/filepane/list/FileListView.qml
        qml/filepane/FilePane.qml
        qml/filepane/FilePaneEmptyState.qml
        qml/filepane/FilePaneHeader.qml
        qml/filepane/FilePaneSelectionOverlay.qml
        qml/filepane/RubberBandArea.qml
)

qt_add_library(loaf_qml_dialogs STATIC)
target_link_libraries(loaf_qml_dialogs PUBLIC loaf_qml_components Qt6::Multimedia PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_dialogs SET qml)
qt_add_qml_module(loaf_qml_dialogs
    URI Loaf.Dialogs
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Dialogs"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Shaders Loaf.Components M3Shapes QtMultimedia
    QML_FILES
        qml/dialogs/BatchRenameDialog.qml
        qml/dialogs/ConfirmDialog.qml
        qml/dialogs/ConflictDialog.qml
        qml/dialogs/customize/CustomizeContextMenuDialog.qml
        qml/dialogs/customize/CustomizeSidebarDialog.qml
        qml/dialogs/IconPickerDialog.qml
        qml/dialogs/MainTextPrompts.qml
        qml/dialogs/NetworkDriveDialog.qml
        qml/dialogs/PasswordDialog.qml
        qml/dialogs/PlaceEditDialog.qml
        qml/dialogs/properties/PropertiesChecksumsTab.qml
        qml/dialogs/properties/PropertiesDetailsTab.qml
        qml/dialogs/properties/PropertiesDialog.qml
        qml/dialogs/properties/PropertiesHeroCard.qml
        qml/dialogs/properties/PropertiesInfoRow.qml
        qml/dialogs/properties/PropertiesOpenWithTab.qml
        qml/dialogs/properties/PropertiesOverviewTab.qml
        qml/dialogs/properties/PropertiesPermissionsTab.qml
        qml/dialogs/properties/PropertiesStatTile.qml
        qml/dialogs/properties/PropertiesStorageTab.qml
        qml/dialogs/quicklook/QuickLook.qml
        qml/dialogs/quicklook/QuickLookDocumentView.qml
        qml/dialogs/quicklook/QuickLookFallbackView.qml
        qml/dialogs/quicklook/QuickLookFolderView.qml
        qml/dialogs/quicklook/QuickLookImageView.qml
        qml/dialogs/quicklook/QuickLookMediaControls.qml
        qml/dialogs/quicklook/QuickLookMediaView.qml
        qml/dialogs/quicklook/QuickLookPropertiesCard.qml
        qml/dialogs/quicklook/QuickLookTextView.qml
        qml/dialogs/ShareLinkDialog.qml
        qml/dialogs/SymlinkDialog.qml
)

set_source_files_properties(qml/settings/SettingsSearch.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_library(loaf_qml_settings STATIC)
target_link_libraries(loaf_qml_settings PUBLIC loaf_qml_components PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_settings SET qml)
qt_add_qml_module(loaf_qml_settings
    URI Loaf.Settings
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/Settings"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Shaders Loaf.Components M3Shapes
    QML_FILES
        qml/settings/AboutTab.qml
        qml/settings/AccessibilityTab.qml
        qml/settings/AppearanceTab.qml
        qml/settings/BehaviorTab.qml
        qml/settings/DefaultAppsTab.qml
        qml/settings/ExperimentalTab.qml
        qml/settings/FilesTab.qml
        qml/settings/NetworkTab.qml
        qml/settings/SettingCard.qml
        qml/settings/SettingDivider.qml
        qml/settings/SettingRow.qml
        qml/settings/SettingsNavButton.qml
        qml/settings/SettingsSearch.qml
        qml/settings/SettingsView.qml
        qml/settings/ShareTab.qml
        qml/settings/ShortcutsTab.qml
        qml/settings/TextTab.qml
)

qt_add_library(loaf_qml_app STATIC)
target_link_libraries(loaf_qml_app PUBLIC loaf_qml_filepane loaf_qml_dialogs loaf_qml_settings PRIVATE loaf_compile_options)
loaf_pch(loaf_qml_app SET qml)
qt_add_qml_module(loaf_qml_app
    URI Loaf.App
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf/App"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Shaders Loaf.Components Loaf.FilePane Loaf.Dialogs Loaf.Settings M3Shapes
    QML_FILES
        qml/app/ContextMenuHost.qml
        qml/app/DragCoordinator.qml
        qml/app/DriveCard.qml
        qml/app/GlobalShortcuts.qml
        qml/app/OperationsPanel.qml
        qml/app/OverlayHost.qml
        qml/app/pc/PCView.qml
        qml/app/pc/PcCustomizePanel.qml
        qml/app/pc/PcFrequentSection.qml
        qml/app/pc/PcHeroHeader.qml
        qml/app/pc/PcNetworkSection.qml
        qml/app/pc/PcPlacesSection.qml
        qml/app/picker/PickerFooter.qml
        qml/app/picker/PickerOverwriteDialog.qml
        qml/app/picker/PickerSearchBox.qml
        qml/app/picker/PickerWindow.qml
        qml/app/RemoteCard.qml
        qml/app/search/SearchBar.qml
        qml/app/search/SearchSettingsMenu.qml
        qml/app/sidebar/Sidebar.qml
        qml/app/sidebar/SidebarHeaderToggle.qml
        qml/app/sidebar/SidebarRailButton.qml
        qml/app/sidebar/SidebarResizeHandle.qml
        qml/app/sidebar/SidebarSectionDivider.qml
        qml/app/TabStrip.qml
        qml/app/Toast.qml
        qml/app/TopToolbar.qml
        qml/app/ViewOptionsMenu.qml
        qml/app/WorkspaceStage.qml
)

# Entry QML module ("Loaf") — main.qml + translations
qt_add_library(loaf_backend STATIC)
target_link_libraries(loaf_backend
    PUBLIC
        loaf_qml_app
    PRIVATE
        loaf_compile_options
)
loaf_pch(loaf_backend SET qml)

qt_add_qml_module(loaf_backend
    URI Loaf
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Loaf"
    DEPENDENCIES Loaf.Core Loaf.Theme Loaf.Shaders Loaf.Components Loaf.FilePane Loaf.Dialogs Loaf.Settings Loaf.App M3Shapes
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
    loaf_qml_components
    loaf_qml_filepane
    loaf_qml_dialogs
    loaf_qml_settings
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
        loaf_qml_components
        loaf_qml_componentsplugin
        loaf_qml_filepane
        loaf_qml_filepaneplugin
        loaf_qml_dialogs
        loaf_qml_dialogsplugin
        loaf_qml_settings
        loaf_qml_settingsplugin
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
