# Sourced by tests/cli.sh: f3write and f3read round trip.

# flip_byte FILE OFFSET: replace the byte at OFFSET with its complement.
flip_byte() {
	old=$(od -An -tu1 -j "$2" -N 1 "$1" | tr -d ' ')
	new=$((255 - old))
	printf "\\$(printf '%03o' "$new")" |
		dd of="$1" bs=1 seek="$2" conv=notrunc 2>/dev/null
}

if have f3write && have f3read; then
	d="$T/f3 тест"
	mkdir -p "$d"

	"$B/f3write" -s 1 -e 1 "$d" > "$T/w.txt" 2>&1
	check "f3write exits 0" test $? -eq 0
	check "f3write made a 1 GiB 1.h2w" \
		test "$(wc -c < "$d/1.h2w" | tr -d ' ')" -eq 1073741824

	"$B/f3read" -s 1 -e 1 "$d" > "$T/r.txt" 2>&1
	check "f3read exits 0" test $? -eq 0
	check "f3read finds every sector good" \
		out_has "$T/r.txt" '1.h2w .*2097152/ *0/ *0/ *0'

	flip_byte "$d/1.h2w" 5000
	"$B/f3read" -s 1 -e 1 "$d" > "$T/r2.txt" 2>&1
	check "f3read counts one corrupted sector" \
		out_has "$T/r2.txt" '1.h2w .*2097151/ *1/ *0/ *0'

	t0=$(date +%s)
	"$B/f3write" --max-write-rate=51200 -s 1 -e 1 "$d" > "$T/w2.txt" 2>&1
	t1=$(date +%s)
	check "f3write --max-write-rate=51200 takes at least 19 s" \
		test $((t1 - t0)) -ge 19

	rm -rf "$d"
else
	echo "skip: f3write/f3read not built"
fi
