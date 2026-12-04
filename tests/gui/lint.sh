#!/bin/sh
# The app's colours live in src/gui/theme.c alone (A§Theme): no other file
# of the app writes RGB(...) or #rrggbb. Run by `make check' on MinGW.

set -u

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d "${TMPDIR:-/tmp}/f3-lint.XXXXXX")
trap 'rm -rf "$T"' EXIT INT TERM

total=0
failed=0

check() {
	total=$((total + 1))
	desc=$1
	shift
	"$@" || {
		failed=$((failed + 1))
		echo "FAILED: $desc" >&2
	}
}

# Colour literals in the files given, outside theme.c.
literals() {
	grep -n -E 'RGB[[:space:]]*\(|#[0-9a-fA-F]{6}\b' "$@" /dev/null |
		grep -v '/theme\.c:'
}

none() {
	! literals "$@" > "$T/found.txt"
}

found() {
	literals "$@" > /dev/null
}

# The search finds what it's meant to.
mkdir "$T/gui"
printf 'COLORREF c = RGB(1, 2, 3);\n' > "$T/gui/a.c"
printf '/* #1f2428 */\n' > "$T/gui/b.c"
printf 'COLORREF c = RGB(1, 2, 3);\n' > "$T/gui/theme.c"
check "finds RGB() outside theme.c" found "$T/gui/a.c"
check "finds #rrggbb outside theme.c" found "$T/gui/b.c"
check "lets theme.c have colours" none "$T/gui/theme.c"

for f in "$ROOT"/src/gui/*.c "$ROOT"/src/gui/*.h; do
	check "no colour literal in ${f#"$ROOT"/}" none "$f"
	[ -s "$T/found.txt" ] && sed 's/^/    /' "$T/found.txt" >&2
done

echo "tests/gui/lint.sh: $total checks, $failed failed"
[ "$failed" -eq 0 ]
