#!/bin/sh
# Command-line checks run by `make check'.
# POSIX sh; runs on MSYS2 (Windows) and on Linux. Tools that weren't built
# are skipped.

set -u

B=${BUILD_DIR:-build}
TESTS_DIR=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d "${TMPDIR:-/tmp}/f3-cli.XXXXXX")
trap 'rm -rf "$T"' EXIT INT TERM

total=0
failed=0

fail() {
	failed=$((failed + 1))
	echo "FAILED: $*" >&2
}

# check DESCRIPTION COMMAND [ARGS...]
check() {
	total=$((total + 1))
	desc=$1
	shift
	"$@" || fail "$desc"
}

# have TOOL: true when build/TOOL was built.
have() {
	[ -x "$B/$1" ] || [ -x "$B/$1.exe" ]
}

# out_has FILE REGEX: FILE has a line matching the extended REGEX.
out_has() {
	grep -Eq -- "$2" "$1"
}

## Unit labels: rate options take KiB/s.
for t in f3write f3read f3probe f3brew; do
	if ! have "$t"; then
		echo "skip: $t not built"
		continue
	fi
	"$B/$t" --help > "$T/help.txt" 2>&1
	check "$t --help labels rates KiB/s" out_has "$T/help.txt" 'rate=KiB/s'
	check "$t --help has no KB/s" sh -c "! grep -q 'KB/s' '$T/help.txt'"
done

for part in "$TESTS_DIR"/cli-*.sh; do
	[ -f "$part" ] || continue
	. "$part"
done

echo "tests/cli.sh: $total checks, $failed failed"
[ "$failed" -eq 0 ]
