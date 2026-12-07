# Loaf Rust → C++26 / Qt 6.12 Port Reference

## 1. Overview

- **Migration:** Rust + `cxx-qt` + `Qt5Compat` (`0.5.1`, commit `2afbca6`) → native C++26 + Qt 6.12 Quick/QML + GLSL (`0.6.0`).
- **Compiler & Language:** GCC 16.2.0 (`-std=c++26 -freflection -fcontracts`, `-lstdc++exp`), enforced via `CMakeLists.txt`.
  - Static reflection (`<meta>`, `template for`, `std::meta::nonstatic_data_members_of`) isolated from `moc` headers (`cpp/src/core/reflection_util.hpp`, serialization, wire keys).
  - Contracts (`contract_assert`) set to `enforce` in dev/debug/ASan/CI and `ignore` in production; restricted to internal invariants outside `moc` headers and `std::visit` lambdas.
- **Framework & Shaders:** Qt 6.12.0 (`Core`, `Gui`, `Qml`, `Quick`, `QuickControls2`, `DBus`, `Network`, `ShaderTools`, `LinguistTools`, `Test`; `qt6.qtimageformats` in Nix `qtEnv` for WebP/TIFF/TGA). GLSL `#version 440` shaders baked via `qt_add_shaders` (`GLSL 100 es,120,150`; HLSL/MSL dropped).
- **Build System:** CMake 4.5.0 + Ninja + `mold` (`CMakeLists.txt`, `CMakePresets.json`, `nix/default.nix`).
  - **CMake-only (Meson dropped):** Meson's `import('cmake').subproject()` could not evaluate Qt 6.12 `qt_add_qml_module` / `qt_add_shaders` generator expressions and dropped internal `OBJECT` resource/plugin init targets.
  - **PCH & Caching:** Production (`LOAF_PRODUCTION=ON`) enables LTO and 4 dedicated PCH sets (`common`, `qml`, `qtplugin`, `m3shapes` in `cmake/pch.cmake` / `cpp/pch/`). Dev/Debug presets default to `LOAF_NO_PCH=ON` with `ccache`/`sccache` (`debug-pch` opt-in), `LOAF_SHARED_CORE=ON` with `LINK_DEPENDS_NO_SHARED`, and optional `LOAF_QML_CACHEGEN=OFF` (`dev` preset).
  - **QA & Static Analysis:** `clang-format`, `qmlformat`, `qmllint`, ASan+UBSan+LSan (`asan` preset), GCC `-fanalyzer -Werror` (`analyzer` preset), and 28 Qt Test suites (`ctest`).
- **Dependencies & Licensing:** Dropped Rust, Cargo, `cxx-qt`, `Qt5Compat`, and `qrcode` crate; dynamically links `libqrencode` (LGPL-2.1+), FFmpeg `libav*` (system NixOS build: GPL-3.0+), MuPDF (AGPL-3.0+), and `libpng`. Original source remains MIT; compiled binaries linking MuPDF + system FFmpeg are distributed under `AGPL-3.0-or-later` (reflected in `README.md`, `THIRD-PARTY-LICENSES.md`, `nix/default.nix`, `AboutTab.qml`, and AGPL §13 `Link`/`X-Loaf-License` HTTP headers in `CShareService`).

---

## 2. Architecture Changes

