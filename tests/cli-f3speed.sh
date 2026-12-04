# Sourced by tests/cli.sh: f3speed's steps, results, refusals and Stop.
# The test folder is in the build folder: f3speed needs unbuffered I/O,
# which a tmpfs /tmp may not offer.

# speed NAME [OPTIONS...]: run f3speed on $S; sets rc, and the output goes
# to $T/NAME.txt.
speed() {
	name=$1
	shift
	"$B/f3speed" "$@" "$S" > "$T/$name.txt" 2>&1
	rc=$?
}

# no_tmp DESC: f3speed left no test file.
no_tmp() {
	check "$1: no f3speed.tmp left" test ! -e "$S/f3speed.tmp"
}

# write_avg FILE: the avg of the write result in FILE.
write_avg() {
	sed -n 's/^@f3 result step=write .* avg=\([0-9]*\) .*/\1/p' "$1"
}

if have f3speed; then
	S=$(mktemp -d "$B/f3speed-test.XXXXXX")

	speed small --size=64MiB --block-size=4KiB --random-time=2
	check "f3speed small run exits 0" test "$rc" -eq 0
	for h in '## Large-block write \(4 KiB blocks\)' \
		'## Large-block read \(4 KiB blocks\)' \
		'## Random 4 KiB write \(2 s, 1 at a time\)' \
		'## Random 4 KiB read \(2 s, 1 at a time\)'; do
		check "f3speed prints $h" out_has "$T/small.txt" "^$h$"
	done
	check "f3speed small run matches" \
		out_has "$T/small.txt" '^Read back: every block matched$'
	check "f3speed small run has averages" \
		out_has "$T/small.txt" '^  Average: [0-9.]+ MB/s$'
	check "f3speed small run has request times" out_has "$T/small.txt" \
		'^  Request time: average [0-9.]+ m?s, slowest 1% [0-9.]+ m?s, slowest [0-9.]+ m?s$'
	no_tmp "small run"

	speed q32 --size=128MiB --block-size=64MiB --queue-depth=32 \
		--random-time=2 --machine-readable
	check "f3speed q32 exits 0" test "$rc" -eq 0
	check "f3speed q32 has the write result" out_has "$T/q32.txt" \
		'^@f3 result step=write bytes=134217728 ms=[0-9]+ avg=[0-9]+ first10=0 sustained=0$'
	check "f3speed q32 has random-write-q32" out_has "$T/q32.txt" \
		'^@f3 result step=random-write-q32 qd=32 ops=[1-9][0-9]* ms=[0-9]+ avg-us=[0-9]+ p99-us=[0-9]+ max-us=[0-9]+$'
	check "f3speed q32 has random-read-q32" out_has "$T/q32.txt" \
		'^@f3 result step=random-read-q32 qd=32 ops=[1-9][0-9]* ms=[0-9]+ avg-us=[0-9]+ p99-us=[0-9]+ max-us=[0-9]+$'
	check "f3speed q32 has random-write at depth 1" out_has "$T/q32.txt" \
		'^@f3 result step=random-write qd=1 '
	check "f3speed q32 has seven steps" out_has "$T/q32.txt" \
		'^@f3 step id=delete index=7 count=7$'
	check "f3speed q32 sends write samples" \
		out_has "$T/q32.txt" '^@f3 sample dir=write '
	check "f3speed q32 sends progress" out_has "$T/q32.txt" \
		'^@f3 progress done=[0-9]+ total=134217728 unit=bytes rate=[0-9]+'
	check "f3speed q32 matches" \
		out_has "$T/q32.txt" '^@f3 result step=all mismatch=0$'
	check "f3speed q32 ends with 0" out_has "$T/q32.txt" '^@f3 end code=0$'
	no_tmp "q32"

	speed keep --size=64MiB --random-time=0 --keep-file
	check "f3speed --keep-file exits 0" test "$rc" -eq 0
	check "f3speed --keep-file leaves 64 MiB" \
		test "$(wc -c < "$S/f3speed.tmp")" -eq 67108864

	dd if=/dev/zero of="$S/f3speed.tmp" bs=1048576 count=1 2>/dev/null
	speed leftover --size=64MiB --random-time=0
	check "f3speed overwrites a leftover file" test "$rc" -eq 0
	no_tmp "leftover"

	free_mib=$(df -Pk "$S" | awk 'NR == 2 { print int($4 / 1024) }')
	speed nospace --size=$((free_mib + 1024))MiB
	check "f3speed refuses more than the free space" test "$rc" -eq 1
	check "f3speed says why" out_has "$T/nospace.txt" \
		'^Not enough free space: .* requested, .* free\.$'
	no_tmp "no space"

	# A file system whose files end one byte short of 32 MiB, as FAT32's
	# end one byte short of 4 GiB: the test file shrinks to fit.
	speed cap --size=64MiB --random-time=0 --machine-readable \
		--debug-max-file=33554431
	check "f3speed under a file size limit exits 0" test "$rc" -eq 0
	check "f3speed writes 31 MiB under a 32 MiB limit" out_has \
		"$T/cap.txt" '^@f3 result step=write bytes=32505856 '
	check "f3speed says why the file is smaller" out_has "$T/cap.txt" \
		'^Files on this file system must be smaller than 32 MiB, so the test file is 1 MiB short of that\.$'
	no_tmp "cap"
	speed capall --size=all --random-time=0 --machine-readable \
		--debug-max-file=33554431
	check "f3speed --size=all keeps under the limit" out_has \
		"$T/capall.txt" '^@f3 result step=write bytes=32505856 '
	no_tmp "cap all"

	speed bs3k --block-size=3KiB
	check "f3speed refuses 3 KiB blocks" test "$rc" -eq 64
	speed bs128m --block-size=128MiB
	check "f3speed refuses 128 MiB blocks" test "$rc" -eq 64

	(sleep 2; echo stop) | "$B/f3speed" --stop-from-stdin --size=1GiB \
		"$S" > "$T/stop.txt" 2>&1
	rc=$?
	check "stopped f3speed exits 130" test "$rc" -eq 130
	check "f3speed says it was stopped" \
		out_has "$T/stop.txt" '^Stopped by user\.$'
	no_tmp "stop"

	speed corrupt --debug-corrupt-at=5000 --size=64MiB --random-time=0 \
		--machine-readable
	check "f3speed with a flipped byte exits 2" test "$rc" -eq 2
	check "f3speed counts one byte" out_has "$T/corrupt.txt" \
		'^@f3 result step=all mismatch=1$'
	check "f3speed says one byte differed" out_has "$T/corrupt.txt" \
		'^Read back: 1 byte came back different$'
	no_tmp "corrupt"

	speed fast --size=256MiB --random-time=0 --machine-readable
	speed slow --size=256MiB --random-time=0 --machine-readable \
		--debug-gen-delay-ms=20
	# Counting 20 ms per 1 MiB block would at least halve the speed. A drive
	# idle between requests often answers faster, so only a drop counts.
	fast=$(write_avg "$T/fast.txt")
	slow=$(write_avg "$T/slow.txt")
	check "f3speed timing leaves out data generation ($fast vs $slow B/s)" \
		sh -c "[ -n '$fast' ] && [ -n '$slow' ] &&
			[ \$(( $slow * 4 )) -ge \$(( ${fast:-0} * 3 )) ]"
	no_tmp "timing"
	rm -rf "$S"
else
	echo "skip: f3speed not built"
fi
