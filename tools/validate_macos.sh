#!/bin/sh
# Full current native macOS regression. Never simulates an Apple SDK.
set -eu
if [ "$(uname -s)" != Darwin ] || [ "$(uname -m)" != arm64 ]; then
    echo 'Native Darwin/arm64 required; macOS validation NOT PERFORMED.' >&2
    exit 2
fi
cd "$(dirname "$0")/.."
xcode-select -p >/dev/null
xcrun --find clang >/dev/null
command -v python3 >/dev/null || { echo 'Python 3 is needed for development tests/bundle helper (not the native core).'; exit 1; }
export TMPDIR="$PWD/tmp" LAB_STATE_DIR="$PWD/.local" LAB_RESOURCE_DIR="$PWD"
mkdir -p "$TMPDIR" "$LAB_STATE_DIR" build
make clean
export ASAN_OPTIONS="${ASAN_OPTIONS:-detect_stack_use_after_return=1}"
export UBSAN_OPTIONS="${UBSAN_OPTIONS:-halt_on_error=1}"
# One current matrix: all C suites, public workflows, eight native families,
# release Dark/Light/System and debug/sanitized Dark, then platform checks.
python3 tools/validate.py release debug sanitize
make app
build/release/labctl system-info
printf '%s\n' 'Automated native checks finished. Complete docs/MACOS_VALIDATION_PLAN.md manual Retina/input/Metal appearance checks before declaring the port validated.'
