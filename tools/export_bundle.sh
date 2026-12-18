#!/bin/sh
# Export tracked main history only; ignored runtime/build artifacts never enter.
set -eu
cd "$(dirname "$0")/.."
[ "$(git branch --show-current)" = main ] || { echo 'Expected main' >&2; exit 1; }
[ -z "$(git status --porcelain)" ] || { echo 'Commit/review working changes before exporting' >&2; exit 1; }
mkdir -p .local/export
bundle=.local/export/laboratory-phase6-ready.bundle
git bundle create "$bundle" main
git bundle verify "$bundle"
printf 'Verified tracked-history bundle: %s/%s\n' "$PWD" "$bundle"
