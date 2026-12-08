# AGENTS.md

Read before editing any file.

## 1. Project snapshot

- **Loaf-FM**: Qt C++ / QML / GLSL file manager. Toolchain: C++26 (`-freflection -fcontracts`), GCC 16+, Qt 6.12, CMake + Ninja (`CMakeLists.txt`, `CMakePresets.json`, `nix develop`).
- **Layout**: C++ backend in `cpp/src/` (`core/`, `fs/`, `desktop/`, `network/`, `graphics/`, `ui/`), M3Shapes plugin in `cpp/m3shapes/`, PCH in `cpp/pch/`, QML in `qml/`, GLSL shaders in `shaders/`, Qt Tests in `cpp/tests/` (28 targets in `loaf_tests`).
- **Build**: `cmake --preset debug && cmake --build --preset debug` (`dev` for fast no-test/no-cachegen builds; `production` for release with PCH + LTO; `nix build .#checks.x86_64-linux.unit-tests` for CI check).
- **Test**: `cmake --build --preset debug --target loaf_tests && ctest --preset debug --output-on-failure` (CTest sets `QT_QPA_PLATFORM=offscreen`).
- **Format & lint**: `cmake --build --preset debug --target format_check qml_format_check all_qmllint` (`.clang-format`, `.qmlformat.ini`, `.qmllint.ini`; auto-format QML with `find qml -name '*.qml' -print0 | xargs -0 qmlformat -i`).
- **Static analysis (GCC 16 `-fanalyzer` only)**: `LOAF_ENABLE_ANALYZER=ON` sets `LOAF_NO_PCH=ON` and `-fanalyzer -Wno-analyzer-malloc-leak`. Run: `cmake --preset analyzer && cmake --build --preset analyzer`.
- **Runtime sanitizers (debug ASan + UBSan)**: `LOAF_ENABLE_SANITIZERS=ON` adds `-fsanitize=address,undefined -fno-omit-frame-pointer`. Run: `cmake --preset asan -DLOAF_SHARED_CORE=OFF && cmake --build --preset asan --target loaf_tests && ASAN_OPTIONS=detect_leaks=1:print_summary=1 ctest --preset asan --output-on-failure`.

## 2. Prime directive: find the fix with minimal code

- Find the root cause first and state it in one sentence before editing.
- Make the smallest change that fixes it. Prefer deleting or simplifying code over adding code.
- No drive-by refactors, renames, formatting sweeps, new abstractions, helpers, or dependencies unless the fix cannot work without them.
- Touch only files related to the bug. If a fix requires changing more than one responsibility, stop and propose a plan first.
- Add a regression test in `cpp/tests/` for behavior bugs when practical.
- Do not claim a fix is done until it builds, tests pass, `-fanalyzer` is clean, and the ASan + UBSan run is clean.

## 3. Memory and ownership

- NEVER use `malloc`, `calloc`, `realloc`, `free`, `new`, `delete`, or any manual allocation/deallocation pair.
- NEVER use raw owning pointers, C-style arrays, or C string functions.
- Non-`QObject` types: use `std::unique_ptr` via `std::make_unique`. Use `std::shared_ptr` only for real shared ownership, and `std::weak_ptr` to break cycles.
- `QObject`-derived types: use Qt parent-child ownership. Do not also wrap a parented `QObject` in a smart pointer. Use `QPointer` for non-owning observation.
- Document ownership across the QML/C++ boundary (QML-parented vs C++-held, `QQmlEngine::setObjectOwnership`).
- Prefer RAII containers and views: `std::vector`, `QList`, `std::span`, `std::string_view`, `QStringView`.
- Raw pointers or references are allowed only as non-owning observer parameters.
- C libraries (FFmpeg, MuPDF, `libqrencode`, `libpng`, etc.) MUST be wrapped in one dedicated RAII wrapper using `std::unique_ptr` with a custom deleter. Cleanup calls (e.g. `av_frame_free`) may appear only inside that deleter, never elsewhere.

## 4. Single responsibility and lightweight design

Focused units with no multi-purpose classes.