| Area | Rust `0.5.1` (`2afbca6`) | C++26 `0.6.0` | Why |
|---|---|---|---|
| **Backend core & services** | 44 Rust + C++ files (`src/*.rs`, `cpp/native.cpp`, `cpp/thumbnails.cpp`) bridged via `cxx-qt` | `loaf_core_lib` (`cpp/src/{core,fs,desktop,network,graphics,ui}/`, 191 files: 93 `.cpp`, 98 `.hpp`) decoupled from QML AOT targets | Removes FFI serialization/marshaling overhead, reduces baseline anon heap (-44%) and startup threads, and avoids compiling QML AOT `.cpp` files for unit tests. |
| **QML modules** | Flat `URI Loaf` (`63` files; `main.qml` 5,625 L, `FilePane.qml` 3,233 L) | Acyclic Qt 6 sub-modules (`119` files): `Loaf.Core` → `Loaf.Theme` → `Loaf.Shaders` → `Loaf.Components` → `{Loaf.FilePane, Loaf.Dialogs, Loaf.Settings}` → `Loaf.App` → `Loaf`, plus `M3Shapes` plugin | Breaks up monoliths (`-61.1%` LOC across 7 largest files), enables `pragma ComponentBehavior: Bound` and `qmlcachegen` parallelism, prevents leaf→feature coupling. |
| **UI state & business logic** | JS state, `JSON.parse`, and `Repeater` arrays inside `main.qml`, `FilePane.qml`, `Theme.qml`, `Sidebar.qml`, `PickerWindow.qml`, `PropertiesDialog.qml` | Typed C++ controllers & models (`CAppPreferences`, `CSidebarPreferences`, `CSidebarModel`, `CViewPrefsController`, `CContextMenuController`, `CSessionController`, `CListColumnsController`, `CPcDashboardController`, `CPickerController`, `CPropertiesController`, `CBatchRenameModel`, `CGroupedRowsModel`, `CLoafFormat`, `CKeymapRegistry`, `CThemePalette`, `CQuickLookFormatter`) | Eliminates 100k-dir `JSON.parse` OOM traps, per-frame grouped-row rebuild storms, and JS duplication; unlocks C++ unit testing. |
| **Async execution** | `tokio` runtime + `QThreadPool` + synchronous subprocesses (`gdbus`, `lsblk`, `gsettings`) | Single shared `CWorkerThread` (`std::jthread`, interactive priority lane ahead of bulk, cooperative `std::stop_token` yielding) + non-blocking `CAsyncProcess` + `CGuiDispatcher` | Eliminates `QThreadPool` contention, cross-thread `QPointer` UAFs, and persistent `gdbus`/`lsblk`/`gsettings` subprocess churn. |
| **Graphics & shaders** | `Qt5Compat` `OpacityMask`, QML `Canvas`, Rust `qrcode` | 3 GLSL shaders (`wavy_usage_bar.frag`, `rounded_image.frag`, `circular_progress.frag`) + custom `QSGGeometryNode` items (`CQrCodeItem` via `libqrencode`, `CSelectionOverlayItem`) + `M3Shapes` plugin | Drops `Qt5Compat` and software `Canvas`; uses hardware QRhi scene graph with software-renderer fallback. |
| **Theming & wallpaper colors** | 8 external palette generators + 5 wallpaper daemons + `kdeglobals` + image extraction | Single-source `$XDG_CONFIG_HOME/loaf/colors.json` with filename-filtered `inotify` hot-reload (`CThemeEngine`, `CFolderWatcher`) | Simplifies desktop integration by user directive and removes external daemon coupling and `config.json`/`visits.json` watcher feedback loops. |
| **Retired subsystems** | Self-Update (`selfupdate.rs`), Games/Bookshelf (`games.rs`), KDE Connect (`kdeconnect.rs`), rclone (`rclone.rs`) | Removed from C++, QML, tests, and docs (`0d79591`) | Avoids carrying unmaintained/stubbed subsystems; SMB (`CNetworkService`, `CSmbDiscovery`, `secret-tool`) and MTP (`CMtpService` via `kmtpd` D-Bus) retained. |
| **Tests** | 167 Rust `#[test]` functions across 29 files | 28 Qt Test executables in `cpp/tests/` (`ctest`, ASan/UBSan/LSan in CI) | Native Qt/C++ test coverage including model, thread, thumbnail renderer, portal, undo, and controller regression suites. |

---

## 3. Technical Decisions

- **In-process FFmpeg video & cover-art thumbnails (`CFfmpegThumbnailRenderer`):**
  - Replaced per-file `ffmpegthumbnailer` spawns with dynamically linked `libavformat`/`libavcodec`/`libavutil`/`libswscale` behind `IThumbnailRenderer` (RAII wrappers, `probesize = 2 MiB`, `analyzeduration = 2 s`, `thread_count = 1`, `AVIOInterruptCB` timeout/cancel, display-matrix rotation, SAR correction, black-frame skip, `AV_DISPOSITION_ATTACHED_PIC` for audio/MP4 covers, `SwsContext` reuse).
  - Rejected `QtMultimedia` (0/15 headless offscreen failures, heavy plugin stack).
  - Chosen in-process (over recycled helper `loaf_thumb_worker`) for maximum throughput (`90.1` vs `51.5 fps` at pool=2) and simpler packaging, paired with `mallopt` `128 KiB` mmap threshold to return transient decoder allocations to the OS.
