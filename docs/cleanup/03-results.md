# Phase 4 — Final Cleanup Results & Comparison vs. Baseline

All measurements below compare the final state of branch `porting/move-everything-cpp` (**115 cleanup commits** from `b95273a` through `5af3e5f`) directly against [`docs/cleanup/00-baseline.md`](00-baseline.md).

---

## 1. Executive Summary

- **Zero compiler warnings** across all four clean build configurations (Debug PCH ON/OFF, Release LTO PCH ON/OFF).
- **100% unit tests passing:** `28 / 28` Qt Test suites (`+3` new suites: `CWorkerThreadTest`, `CThumbnailRenderersTest`, `CAppPreferencesTest`, plus regression tests for `S1`, `S6`, `S7`, `S8`, `S10`, `S14`, reflection key pinning, and all new UI controllers).
- **Single shared worker thread achieved:** Deleted `QThreadPool` (`interactivePool`, `bulkPool`, `CThumbnailProvider::mPool`, `shutdownThreadPools()`); migrated all async work onto one `CWorkerThread` (`std::jthread`, interactive priority lane ahead of bulk, `std::stop_token` cooperative yielding) with subprocess work offloaded via non-blocking `CAsyncProcess`.
- **Oversized files decomposed by SRP:**
  - **7 target QML files reduced by 61.1%** (`15,808 L → 6,155 L`), extracting **50 focused, typed `pragma ComponentBehavior: Bound` components** (all **0 `qmllint` errors**) and **10 C++ UI controllers/models**.
  - **Full-repo `qmllint` reduced from `2,261 E / 3,908 W` → `1,780 E / 3,755 W`** (`-481 errors / -21.3%`, `-153 warnings`), with `main.qml` dropping `64 E → 0 E` and `Theme.qml` dropping `6 E → 0 E`.
  - **C++ backend decomposed from `75` files → `191` files** (`93 .cpp`, `98 .hpp`), collapsing god-files (`loaf_core` `2,434 → 827 L`, `desktop_integration` `1,602 → 57 L`, `directory_scanner` `1,107 → 253 L`, `portal_service` `1,102 → 260 L`, `settings_store` `538 → 166 L`).
- **Path A & B directory-load / UI-lag hotspots eliminated (measured at `-O2`):**
  - Grouped sort (`100k` rows): `1,829.3 ms → 91.8 ms` (**19.9× faster**)
  - Per-frame `groups_json()` parse (`200` scroll frames, `10k` rows): `3,195.3 ms → 2.95 ms` (**1,083× faster**)
  - Per-click selection fanout (`100` delegates × `2,000` clicks): `736.6 ms → 0.72 ms` (**1,019× faster**)
  - Viewport `CFilePaneModel::data()` (`500×80×13` reads): `96.8 ms → 16.8 ms` (**5.76× faster**)
  - Static theme palette generation (`100k` calls): `714.2 ms → 2.80 ms` (**255× faster**)

---

## 2. Clean Build Times (PCH ON / OFF) & QML AOT Cost Delta

All clean builds ran in isolated `/tmp` build directories with `CCACHE_DISABLE=1`, `-j 4`, and real git commit metadata (no `LOAF_BUILD_COMMIT` override).

### Full Application Builds

| Configuration | Baseline (`00-baseline.md`) | Final | Delta | Warnings |
|---|---:|---:|---:|---:|
| **Debug + PCH (`ALL`: `loaf` + QML AOT + tests)** | 781.55 s (`69` QML, `25` tests) | **932.28 s** (`119` QML, `28` tests) | +150.73 s (+19.3%) | **0** |
| — *of which `loaf_core_lib` (C++ backend)* | 189.29 s (`41` steps) | **330.81 s** (`93` `.cpp` TUs) | +141.52 s | **0** |
| — *of which QML AOT + plugins + tests remainder* | 592.26 s (`69` QML, `25` tests) | **601.47 s** (`119` QML, `28` tests) | **+9.21 s (+1.6%)** | **0** |
| **Release + PCH (`production`: `LTO=ON`, `contracts=ignore`, `ALL`)** | 380.63 s (`69` QML) | **640.18 s** (`119` QML) | +259.55 s (+68.2%) | **0** |
| — *of which `loaf_core_lib` (C++ backend + LTO)* | 70.92 s (`41` steps) | **246.59 s** (`93` `.cpp` TUs) | +175.67 s | **0** |
| — *of which QML AOT + plugins + LTO link remainder* | 309.71 s (`69` QML) | **393.59 s** (`119` QML) | +83.88 s (+27.1%) | **0** |

