#!/bin/sh
# The app's tool mode: f3-windows-test.exe --tool <name> runs that tool.
# Run by `make check' on MinGW.

set -u

B=${BUILD_DIR:-build}
TESTS_DIR=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d "${TMPDIR:-/tmp}/f3-gui.XXXXXX")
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

out_has() {
	grep -Eq -- "$2" "$1"
}

# Keep stdin open, with no "stop" line, until the tool exits: tool mode
# stops at the end of stdin.
keep_open() {
	while sleep 1; do
		echo || break
	done
}

APP=$B/f3-windows-test

for name in f3write f3read f3probe f3brew f3fix f3speed; do
	"$APP" --tool "$name" --version > "$T/version.txt" 2>&1
	check "--tool $name --version exits 0" test $? -eq 0
	"$B/$name" --version > "$T/expected.txt" 2>&1
	check "--tool $name --version prints the tool's version" \
		test "$(cat "$T/version.txt")" = "$(cat "$T/expected.txt")"
	check "--tool $name has a version" out_has "$T/version.txt" '^F3 '
done

# The test folder is in the build folder: f3speed needs unbuffered I/O.
d=$(mktemp -d "$B/f3-gui-test.XXXXXX")
keep_open | "$APP" --tool f3speed --size=64MiB --random-time=0 "$d" \
	> "$T/speed.txt" 2>&1
rc=$?
check "--tool f3speed exits 0 (got $rc)" test "$rc" -eq 0
check "--tool f3speed is machine-readable" \
	out_has "$T/speed.txt" '^@f3 start tool=f3speed '
check "--tool f3speed ends with code 0" \
	out_has "$T/speed.txt" '^@f3 end code=0$'
rm -rf "$d"

"$APP" --tool f3speed < /dev/null > "$T/usage.txt" 2>&1
check "--tool f3speed names itself in errors" \
	out_has "$T/usage.txt" '^f3speed: The folder was not specified'

"$APP" --tool nosuch > "$T/nosuch.txt" 2>&1
check "--tool nosuch exits 64" test $? -eq 64
check "--tool nosuch says Unknown tool" out_has "$T/nosuch.txt" 'Unknown tool'

# Every DLL the app imports ships with Windows.
objdump -p "$B/f3-windows.exe" | sed -n 's/^[[:space:]]*DLL Name: //p' \
	| tr -d '\r' > "$T/dlls.txt"
check "f3-windows.exe imports DLLs" test -s "$T/dlls.txt"
while read -r dll; do
	ok=false
	while read -r allowed; do
		case $allowed in
			''|'#'*) continue ;;
		esac
		# Case-insensitive glob match.
		lower_dll=$(echo "$dll" | tr 'A-Z' 'a-z')
		lower_allowed=$(echo "$allowed" | tr 'A-Z' 'a-z' | tr -d '\r')
		case $lower_dll in
			$lower_allowed) ok=true; break ;;
		esac
	done < "$TESTS_DIR/allowed-dlls.txt"
	check "f3-windows.exe may import $dll" $ok
done < "$T/dlls.txt"

# Made-up drives are for the tests: the release exe doesn't take them.
check "f3-windows.exe has no --fake-drives" \
	sh -c "! grep -aq -e '--fake-drives' '$B/f3-windows.exe'"
check "f3-windows-test.exe has --fake-drives" \
	grep -aq -e '--fake-drives' "$B/f3-windows-test.exe"

echo "tests/gui/toolmode.sh: $total checks, $failed failed"
[ "$failed" -eq 0 ]
