#!/usr/bin/env bash
# Runs Loaf's ASan + LSan + C++ UBSan suite (or pure-Rust Miri checks).
# Shared by both `nix develop .#asan` and `.github/workflows/sanitizers.yml`.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
MODE="full"
SKIP_SMOKE=0
MIRI_MODULES=()

usage() {
	cat <<'EOF'
Usage: scripts/run_sanitizers.sh [--mode full|cpp|miri] [--skip-smoke] [--miri-module <mod>...]

Modes:
  full  Nightly Rust ASan+LSan (-Zsanitizer=address -Zexternal-clangrt -Zbuild-std)
        + version-matched Clang C++ ASan+UBSan (-fsanitize=address,undefined)
  cpp   Stable Rust + Clang C++ ASan+UBSan+LSan (no nightly required)
  miri  Pure-Rust UB checks under `cargo miri test`
EOF
}

while [ $# -gt 0 ]; do
	case "$1" in
	--mode)
		MODE="${2:-}"
		shift 2
		;;
	--skip-smoke)
		SKIP_SMOKE=1
		shift
		;;
	--miri-module)
		MIRI_MODULES+=("${2:-}")
		shift 2
		;;
	-h | --help)
		usage
		exit 0
		;;
	*)
		echo "Unknown argument: $1" >&2
		usage >&2
		exit 2
		;;
	esac
done

cd "$ROOT"

TARGET_TRIPLE="${LOAF_SANITIZER_TARGET:-x86_64-unknown-linux-gnu}"
TARGET_ENV="${TARGET_TRIPLE//-/_}"

if [ "$MODE" = "miri" ]; then
	unset RUSTFLAGS RUSTDOCFLAGS CFLAGS CXXFLAGS
	unset "CC_${TARGET_ENV}" "CXX_${TARGET_ENV}" "CFLAGS_${TARGET_ENV}" "CXXFLAGS_${TARGET_ENV}"
	export MIRIFLAGS="${MIRIFLAGS:--Zmiri-disable-isolation}"

	if [ ${#MIRI_MODULES[@]} -eq 0 ]; then
		MIRI_MODULES=(
			"btrfs::tests::"
			"complete::tests::"
			"custom_icons::tests::"
			"diagnostics::tests::"
			"directory_tree::tests::"
			"markdown::tests::"
			"message::tests::"
			"metadata::tests::"
			"mtp::tests::"
			"nectarlink::tests::"
			"network::tests::"
			"portal::"
			"share_relay::tests::"
			"smb::tests::"
			"startup::tests::"
			"util::tests::"
			"xdg::tests::"
		)
	fi

	echo "=== rustc / miri versions ==="
	rustc -vV
	cargo miri --version

	echo "=== cargo miri test --no-run ==="
	export MIRI_SYSROOT
	MIRI_SYSROOT="$(cargo miri setup --print-sysroot)"
	MIRI_BIN="$(
		cargo miri test --bin loaf --no-run --message-format=json |
			python3 -c '
import json, sys
exe = ""
for line in sys.stdin:
    if not line.startswith("{"):
        continue
    msg = json.loads(line)
    if msg.get("reason") == "compiler-artifact" and msg.get("executable"):
        exe = msg["executable"]
print(exe)
'
	)"
	if [ -z "$MIRI_BIN" ] || [ ! -f "$MIRI_BIN" ]; then
		echo "error: failed to locate compiled Miri test artifact" >&2
		exit 1
	fi

	PKG_VER="$(sed -nE 's/^version = "([^"]+)"/\1/p' Cargo.toml | head -n 1)"
	export CARGO_MANIFEST_DIR="$ROOT"
	export CARGO_PKG_VERSION="${PKG_VER:-0.0.0}"
	export LOAF_CHANNEL="${LOAF_CHANNEL:-stable}"
	export LOAF_BUILD_COMMIT="${LOAF_BUILD_COMMIT:-miri}"

	JOBS="${LOAF_MIRI_JOBS:-$(nproc 2>/dev/null || echo 4)}"
	TMP_DIR="$(mktemp -d)"
	trap 'rm -rf "$TMP_DIR"' EXIT

	echo "=== Running ${#MIRI_MODULES[@]} Miri module slices with up to $JOBS parallel workers ==="
	PIDS=()
	SLICE_NAMES=()
	for mod in "${MIRI_MODULES[@]}"; do
		while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do
			wait -n || true
		done
		safe="${mod//:/_}"
		log="$TMP_DIR/${safe}.log"
		rc_file="$TMP_DIR/${safe}.rc"
		SLICE_NAMES+=("$mod|$safe")
		(
			set +e
			cargo-miri runner "$MIRI_BIN" "$mod" >"$log" 2>&1
			echo "$?" >"$rc_file"
		) &
		PIDS+=("$!")
	done
	for pid in "${PIDS[@]}"; do
		wait "$pid" || true
	done

	FAILED=0
	for entry in "${SLICE_NAMES[@]}"; do
		mod="${entry%%|*}"
		safe="${entry##*|}"
		rc="$(cat "$TMP_DIR/${safe}.rc")"
		echo "--- Miri [$mod] (exit=$rc) ---"
		if [ "$rc" -ne 0 ]; then
			cat "$TMP_DIR/${safe}.log"
			FAILED=1
		else
			grep -E "test result:" "$TMP_DIR/${safe}.log" || cat "$TMP_DIR/${safe}.log"
		fi
	done
	exit "$FAILED"
fi

CC_BIN="${CC:-clang}"
CXX_BIN="${CXX:-clang++}"

if ! command -v "$CC_BIN" >/dev/null 2>&1 || ! command -v "$CXX_BIN" >/dev/null 2>&1; then
	echo "error: Clang compiler not found (CC=$CC_BIN, CXX=$CXX_BIN)" >&2
	exit 1
fi

if [ -z "${ASAN_SYMBOLIZER_PATH:-}" ]; then
	if command -v llvm-symbolizer >/dev/null 2>&1; then
		export ASAN_SYMBOLIZER_PATH
		ASAN_SYMBOLIZER_PATH="$(command -v llvm-symbolizer)"
	fi
fi

echo "=== Toolchain versions ==="
rustc -vV
"$CXX_BIN" --version

if [ "$MODE" = "full" ]; then
	RUSTC_LLVM_MAJOR="$(rustc -vV | awk '/LLVM version:/ {split($3, a, "."); print a[1]}')"
	CLANG_MAJOR="$("$CXX_BIN" --version | sed -nE 's/.*clang version ([0-9]+)\..*/\1/p' | head -n 1)"
	if [ -z "$RUSTC_LLVM_MAJOR" ] || [ -z "$CLANG_MAJOR" ]; then
		echo "error: failed to detect LLVM major versions (rustc='$RUSTC_LLVM_MAJOR', clang='$CLANG_MAJOR')" >&2
		exit 1
	fi
	if [ "$RUSTC_LLVM_MAJOR" != "$CLANG_MAJOR" ]; then
		echo "error: LLVM major mismatch: rustc uses LLVM $RUSTC_LLVM_MAJOR, $CXX_BIN is Clang $CLANG_MAJOR" >&2
		echo "Both must share the same LLVM major when linking with -Zexternal-clangrt." >&2
		exit 1
	fi
	echo "Verified LLVM major alignment: LLVM $RUSTC_LLVM_MAJOR"
fi

# Instrument only the target crate (C++ + Rust), never host build.rs or proc-macros.
SAN_CFLAGS="-fsanitize=address,undefined -fno-sanitize=vptr,function -fno-omit-frame-pointer -g"
export "CC_${TARGET_ENV}=${CC_BIN}"
export "CXX_${TARGET_ENV}=${CXX_BIN}"
export "CFLAGS_${TARGET_ENV}=${SAN_CFLAGS}"
export "CXXFLAGS_${TARGET_ENV}=${SAN_CFLAGS}"
unset CFLAGS CXXFLAGS

case "$MODE" in
full)
	export RUSTFLAGS="-Zsanitizer=address -Zexternal-clangrt -Cforce-frame-pointers=yes -Clto=no -Clinker=${CXX_BIN} -Clink-arg=-fsanitize=address,undefined -Clink-arg=-fno-sanitize=vptr,function -Clink-arg=-fuse-ld=lld"
	CARGO_EXTRA=(-Zbuild-std)
	;;
cpp)
	export RUSTFLAGS="-Cdebug-assertions=y -Coverflow-checks=y -Cforce-frame-pointers=yes -Clto=no -Clinker=${CXX_BIN} -Clink-arg=-fsanitize=address,undefined -Clink-arg=-fno-sanitize=vptr,function -Clink-arg=-fuse-ld=lld"
	CARGO_EXTRA=()
	;;
*)
	echo "error: unsupported mode '$MODE'" >&2
	usage >&2
	exit 2
	;;