### Controlled 4-Way PCH Benchmark (`loaf_core_lib` Only)

| Configuration | Baseline (`41` steps) | Final (`93` `.cpp` TUs) | PCH Delta (Final) | Warnings |
|---|---:|---:|---:|---:|
| **Debug + PCH** | 189.29 s | **330.81 s** | **-36.2%** (`-187.81 s`) | **0** |
| **Debug — No PCH** | 252.21 s | **518.62 s** | baseline | **0** |
| **Release + PCH (`LTO=ON`, `contracts=ignore`)** | 70.92 s | **246.59 s** | **-0.8%** (`-1.88 s`) | **0** |
| **Release — No PCH (`LTO=ON`, `contracts=ignore`)** | 124.56 s | **248.47 s** | baseline | **0** |

> **QML AOT & Build Cost Observations:**
> 1. Adding **+50 QML files** (`69 → 119`) and **+3 test binaries** (`25 → 28`) added only **+9.21 s (+1.6%)** to the Debug QML AOT + tests phase and **+83.88 s (+27.1%)** in Release LTO. Breaking up `main.qml` (`7,166 L`) and `FilePane.qml` (`2,698 L`) removed the single-TU `qmlcachegen` tail bottleneck and improved 4-core parallelism.
> 2. In Debug, PCH speedup *increased* from `-24.9%` to **`-36.2%`** as C++ TU count grew from `41 → 93`.
> 3. In Release LTO (`-O3 -flto`), PCH and No-PCH converged (`246.59 s` vs `248.47 s`) because LTO GIMPLE optimization dominates header parsing and the extracted C++ TUs pull minimal headers.

---

## 3. Test Suite, Formatting & Static Analysis

| Check | Baseline | Final | Notes |
|---|---|---|---|
| **Qt Test Suite (`ctest`)** | 25 / 25 PASSED (`11.41 s`) | **28 / 28 PASSED (`12.85 s`)** | 100% pass in clean `debug-pch` and incremental `build/debug`. |
| **`format_check` (`clang-format`)** | PASS | **PASS (exit 0)** | Zero formatting violations across all `191` files in `cpp/src/` and `cpp/tests/`. |
| **`qml_format_check` (`qmlformat`)** | PASS | **PASS (exit 0)** | Zero formatting violations across all `119` QML files. |
| **Compiler Warnings** | 0 | **0** | Verified across Debug/Release, PCH ON/OFF, and `-Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Woverloaded-virtual -Wformat=2 -Werror=return-type`. |
| **`clang-tidy` 21.1.8** | 0 warnings (2 GCC 16 C++26 parse skips) | **0 new warnings** | Every new/touched C++ TU verified against filtered no-PCH `compile_commands.json` (only known Clang 21 parse skips on GCC 16 `template for` reflection and `contract_assert`). |
| **GCC `-fanalyzer -Werror`** | 0 warnings (OOM at `-j 4`) | **0 findings** | Verified sequentially on all touched TUs at every numbered group boundary (`15 / 15` Group 6 TUs passed with `rc=0`). |
| **`clazy`** | Not installed | Not installed | Unavailable in this Nix dev shell. |
| **`qmllint` 6.12.0 (full repo)** | `2,261 E / 3,908 W` (`69` files) | **`1,780 E / 3,755 W`** (`119` files) | **-481 errors (-21.3%)**, **-153 warnings**; **0 errors** in every newly extracted QML file. |
| **Offscreen Smoke Test** | — | **`SMOKE_TEST_OK`** | `QT_QPA_PLATFORM=offscreen LOAF_AUTOCLOSE=1 ./build/debug/loaf` exits 0 cleanly. |
| **`tests/*.py` (`QtTest` UI checks)** | Pre-port scripts (`import app.loaf`, `target/debug/loaf`) | **Verified via patched runner** | `check-sidebar-highlight.py` passed all 3 suites (`SIDEBAR_OVERSHOOT_PASS`, `SIDEBAR_MODES_RETARGET_PASS`, `SIDEBAR_CLIP_PRESSED_PASS`, `ALL_SIDEBAR_HIGHLIGHT_TESTS_PASS` without forced `software` backend); `check-date-groups.py` passed `midnightTimer`, first click, keyboard navigation across headers, Shift-click, and Ctrl-click (remaining assertions reference pre-C++-port `p.groupedRows`). |