- **In-process MuPDF PDF thumbnails (`CMupdfThumbnailRenderer`):**
  - Replaced per-file `evince-thumbnailer` spawns with dynamically linked MuPDF (`1.28.5`, per-thread `32 MiB` store cap, immortal lock array for TLS teardown safety, `#include <stdckdint.h>` before `<mupdf/fitz.h>` for GCC 16 C++26 compatibility).
  - Chosen over `QPdfDocument` (PDFium, LGPL-3) because MuPDF delivers `2.6×` throughput (`167.9` vs `64.3 fps`), `10.1×` lower scanned-PDF p95 (`11.0` vs `111.3 ms`, no global PDFium lock), and an `8×` smaller Nix closure (`52 MiB` vs `422 MiB` `qt6.qtwebengine`).
  - Trade-off accepted: compiled binaries become `AGPL-3.0-or-later` (compatible with MIT source, Apache-2.0 `M3Shapes`, LGPL-3 Qt 6, LGPL-2.1+ `libqrencode`, and GPL-3.0+ system FFmpeg; zero GPL-2-only deps).
  - Freedesktop `.thumbnailer` runner (`CExternalThumbnailerRunner` via `CAsyncProcess`) kept strictly as fallback for unknown MIME types.
- **Thumbnail decode, caching & cancellation (`CThumbnailProvider`):**
  - Streaming row-by-row `libpng` downscaler (`CThumbnailPngCodec`) for >4 MP non-interlaced PNGs eliminates `QPngHandler` `48–96 MB` full-RGBA decode spikes and fixes silent 24 MP PNG failures under the 64 MB `QImageReader` limit.
  - Fast direct `libpng` disk-cache reader skips `zTXt` chunks and verifies `Thumb::MTime` before pixel decoding; foreign text metadata stripped on cache write.
  - Deferred `QMimeDatabase` lookup until after `QImageReader` (eliminates `182,528` wasted `QString` allocations); directory-scoped cancellation (`cancelDirectory`) on navigation; bounded 16 MiB in-memory LRU (cleared via `release_heap()`); async disk-cache eviction; QML `Image.cache: false` on disk-backed `image://thumb/` delegates + `QPixmapCache` capped at `4 MiB`.
- **glibc allocator & memory reclamation:**
  - Startup `mallopt(M_ARENA_MAX, 2)`, `mallopt(M_MMAP_THRESHOLD, 128 KiB)`, and `mallopt(M_TRIM_THRESHOLD, 128 KiB)` in `cpp/src/main.cpp` prevent dynamic `M_MMAP_THRESHOLD` ratcheting (up to 32 MiB) and 8-arena freed-heap retention (`115–149 MB`).
  - Throttled `malloc_trim(0)` on idle queue drain (2 s cooldown) and after leaving large directories.
- **Shallow directory/selection sizing:**
  - Automatic recursive `CSizeLane` walks on navigation, single-click, and tab switch were removed (replaced with O(N) immediate-file totals from `CDirectoryScanner`). Recursive sizing (`measureDetailed`, bounded to depth 64, `lstat` skips symlinks) runs only when explicitly opening Properties.
- **Lazy loading & component lifetime:**
  - Unload-on-hide `Loader`s via shared `LazyOverlayLoader` (1.5 s unload timer for dialogs/modals; 30–60 s unload for `PCView` and `SettingsView`; 80 ms unload for split pane `pane1`).
  - Removed `SettingsView` `warmTimer` (which eagerly loaded all 11 tabs, retaining `+3,988 QObjects` / `+56 MiB`); Properties tabs and `IconPickerDialog` lazy-loaded; `OperationsPanel` lazy-loaded; `groupedListView.cacheBuffer` bounded to `pane.cellH` (`0` in `lowPower`); `UsageBar` / spinner animations gated on `visible && !theme.lowPower`.
  - Atomic `CFilePaneModel::apply_view_prefs()` guarded by `mNavigating` prevents stale-folder sort diffs and grouped-row rebuild storms on navigation.
  - Explicit watcher/teardown ordering: `CFolderWatcher` deletes `QSocketNotifier` before closing `inotify` fd; `CDeviceWatcher` replaces 15 s `lsblk` polling; `CWorkerThread` drains cleanly on shutdown; `CSettingsStore::recordVisit()` runs asynchronously.
  - Metadata extraction (`exiftool`) bounded to 2,000 entries and cancellable in 64-file chunks via `CAsyncProcess`.