- One class has one reason to change: models expose data, services do I/O, controllers glue. No god classes or god singletons.
- Inject dependencies through constructors. Do not reach into globals or other singletons.
- Soft limits: functions ~40 lines, C++ files ~300 lines, QML files ~150 lines. When exceeded, extract by responsibility and tell the user; do not exceed silently.
- Headers hold declarations only, with minimal function bodies and forward declarations where possible.
- Watch for feature envy and LSP violations. De-duplicate with templates or inheritance only when it makes code smaller.
- No business logic in QML; QML is presentation and bindings only.
- Keep startup cheap: load heavy components lazily (`Loader` / `LazyOverlayLoader` or on-demand creation), never eagerly.
- Folder navigation MUST NOT scan recursively. Directory listing and thumbnails are lazy, cancelled when items leave the viewport, and never run on the UI thread.
- No polling; use signals and watchers (`CFolderWatcher`, `CDeviceWatcher`).
- No new dependency without a one-line justification and a license check against `THIRD-PARTY-LICENSES.md` (source is MIT; compiled binaries are AGPL-3.0-or-later due to MuPDF + FFmpeg).
- Async work shares the single worker thread (`CWorkerThread`, JobExecutor-style), not `QThreadPool`. NEVER block the UI thread with D-Bus, file I/O, or subprocess calls from a QML-invoked slot (use `CWorkerThread` or `CAsyncProcess`).

## 5. Code style

- Prefixes: `C` for classes (`CMyClass`), `S` for structs, `I` for interfaces; members use `mVariable`.
- NEVER use underscore-prefixed names. Use explicit, non-abbreviated names for variables and properties.
- Comments explain non-obvious "why" only, never "what".
- Project includes are relative; Qt includes use lowercase headers (e.g. `#include "qstring.h"`).
- Single-line `if`/`else` without braces.
- NEVER write `using namespace std;`. Initialize every primitive.
- `Q_PROPERTY` always has `NOTIFY` (`CONSTANT` only if it truly never changes).
- Use `QML_ELEMENT` / `QML_SINGLETON` (or `QML_FOREIGN` + `QML_NAMED_ELEMENT` in `cpp/src/QmlTypes.hpp`), NEVER manual `qmlRegisterType`.
- Use `QAbstractListModel` or `QQmlListProperty` for runtime-mutable lists, not `QObject*` lists.
- QML member order: `id`, properties, signal handlers, child items.
- Use C++26 (or C++23/20/17) features only when they reduce code or cost, never for novelty.
- Follow `.clang-format` and `.qmlformat.ini`. Builds MUST be clean under GCC `-fanalyzer` with `-Wall -Wextra` (plus project warnings); a new warning is a failure.
- NEVER silence a warning with pragmas, casts, or suppression flags; fix the root cause (ownership, lifetime, null/initialization).
- If a warning looks like a false positive, report it to the user; do not distort code to appease it.
- Code MUST pass the test suite under ASan + UBSan with zero reports; any leak, use-after-free, or UB is a failure.
- Sanitizer builds are debug-only; NEVER enable them in the `production` build (which uses PCH and LTO optimizations).

## 6. Workflow and reporting

- Order: reproduce/locate -> state root cause -> minimal patch -> build with `analyzer` (`-fanalyzer`) -> run `debug` tests -> run `asan` tests.
- For memory bugs (growth, leaks, crashes), reproduce under the `asan` build FIRST so the report points at the root cause.
- Sanitizer support exists (`LOAF_ENABLE_SANITIZERS` / `asan` preset); if missing in a build file, add only a single option appending `-fsanitize=address,undefined -fno-omit-frame-pointer` without restructuring build files.
- Run QML/GUI tests with `QT_QPA_PLATFORM=offscreen` so they work headless.
- NEVER combine ASan with ThreadSanitizer in the same build. If a threading bug is suspected, report it and ask before adding a separate TSan build.
- NEVER commit or push unless asked.
- When unsure about the right fix or design, ask the user before acting.
- Final report format: **Root cause** / **Change** (files, lines touched) / **Verification** / **Anything left out and why**.

## 7. Never do

- NEVER use manual allocation or raw owning pointers.
- NEVER write god classes or put business logic in QML.
- NEVER eagerly load heavy components or block the UI thread.
- NEVER run recursive directory scans on folder click.
- NEVER perform unrequested refactors or add new dependencies.
- NEVER suppress compiler, analyzer, or sanitizer warnings instead of fixing them (a suppression file is allowed only for confirmed Qt, fontconfig, or driver-internal reports after user confirmation).
- NEVER declare a memory fix done without a clean ASan + UBSan run.