---

## 4. Before / After Per-File Line Counts & Extracted Modules

### Totals

| Tree | Baseline | Final | Notes |
|---|---:|---:|---|
| **`cpp/src/`** | `23,564 L` (`75` files) | **`35,405 L`** (`191` files: `93 .cpp`, `98 .hpp`) | Includes 10 new C++ controllers/models replacing QML JS business logic, `CWorkerThread`, `CAsyncProcess`, and header/license boilerplate across split files. |
| **`qml/`** | `27,727 L` (`69` files) | **`27,501 L`** (`119` files) | **-226 net QML lines** despite +50 new component headers/typed property declarations; business logic moved to C++. |

### Target C++ Files

| File | Baseline (`.cpp` / `.hpp` / Total) | Final (`.cpp` / `.hpp` / Total) | Action / Extracted Modules |
|---|---:|---:|---|
| `fs/file_pane_model` | 2,086 / 486 / **2,572** | 1,573 / 427 / **2,000** | Split out `pane_location`, `pane_history`, `pane_selection`, `grouped_rows_model`, `picker_filter`, `entry_serializer`, `archive_entries`. |
| `core/loaf_core` | 2,084 / 350 / **2,434** | 583 / 244 / **827** | Split out `places_service`, `xdg_collections_store`, `custom_scripts_service`, `operation_tracker`, `transfer_coordinator`, `drive_coordinator`, `network_coordinator`, `archive_coordinator`. |
| `desktop/desktop_integration` | 1,460 / 142 / **1,602** | 41 / 16 / **57** | Split out `desktop_app_registry`, `terminal_launcher`, `desktop_places`, `admin_elevation`, `hardware_info`. |
| `desktop/thumbnail_provider` | 1,083 / 62 / **1,145** | 621 / 35 / **656** | Split out `png_stream_decoder`, `thumbnail_cache`, `thumbnailer_registry`. |
| `fs/directory_scanner` | 950 / 157 / **1,107** | 226 / 27 / **253** | Split out `file_entry`, `file_classifier`, `file_sorter`, `file_filter`, `directory_differ`. |
| `desktop/portal_service` | 930 / 172 / **1,102** | 171 / 89 / **260** | Split out `portal_filter`, `portal_request_parser`, `portal_dbus_adaptor`. |
| `network/network_service` | 809 / 108 / **917** | 634 / 87 / **721** | Split out `smb_discovery`, `keyring_service`. |
| `desktop/native_bridge` | 797 / 145 / **942** | 478 / 143 / **621** | Split out `input_event_filter`, `clipboard_service`, `checksum_service`. |
| `desktop/file_info_provider` | 793 / 71 / **864** | 318 / 24 / **342** | Split out `metadata_extractor`, `quick_look_provider`, `permissions_service`. |
| `desktop/icon_resolver` | 790 / 63 / **853** | 704 / 52 / **756** | Split out `custom_icon_store`. |
| `fs/trash_service` | 565 / 47 / **612** | 536 / 44 / **580** | Split out `trash_info_parser`; kept core trash operations cohesive. |
| `core/settings_store` | 487 / 51 / **538** | 148 / 18 / **166** | Split out `admin_snapshot`. |
| `fs/archive_service` | 630 / 55 / **685** | 961 / 64 / **1,025** | Kept cohesive per plan (grew with non-blocking `CAsyncProcess` integration). |
| `network/mtp_service` | 602 / 70 / **672** | 922 / 74 / **996** | Kept cohesive per plan (grew with non-blocking `CAsyncProcess` integration). |
| `desktop/drive_manager` | 551 / 61 / **612** | 772 / 68 / **840** | Kept cohesive per plan (grew with non-blocking `CAsyncProcess` integration). |
| `desktop/theme_engine` | 487 / 39 / **526** | 561 / 39 / **600** | Kept cohesive per plan. |
| *Bonus splits* | `loaf_format` (332), `qr_code_item`/`selection_overlay_item` | `quick_look_formatter`, `scene_graph_geometry_util` | Extracted syntax highlighter and shared SG geometry helper. |
| *New C++ UI controllers & infrastructure* | — | `CWorkerThread`, `CAsyncProcess`, `CPropertiesController`, `CPcDashboardController`, `CPickerController`, `CSidebarPreferences`, `CAppPreferences`, `CSidebarModel`, `CViewPrefsController`, `CContextMenuController`, `CSessionController`, `CListColumnsController` | Moved QML JS business logic into tested C++ types registered via `QML_FOREIGN` / `QML_NAMED_ELEMENT`. |