---

## 4. Benchmarks (Before vs. After)

All numbers below come directly from recorded measurements in `docs/review/`, `docs/perf-benchmark.md`, `docs/navigation-cpu-diagnosis.md`, and `docs/cleanup/03-results.md`. Missing counterparts are marked `not measured`.

| Category | Metric | Before | After | Method | Environment |
|---|---|---|---|---|---|
| **Memory** | Startup RSS (headless) | Rust `0.5.1`: `131.24 MB` (`46.64` anon, `84.60` file) | C++26 `0.6.0`: `106.32 MB` (`32.09` anon, `74.24` file; `-19%`) | `workload_driver.py` + `sampler.py` (`/proc/<pid>/status`), isolated `HOME` | Linux x86_64, 4C/16 GiB, GCC 16.2.0, Qt 6.12.0, `QT_QPA_PLATFORM=offscreen` |
| **Memory** | Startup RSS (live Wayland / GPU) | Rust `0.5.1`: not measured | C++26 `0.6.0`: `190.2 MB` (initial desktop load) | 20 Hz `/proc/<pid>/status` (`VmRSS`) | NixOS, Hyprland Wayland, Mesa OpenGL 4.6 (Intel HD 620), prod LTO |
| **Memory** | Startup threads / open FDs | Rust `0.5.1`: `11` threads / `22` FDs | C++26 `0.6.0`: `5` threads (`4` idle) / `15` FDs (`13` idle) | `/proc/<pid>/status` & `/proc/<pid>/fd` after 2 s startup + 30 s idle | Linux x86_64, 4C/16 GiB, prod LTO, `offscreen` |
| **Memory** | Stripped binary size | Rust `0.5.1`: `14.0 MiB` | C++26 `0.6.0`: `13.0 MiB` (`19 MiB` unstripped) | File size on `.loaf-wrapped` vs stripped `build/production/loaf` | Linux x86_64, GCC 16.2.0, LTO |
| **Memory** | 1-cycle media browsing settled RSS (headless) | Rust `0.5.1`: `232.85 MB` (`+101.61 MB`) / C++26 pre-fix: `220.28–236.78 MB` | C++26 (`mallopt` 128K + trim + `Image.cache: false`): `145.01 MB` (`anon_mmap_arenas` `111.28 → 8.94 MB`) | `workload_driver.py` 1-cycle synthetic media dataset (`20_mallopt_mmap128k_1cycle`) | Linux x86_64, glibc 2.44-57, `build-profile/loaf`, `offscreen` |
| **Memory** | 4-cycle media soak peak / settled RSS (headless) | Rust `0.5.1`: not measured (C++26 pre-fix: `327.36` peak / `271.83 MB` settled) | C++26 (`mallopt` + trim + `Image.cache: false`): `215.29` peak / `147.07 MB` settled (`+0.69 MB/cycle`, `25.11 MB` live heap, 0 Loaf leaks) | `run_phase2_ablations.py` (`18_soak_4cycles` vs `21_mallopt_mmap128k_4cycles`), `mallinfo2()`, `heaptrack` | Linux x86_64, glibc 2.44-57, `build-profile/loaf`, `offscreen` |
| **Memory** | 12-step navigation matrix peak RSS (Wayland) | Rust `0.5.1`: not measured (C++26 pre-nav-fix: `373.9 MB`) | C++26 post-nav-fix: `197.2 MB` (`190–206 MB` flat across matrix) | 20 Hz `/proc/<pid>/status` across 12 folder/view transitions | NixOS, Hyprland Wayland, Mesa OpenGL 4.6, prod LTO |
| **CPU** | 1-cycle media browsing main-process CPU (headless) | Rust `0.5.1`: `18.07 s` (peak `86.0%`) | C++26 pre-fix (`0d79591`): `24.10 s` (peak `148.0%`); post-fix 1-cycle total: not measured | `workload_driver.py` + `/proc/<pid>/stat` | Linux x86_64, 4C/16 GiB, `offscreen` |
| **CPU** | Idle CPU (file view, 45 s) | Rust `0.5.1`: `0.0%` | C++26 `0.6.0`: `0.0%` (`0` repaints, `0.38` wakeups/s) | `run_phase3_cpu.py`, `QSG_RENDER_TIMING=1`, `strace` | Linux x86_64, 4C/16 GiB, `offscreen` |
| **CPU** | Video thumbnails (118 files, pool=2) | `ffmpegthumbnailer` spawn: `8.5 fps`, `p50 = 229.6 ms`, `101.7 ms` CPU/item | In-process FFmpeg (`libav*`): `90.1 fps` (`10.6×`), `p50 = 12.8 ms`, `18.5 ms` CPU/item | `thumb_bench` (`size=256`, mixed H.264/HEVC/VP9/AV1/HDR/covers) | Linux x86_64, GCC 16.2.0, FFmpeg 9.0.2 |
| **CPU** | PDF thumbnails (90 files, pool=2) | `evince-thumbnailer` spawn: `6.4 fps`, `p50 = 326.6 ms`, `p95 = 352.4 ms`, `130.3 ms` CPU/item | In-process MuPDF: `167.9 fps` (`26.2×`), `p50 = 9.1 ms`, `p95 = 11.0 ms`, `9.9 ms` CPU/item | `thumb_bench` (`size=256`, text + 300-DPI scans + encrypted/corrupt) | Linux x86_64, GCC 16.2.0, MuPDF 1.28.5 |
| **CPU** | Folder transition CPU (`Downloads 197 → Documents 70`, sort change) | Rust `0.5.1`: not measured (C++26 pre-nav-fix: `6,430 ms`, peak `315.6%`) | C++26 post-nav-fix: `110 ms`, peak `79.2%` (`-98.3%`) | 20 Hz `/proc/<pid>/task/*/stat` on 12-step Wayland matrix | NixOS, Hyprland Wayland, Mesa OpenGL 4.6, prod LTO |
| **Load time** | Cold start to first frame (headless) | Rust `0.5.1`: not measured | C++26 `0.6.0`: `486.3–506.1 ms` (`main.qml` `+384 ms`, `frameSwapped` `+88 ms`) | `soak_and_bench_harness` (5-run avg, isolated empty `HOME`) | Linux x86_64, 4C/16 GiB, prod LTO, `offscreen` |
| **Load time** | Cold start to rendered 12k folder (Wayland) | Rust `0.3.0`: `1,147 ms` (NixOS/Hyprland i5-8265U); Rust `0.2.0`: `364 ms` (Arch/Niri i3-1115G4); Rust 8-CGU: `355.4 ms` (Arch/Hyprland R7-5700X) | C++26 `0.6.0`: not measured | `docs/bench/bench-open.sh` on 12,020-file fixture | Various Wayland hosts (see `docs/perf-benchmark.md`) |
| **Load time** | Directory open: 1k / 10k / 100k files (headless) | Rust `0.5.1`: not measured | C++26 `0.6.0`: pure scan `3.57` / `37.72` / `366.73 ms`; full UI settle `109.64` / `153.63` / `719.51 ms` | `soak_and_bench_harness`, tmpfs `/tmp` datasets | Linux x86_64, 4C/16 GiB, prod LTO, `offscreen` |
| **Load time** | Folder transition wall time (`Downloads 197 → Documents 70`, Wayland) | Rust `0.5.1`: not measured (C++26 pre-nav-fix: `2,561 ms`) | C++26 post-nav-fix: `41 ms` (`-98.4%`; `Music`: `763 → 13 ms`; QSG p95 `sync` `1 ms`, `render` `2 ms`) | Automated 12-step Wayland matrix + `QSG_RENDER_TIMING=1` | NixOS, Hyprland Wayland, Mesa OpenGL 4.6, prod LTO |
| **Load time** | Core `-O2` micro-ops (C++26 cleanup) | Pre-cleanup C++26: 100k grouped sort `1,829.3 ms`; `scan_100k` `606.95 ms`; 200-frame `groups_json` `3,195.3 ms` | Post-cleanup C++26: 100k grouped sort `91.8 ms` (`19.9×`); `scan_100k` `436.19 ms`; `listGroupSpans` `2.95 ms` (`1,083×`); 128 MiB copy `43.62 ms` (`2,934.6 MB/s`) | Standalone `-O2` micro-benchmarks & `soak_and_bench_harness` | Linux x86_64, 4C/16 GiB, GCC 16.2.0 |
| **Build time** | Clean Release / Production build | Rust (`cargo build --release`, thin LTO): `225.6 s` (1 CGU) / `183.9–190.9 s` (8 CGUs) on 16T Arch host; 4C NixOS host: not measured | C++26 `production` (LTO, PCH ON, `CCACHE_DISABLE=1`, `-j 4`): `366.21 s` (62 QML) / `640.18 s` (119 QML, 93 C++ TUs; `loaf_core_lib` `246.59 s` PCH vs `248.47 s` no-PCH) | Clean `/tmp` build dirs, `CCACHE_DISABLE=1` | Rust: Arch, R7-5700X (16T, 32 GiB); C++26: Linux x86_64, 4C/16 GiB, GCC 16.2.0, Qt 6.12.0, Ninja, `mold` |
| **Build time** | Clean Debug build (`ALL` + tests) | Rust: not measured | C++26 `debug-pch` (`CCACHE_DISABLE=1`, `-j 4`): `652.04 s` (62 QML, 23 tests) / `932.28 s` (119 QML, 28 tests); `loaf_core_lib` 93 TUs: `330.81 s` PCH vs `518.62 s` no-PCH (`-36.2%`) | Clean `/tmp` build dirs, `CCACHE_DISABLE=1` | Linux x86_64, 4C/16 GiB, GCC 16.2.0, Qt 6.12.0, Ninja, `mold` |
| **Build time** | Clean ASan+UBSan+LSan build (w/ tests) | Rust: not measured | C++26 pre-target-split: `1,635.41 s` (356 steps); post-`loaf_core_lib`-split: not measured | Fresh `CCACHE_DIR`, `-j 4` | Linux x86_64, 4C/16 GiB, GCC 16.2.0 |
| **Build time** | Incremental Debug rebuilds (`touch` → build) | Rust: not measured | C++26 pre-split: `loaf_core.cpp` `31.48 s` (24 bins), `Toast.qml` `12.98 s`, `rounded_image.frag` `4.11 s`, `qr_code_item.hpp` `16.23 s`, `loaf_pch.hpp` `396.30 s`; post-Dec-7 (`dev` preset w/ `ccache` + `SHARED` core): not measured | `touch` + `cmake --build` | Linux x86_64, 4C/16 GiB, GCC 16.2.0, Ninja, `mold` |

