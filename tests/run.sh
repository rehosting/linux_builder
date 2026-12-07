#!/usr/bin/env bash
# Host-side unit tests for the igloobase settings/random logic.
#
#   ./tests/run.sh
#
# No nix, no cross toolchain, no kernel, no guest -- plain host gcc in a couple
# of seconds. The sources under test are extracted from the committed patch
# series, so what this validates is the patch, not a scratch tree.
#
# What it cannot check is that the code compiles as kernel code for a real
# target; that is what the nix kernel builds are for. What the kernel builds
# cannot check is the behaviour below -- above all how -ENODEV is memoised
# (only after a few retries), which a booted guest would not reveal: retrying
# forever looks fine but costs a hypercall per random read, and caching at once
# would quietly ignore a late host.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
WORK="$(mktemp -d)"; trap 'rm -rf "$WORK"' EXIT
CC="${CC:-gcc}"

# --- extract the sources from the series ----------------------------------- #
# Pull a new-file hunk out of a patch: the added lines of the `+++ b/<path>`
# section, with the leading '+' stripped.
extract() {  # <patch> <path-in-tree> <dest>
    awk -v want="+++ b/$2" '
        $0 == want { grab = 1; next }
        grab && /^@@/ { body = 1; next }
        grab && body && /^\+/ { print substr($0, 2); next }
        grab && body && (/^diff --git/ || /^-- $/) { exit }
    ' "$1" > "$3"
    [ -s "$3" ] || { echo "FAILED to extract $2 from $1" >&2; exit 1; }
}

extract "$ROOT/patches/core/add-igloo-settings.patch" \
        drivers/igloobase/igloo_settings.c "$WORK/igloo_settings.c"
extract "$ROOT/patches/core/add-igloo-random.patch" \
        drivers/igloobase/igloo_random.c "$WORK/igloo_random.c"
echo "extracted $(wc -l < "$WORK/igloo_settings.c") + \
$(wc -l < "$WORK/igloo_random.c") lines from the series"

# --- guard the shims against drift ----------------------------------------- #
# The shims restate a handful of things the series owns. If the series changes
# one of them, fail here rather than test the wrong contract.
grep -q 'IGLOO_HYP_GET_SETTING   = 0x5337' \
     "$ROOT/patches/core/add-igloo-settings.patch" \
  || { echo "FAIL: the hypercall number moved; update tests/shim/igloobasehypercalls.h" >&2; exit 1; }
for field in 'u64 value;' 'bool resolved;' 'unsigned int nodev_misses;'; do
    grep -qF "$field" "$ROOT/patches/core/add-igloo-settings.patch" \
      || { echo "FAIL: struct igloo_setting_cache changed ($field); update tests/shim/igloo.h" >&2; exit 1; }
done
grep -q '^+#define IGLOO_SETTING_NODEV_RETRIES	8$' \
     "$ROOT/patches/core/add-igloo-settings.patch" \
  || { echo "FAIL: IGLOO_SETTING_NODEV_RETRIES changed; update NODEV_RETRIES in igloobase_test.c" >&2; exit 1; }
echo "shim guards OK"

# --- build ----------------------------------------------------------------- #
$CC -std=gnu99 -O1 -Wall -Wextra -Werror \
    -Wno-unused-parameter \
    -I"$HERE/shim" \
    "$HERE/igloobase_test.c" "$WORK/igloo_settings.c" "$WORK/igloo_random.c" \
    -o "$WORK/igloobase_test"
echo "built clean with -Wall -Wextra -Werror"

# --- run ------------------------------------------------------------------- #
# The random.mode cache is a file static resolved once per process, which is the
# behaviour under test -- so each mode gets its own process.
rc=0
for m in settings mode-off mode-unblock mode-deterministic mode-absent mode-absent-bounded mode-unset mode-out-of-range; do
    "$WORK/igloobase_test" "$m" || rc=1
done

# Cross-process determinism: two independent runs must produce the same stream,
# which is the whole promise of random.mode=deterministic.
a=$("$WORK/igloobase_test" stream-dump)
b=$("$WORK/igloobase_test" stream-dump)
if [ "$a" = "$b" ]; then
    echo "stream-replay        identical across two processes"
else
    echo "  FAIL stream differed across processes:"; echo "   $a"; echo "   $b"; rc=1
fi

[ $rc -eq 0 ] && echo "ALL PASS" || echo "FAILURES"
exit $rc