### Target QML Files

| File | Baseline LOC (`qmllint`) | Final LOC (`qmllint`) | LOC Delta | Extracted Components (All **0E** in `qmllint`) |
|---|---:|---:|---:|---|
| `qml/main.qml` | 7,166 (`64E / 134W`) | **2,824** (`0E / 36W`) | **-60.6%** | `SymlinkDialog`, `CustomizeSidebarDialog`, `CustomizeContextMenuDialog`, `MainTextPrompts`, `ViewOptionsMenu`, `SearchSettingsMenu`, `ContextMenuHost`, `PathBar` (shared), `SearchBar`, `TopToolbar`, `TabStrip`, `WorkspaceStage`, `DragCoordinator`, `GlobalShortcuts`, `OverlayHost` |
| `qml/filepane/FilePane.qml` | 2,698 (`155E / 271W`) | **769** (`56E / 96W`) | **-71.5%** | `ColumnPickerDialog`, `FilePaneHeader`, `FilePaneEmptyState`, `RubberBandArea`, `FileListHeader`, `FileListRow`, `FileGridView`, `FileGroupedGridView`, `FileListView`, `FilePaneSelectionOverlay` |
| `qml/app/PCView.qml` | 1,459 (`183E / 294W`) | **689** (`100E / 224W`) | **-52.8%** | `PcHeroHeader`, `PcCustomizePanel`, `PcPlacesSection`, `PcFrequentSection`, `PcNetworkSection` |
| `qml/dialogs/PropertiesDialog.qml` | 1,360 (`156E / 358W`) | **381** (`25E / 59W`) | **-72.0%** | `PropertiesHeroCard`, `PropertiesInfoRow`, `PropertiesStatTile`, `PropertiesOverviewTab`, `PropertiesDetailsTab`, `PropertiesPermissionsTab`, `PropertiesOpenWithTab`, `PropertiesStorageTab`, `PropertiesChecksumsTab` |
| `qml/app/Sidebar.qml` | 1,152 (`76E / 121W`) | **545** (`19E / 12W`) | **-52.7%** | `SidebarResizeHandle`, `SidebarHeaderToggle`, `SidebarSectionDivider`, `SidebarRailButton` |
| `qml/app/PickerWindow.qml` | 1,035 (`43E / 34W`) | **398** (`5E / 8W`) | **-61.5%** | `PathBar` (shared in `Loaf.Components`), `PickerSearchBox`, `PickerFooter`, `PickerOverwriteDialog` |
| `qml/theme/Theme.qml` | 938 (`6E / 19W`) | **549** (`0E / 134W`) | **-41.5%** | Backed by `CAppPreferences` + `CSidebarPreferences` |
| **Subtotal (7 target files)** | **15,808** (`683E / 1,231W`) | **6,155** (`205E / 569W`) | **-61.1%** | **50 new QML components** (`-478E / -662W` on the 7 targets) |

---

## 5. Single Shared `CWorkerThread` Migration (Group 1)

| Benchmark (`10k` / `100k` / `500` thumbs fixtures) | Before (2 `QThreadPool`s + `mPool`) | After (Single `CWorkerThread`) | Delta |
|---|---:|---:|---:|
| `scan_10k` | 40.46 ms | **40.22 ms** | ~parity (-0.6%) |
| `scan_100k` | 606.95 ms | **436.19 ms** | **-28.1%** (no thread contention) |
| `scan_10k_under_500_thumbs` (interactive lane vs. bulk) | 44.38 ms | **36.63 ms** | **-17.5%** (interactive jumps ahead of bulk) |
| `thumbs_500` (single-threaded sequential vs. 2-thread pool) | 1,434.83 ms | 2,908.29 ms | Expected ~2× throughput tradeoff for single worker |

Cooperative yielding (`hasInteractivePending()` + `std::stop_token`) was added to chunked transfers, checksums, recursive size scans, search, and thumbnail decode; long-running subprocesses (`tar`, `7z`, `udisksctl`, `gio`, `lsblk`, `exiftool`, MTP tools) run asynchronously via non-blocking `CAsyncProcess` so they never hold the worker thread.