---

## 5. Known Issues & Remaining Work

- **Legacy `tests/check-*.py` UI scripts:** Several pre-port scripts still reference `import app.loaf`, `target/debug/loaf`, and removed JS properties (`p.selection[...]`, `p.groupedRows`), and none are wired into CTest/CI.
- **`main.qml` context-menu builders (~800 L):** `openItemMenu` / `openEmptyMenu` remain in `main.qml` (`2,824 L` total) due to `window.*` action closures; moving them into `ContextMenuHost.qml` via signal callbacks is pending.
- **Unmeasured post-fix benchmarks:** Post-fix end-to-end 1-cycle media CPU (after `CSizeLane` + FFmpeg/MuPDF changes), C++26 cold-start on `docs/bench/bench-open.sh`, live Wayland GPU/VRAM texture retention, and post-Dec-7 `dev` incremental / ASan clean build times have not been re-measured.
- **Grouped-grid initial delegate creation & single-worker thumbnail throughput:**
  - `Repeater` inside grouped grid rows still allocates visible `FileGridCard` delegates on folder entry (~60–100 ms GUI CPU on 197-item `Downloads`); fixed-slot pooled cards remain a future optimization.
  - Migrating to a single `CWorkerThread` traded ~2× sequential throughput on cold 500-thumbnail bursts (`1,435 → 2,908 ms`) for zero thread contention and faster interactive scans (`scan_10k_under_500_thumbs`: `44.38 → 36.63 ms`).
- **Unverified live hardware/network targets:** Physical UDisks2 LUKS unlock, physical MTP phone (`kmtpd5`), live SMB server, and live `cloudflared` tunnel have only been validated statically and via unit tests.
- **Tooling gaps in Nix dev shell:** `clazy`, `perf`, and `heaptrack` are not packaged in `nix/shell.nix`; Clang 21 `clang-tidy` skips GCC 16 `-freflection` (`template for`) and `contract_assert` islands (covered by GCC `-fanalyzer -Werror` instead).
