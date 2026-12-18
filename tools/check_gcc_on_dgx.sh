#!/bin/sh
# Compiles the C files that changed since a commit with the DGX's gcc and the flags of the Makefile (-O2 -Wall -Wextra -Wpedantic -Werror), without touching /data/lab or the DGX's repository: the tree is
# copied to a scratch directory under /data/lab/tmp/mac_cycle_ref (the scratch place of the Mac cycles), compiled object by object to /dev/null, and removed. The Mac has clang only, which accepts what gcc 13 reads as a misleading indentation (Phase UI-1b).
#   tools/check_gcc_on_dgx.sh [BASE_COMMIT]      default: HEAD (the files that differ from it, staged, unstaged or untracked)
set -eu
base=${1:-HEAD}
cd "$(dirname "$0")/.."
files=$( { git diff --name-only "$base" -- '*.c'; git ls-files --others --exclude-standard -- '*.c'; } | sort -u | grep -v '^tmp/' | grep -v '^src/platform/' | while read -r f; do [ -f "$f" ] && echo "$f"; done || true)
[ -n "$files" ] || { echo "no C file changed since $base"; exit 0; }
scratch=/data/lab/tmp/mac_cycle_ref/gcc-check-$$
ssh dgx "mkdir -p $scratch" 
rsync -a --delete --exclude '.git' --exclude 'build*' --exclude 'tmp' --exclude '.local' --exclude 'third_party' ./ "dgx:$scratch/" >/dev/null
list=$(echo "$files" | tr '\n' ' ')
out=$(ssh dgx "cd $scratch && for f in $list; do case \$f in tests/*) extra=-Itests;; *) extra=;; esac; gcc -std=c17 -O2 -Wall -Wextra -Wpedantic -Werror -Iinclude -Isrc/core \$extra -D_POSIX_C_SOURCE=200809L -pthread -c \$f -o /dev/null 2>&1 || echo \"gcc FAILED: \$f\"; done" || true)
ssh dgx "rm -rf $scratch"
echo "$out"
echo "gcc 13 -Werror on the DGX: $(echo "$files" | wc -l | tr -d ' ') file(s) checked, $(echo "$out" | grep -c 'gcc FAILED' || true) failed"
[ "$(echo "$out" | grep -c 'gcc FAILED' || true)" = 0 ]