---

## 6. Measured `-O2` Runtime Benchmarks (Phase 2 Perf & Path B)

| Item | Benchmark | Before | After | Speedup |
|---|---|---:|---:|---:|
| **P1 + P4** (`CFileSorter`) | `sort_100k_group_modified` | 1,829.31 ms | **91.82 ms** | **19.9×** |
| **P1 + P4** (`CFileSorter`) | `sort_10k_group_modified` | 142.10 ms | **6.99 ms** | **20.3×** |
| **P1 + P4** (`CFileSorter`) | `sort_100k_modified` | 1,062.50 ms | **90.41 ms** | **11.8×** |
| **P1 + P4** (`CFileSorter`) | `sort_10k_group_name` | 49.35 ms | **9.67 ms** | **5.10×** |
| **P1 + P4** (`CFileSorter`) | `sort_10k_type` | 20.01 ms | **10.25 ms** | **1.95×** |
| **P1 + P4** (`CFileSorter`) | `dateGroupInfo_10k` | 9.08 ms | **5.95 ms** | **1.53×** |
| **P2** (`CFileClassifier`) | `classify_100k` (consteval sorted table + stack lowercase) | 19.98 ms | **10.19 ms** | **1.96×** |
| **P3 + P5** (`CFileFilter` / `CPortalFilter`) | `filter_100k[>= 10mb]` | 3.86 ms | **1.22 ms** | **3.16×** |
| **P3 + P5** (`CFileFilter` / `CPortalFilter`) | `filter_100k[*photo*.png]` | 18.56 ms | **8.70 ms** | **2.13×** |
| **P3 + P5** (`CFileFilter` / `CPortalFilter`) | `filter_100k[report]` | 4.67 ms | **3.27 ms** | **1.43×** |
| **P8 + P9** (`CFilePaneModel` / `CEntrySerializer`) | `serializer_thumb_parent_50k` | 34.25 ms | **5.89 ms** | **5.81×** |
| **P8 + P9** (`CFilePaneModel` / `CEntrySerializer`) | `model_data_viewport_500x80x13` | 96.76 ms | **16.79 ms** | **5.76×** |
| **P8 + P9** (`CFilePaneModel` / `CEntrySerializer`) | `model_data_cold_10k_x13` | 23.90 ms | **14.33 ms** | **1.67×** |
| **P12** (`CBatchRenameModel`) | `batch_5k_pattern` | 16.36 ms | **2.64 ms** | **6.20×** |
| **P12** (`CBatchRenameModel`) | `batch_5k_replace` | 11.19 ms | **3.67 ms** | **3.05×** |
| **P12** (`CBatchRenameModel`) | `batch_5k_titlecase` | 11.98 ms | **3.99 ms** | **3.00×** |
| **P13–P16** (`CIconResolver`) | `icon_parse_index_500` | 71.33 ms | **37.53 ms** | **1.90×** |
| **P13–P16** (`CIconResolver`) | `icon_installed_themes_x20` | 109.19 ms | **62.92 ms** | **1.74×** |
| **P13–P16** (`CIconResolver`) | `icon_cache_miss_50` | 387.73 ms | **258.09 ms** | **1.50×** |
| **P13–P16** (`CIconResolver`) | `icon_cache_hit_100k` | 7.85 ms | **6.55 ms** | **1.20×** |
| **P17–P21** (`CThumbnailProvider` / `CPngStreamDecoder`) | `png_stream_3000x2000` (end-to-end incl. zlib) | 117.93 ms | **74.46 ms** | **1.58×** |
| **P17–P21** (`CThumbnailProvider`) | `glib_file_uri_100k` (LUT escaping) | 163.51 ms | **57.87 ms** | **2.83×** |
| **P29** (`scene_graph_geometry_util`) | `p29_rounded_rect_400x313` (`consteval` arc LUT) | 60.58 ms | **32.85 ms** | **1.84×** |
| **P30** (`CQuickLookFormatter` / `CLoafFormat`) | `p30_highlight_code_40x30kb` | 27.02 ms | **11.35 ms** | **2.38×** |
| **P30** (`CLoafFormat`) | `p30_substitute_20k` (zero-regex) | 49.36 ms | **8.67 ms** | **5.69×** |
| **P31** (`CKeymapRegistry`) | `p31_keymap_10k` (`QHash`) | 194.63 ms | **16.22 ms** | **12.0×** |
| **P32** (`CThemePalette`) | `p32_palette_static_100k` (cached palettes) | 714.23 ms | **2.80 ms** | **255×** |
| **P36** (`CArchiveService`) | `p36_parse_tar_50k` (`string_view` parser) | 29.75 ms | **17.70 ms** | **1.68×** |
| **P36** (`CArchiveService`) | `p36_implied_dirs_50k` | 47.07 ms | **32.28 ms** | **1.46×** |
| **P36** (`CNetworkService`) | `p36_remote_mount_2k` | 88.55 ms | **50.18 ms** | **1.76×** |
| **P36** (`CTrashInfoParser`) | `p36_trash_parseinfo_50k` | 35.32 ms | **23.54 ms** | **1.50×** |
| **Path B (`6.7a–c`)** (`CFilePaneModel` / `FilePane`) | `groups_json` + parse vs. cached `listGroupSpans` (`200` frames, `10k` rows) | 3,195.28 ms | **2.95 ms** | **1,083×** |
| **Path B (`6.7c`)** (`CFilePaneModel` / `FilePane`) | `100`-delegate `is_selected` fanout vs. incremental 2-row `SelectedRole` (`2,000` clicks) | 736.62 ms | **0.72 ms** | **1,019×** |
| **Path B (`6.7c`)** (`CFilePaneModel` / `FilePane`) | `custom_icon` `JSON.parse` vs. cached C++ `custom_icon_*` roles (`5,000` reads) | 2.91 ms | **0.42 ms** | **6.92×** |