esac
export RUSTDOCFLAGS="$RUSTFLAGS"

# Headless Qt 6 + GLib + sanitizer runtime settings.
export QT_QPA_PLATFORM=offscreen
export QT_QUICK_BACKEND=software
export QT_QUICK_CONTROLS_STYLE=Basic
export QT_FORCE_STDERR_LOGGING=1
export QV4_FORCE_INTERPRETER=1
export QML_DISABLE_DISK_CACHE=1
export QT_ENABLE_REGEXP_JIT=0
export G_SLICE=always-malloc
export G_DEBUG=gc-friendly
export GST_REGISTRY_FORK=no

DETECT_LEAKS="${LOAF_ASAN_DETECT_LEAKS:-1}"
export ASAN_OPTIONS="detect_leaks=${DETECT_LEAKS}:fast_unwind_on_malloc=0:detect_container_overflow=0:detect_stack_use_after_return=1:halt_on_error=1:print_summary=1:quarantine_size_mb=64:allocator_release_to_os_interval_ms=5000"
export LSAN_OPTIONS="suppressions=${ROOT}/scripts/lsan.supp:print_suppressions=1:fast_unwind_on_malloc=0"
export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1"

echo "=== cargo test ($MODE) ==="
cargo test "${CARGO_EXTRA[@]}" --target "$TARGET_TRIPLE" --bins --tests

echo "=== cargo build ($MODE) ==="
cargo build "${CARGO_EXTRA[@]}" --target "$TARGET_TRIPLE"

if [ "$SKIP_SMOKE" -eq 0 ]; then
	echo "=== clean-exit QML startup/shutdown smoke ($MODE) ==="
	BIN="${ROOT}/target/${TARGET_TRIPLE}/debug/loaf"
	dbus-run-session -- timeout 120s python3 "${ROOT}/scripts/smoke_ready.py" \
		--clean-exit --timeout 60 "$BIN" /tmp
fi