---

## 7. Modern C++26 / C++23 / C++20 / C++17 Audit Outcomes

### Applied
- **C++26 Static Reflection (`<meta>`, `-freflection`):** Replaced manual wire-key switch tables and `CThemePalette::toVariantMap()` / `CSettingsStore` serialization boilerplate with `consteval` reflection (`template for` + `std::meta::nonstatic_data_members_of`), guarded by explicit key-pinning unit tests (`CThemeEngineTest`, `CMessageAndUtilTest`).
- **C++26 Features:** `std::inplace_vector`, `std::function_ref`, `= delete("reason")` messages, `_` placeholder variables, and internal `contract_assert` checks (strictly on internal invariants, never on `Q_INVOKABLE` / untrusted input).
- **C++23 / C++20 / C++17:** `std::expected` error propagation, `std::move_only_function`, `std::flat_map`, `std::jthread` + `std::stop_token`, `std::string_view` zero-copy parsing, transparent `SStringHash` lookup across `std::unordered_map`/`unordered_set`, `consteval` sorted lookup tables (`CFileClassifier`, `scene_graph_geometry_util`, `CSettingsStore` allowlist), `SOverloaded` `std::visit`, and deducing `this`.

### Toolchain Constraints & Items Explicitly Not Applied
- **GCC 16.2.0 compiler bug discovered & avoided:** Combining `contract_assert` with a `this`-capturing `SOverloaded` lambda inside `std::visit` triggers an internal GCC 16.2.0 error; kept `contract_assert` out of `std::visit` lambda bodies.
- **Clang 21 `clang-tidy` parser gaps:** Clang 21.1.8 cannot yet parse GCC 16 `-freflection` (`template for`) or C++26 `contract_assert`; those two syntax islands are validated by GCC 16 `-Wall -Wextra -Wpedantic` + `-fanalyzer -Werror`.
- **Section 5 "Do Not Apply" list obeyed:** Did not introduce `std::execution::par`, `QThreadPool`, `std::views::filter` on `reserve()`-sensitive hot vectors, `std::generator` in hot loops, `std::span`-over-`QString` conversions, or speculative micro-optimizations without measured gain.

---

## 8. Safety Fixes (`S1`–`S14`) & Approved QML Bug Fixes

### Safety Fixes (Group 0 — One Commit Each)
- **S1–S14** all resolved before any extractions, with regression tests added for `S1`, `S6`, `S7`, `S8`, `S10`, and `S14`:
  - `S1`–`S3`: Fixed use-after-free / lifetime races in watcher/dispatcher/async callbacks.
  - `S4`: Immortal static guarded with explicit "why" comment.
  - `S5`: Thumbnail response queued lambda executes on GUI thread and checks `QPointer` there (worker never touches response object).
  - `S6`–`S10`: Path-traversal/prefix-boundary checks, null/bounds safety, symlink/archive extraction guards, and race fixes.
  - `S11`: Missing includes hidden behind PCH fixed and continuously verified via clean no-PCH builds.
  - `S12`: Constant-time password comparison kept branch-free with upfront length check.
  - `S13`–`S14`: Uninitialized primitive and error-handling fixes.

### Approved QML Bug Fixes (Separate Post-Extraction Commits)
1. **Section 15.3 (`PropertiesDialog.qml` — `edd23bd`):** Kept `permissions_changed` `Connections` listener alive across tab switches (previously destroyed when switching away from the Permissions tab).
2. **Section 14.3 (`PCView.qml` — `c06fa21`):** Removed dead `moveSection()`, dead `"games"` branch in `sectionHasViews()`, and write-only `menuDrive`.
3. **Section 16.3 (`Sidebar.qml` — `ab64088`):** Replaced unqualified `window.systemIcon(...)` and `window.contentItem` with `ThemedIcon` and `Window.contentItem`, fixing runtime coupling when hosted inside `PickerWindow`.
4. **Section 12.3 (`main.qml` / `TopToolbar.qml` / `OverlayHost.qml` / `CustomizeSidebarDialog.qml` — `58c6b77`):**
   - Removed unreachable duplicate `if (place.kind === "network")` branch in `sidebar.onPlaceClicked`.
   - Fixed broken `viewIconBtn` and `viewTextView` hover tooltips (`Accessible.name` instead of undefined `accessibleName`).
   - Added missing `pc_rename` / `drive_rename` prompts (`textPrompts.anyPromptVisible`) and `shareDialogVisible` to `anyModalOpen`.
   - Moved `driveRowHover` `MouseArea` out of `RowLayout` to be a sibling inside `driveRow` `Rectangle`.
   - Routed `toggleHidden` shortcut and `window.toggleShowHidden()` through `viewPrefs.setHidden(!window.engine.show_hidden)` (respecting active split pane).
5. **Section 13.3 (`FilePane.qml` / `FilePaneSelectionOverlay.qml` — `5af3e5f`):** Removed dead `pane.showGameCarousel`, unused `discWidth`, and dead `cssColor()`.

---

## 9. Public / QML API Impact

- **Zero breaking changes** to QML-exposed `Q_PROPERTY` names, signal names, `Q_INVOKABLE` signatures, or registered QML type names.
- Only two explicitly approved internal call-site updates:
  1. `qml/settings/AppearanceTab.qml:726–757`: replaced direct `customizeContextMenuDialogLoader` / `customizePlacesLoader` ID references with `window.openCustomizeContextMenu()` / `window.openCustomizeSidebar()`.
  2. `tests/check-sidebar-highlight.py:119,126` (gitignored local test): updated to read `sidebar.entries[lastIdx]` while preserving identical assertion semantics.

---

## 10. Remaining Technical Debt

- **Unrefactored QML files still account for most remaining `qmllint` errors (`1,780 E`):** Top remaining contributors are `FileGridCard.qml` (`136E`, needs `pragma ComponentBehavior: Bound` + typed `appTheme`), `AppearanceTab.qml` (`122E`), `PCView.qml` (`100E`), `ShareTab.qml` (`97E`), and `SettingsView.qml` (`86E`). Adding `pragma ComponentBehavior: Bound` and explicit `appTheme` bindings to those files in a follow-up pass would cut `qmllint` errors below `500`.
- **Legacy `tests/*.py` UI harness scripts** still hardcode `import app.loaf`, `target/debug/loaf`, and pre-C++-port `FilePane` JS properties (`p.selection[...]`, `p.groupedRows`); updating those scripts to the C++ port's `Loaf.Core` / `build/debug/loaf` / `isSelected()` / `grouped_rows_model` API would restore full automated QtTest UI coverage in CI.
- **`main.qml` (`2,824 L`):** Context-menu item builders (`openItemMenu` / `openEmptyMenu`, ~800 L) remain in `main.qml` because they capture numerous `window.*` action closures; moving them into `ContextMenuHost.qml` via signal callbacks is a straightforward future cleanup if desired.
- **`clazy` / `perf` / `heaptrack`:** Not installed in the current Nix shell; adding `clazy` to the dev flake would enable automated Qt-specific lint checks in CI.
