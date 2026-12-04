# Sourced by tests/cli.sh: f3probe puts back every block it overwrote,
# however the run ends. The drives are file emulations whose real area is
# filled before the probe and checked after it (--debug-fill-check).

# probe REAL FAKE WRAP [OPTIONS...]: probe an emulated drive.
# Sets rc; the output goes to $T/probe.txt.
probe() {
	real=$1 fake=$2 wrap=$3
	shift 3
	rm -f "$T/probe.img"
	"$B/f3probe" --debug-real-size="$real" --debug-fake-size="$fake" \
		--debug-wrap="$wrap" --debug-fill-check --machine-readable \
		"$@" "$T/probe.img" > "$T/probe.txt" 2>&1
	rc=$?
}

# probe_cut OPTION REAL FAKE WRAP N: probe with OPTION=N, a fault after
# write N. How many writes a probe makes depends on its random blocks
# (seeded with the time) and on the machine, as faster writes come in
# larger chunks; so while the probe finishes before write N, run it again
# with N halved, down to write 1.
probe_cut() {
	opt=$1 n=$5
	while :; do
		probe "$2" "$3" "$4" "$opt=$n"
		if [ "$n" -le 1 ] || ! out_has "$T/probe.txt" '^@f3 result '
		then
			break
		fi
		n=$((n / 2))
	done
}

# probe_stopped REAL FAKE WRAP N: probe, asking to stop after write N.
probe_stopped() {
	probe_cut --debug-stop-after "$@"
}

# probe_gone REAL FAKE WRAP N: probe, with the drive gone after write N.
probe_gone() {
	probe_cut --debug-fail-after "$@"
}

# restored DESC: every block of the real area reads back as before.
restored() {
	check "$1: every block put back" \
		out_has "$T/probe.txt" '^@f3 debug-check mismatched=0$'
}

# stopped DESC: the run stopped safely.
stopped() {
	check "$1: exits 130" test "$rc" -eq 130
	check "$1: says every block was put back" \
		out_has "$T/probe.txt" '^Every overwritten block was put back\.$'
	check "$1: sends stopped" \
		out_has "$T/probe.txt" '^@f3 stopped unrestored=0$'
	restored "$1"
}

if have f3probe; then
	# NAME REAL FAKE WRAP VERDICT CODE LATE; VERDICT "-" takes any verdict,
	# and LATE is a stop point late in the probe.
	# The last drive is a wraparound one whose module is smaller than the
	# cache test, which overwrites its own writes; the probe calls it bad
	# after 100 to 200 writes as a rule, and now and then under 50.
	while read -r name real fake wrap verdict code late; do
		probe "$real" "$fake" "$wrap"
		if [ "$verdict" = - ]; then
			check "$name: finishes" out_has "$T/probe.txt" \
				'^@f3 result verdict=[a-z]+ '
			code=$rc
		else
			check "$name: exits $code" test "$rc" -eq "$code"
			check "$name: verdict $verdict" out_has "$T/probe.txt" \
				"^@f3 result verdict=$verdict usable="
		fi
		check "$name: result counts no unrestored block" \
			out_has "$T/probe.txt" '^@f3 result .* unrestored=0$'
		check "$name: has the restore step" out_has "$T/probe.txt" \
			'^@f3 step id=restore index=4 count=4$'
		restored "$name"

		for n in 1 50 $late; do
			probe_stopped "$real" "$fake" "$wrap" "$n"
			stopped "$name, stop after $n writes"
		done

		probe "$real" "$fake" "$wrap" --stop-from-stdin < /dev/null
		stopped "$name, stdin closed"

		probe "$real" "$fake" "$wrap" --debug-stop-in-restore
		check "$name, stop in restore: exits $code" test "$rc" -eq "$code"
		check "$name, stop in restore: asks to wait" out_has \
			"$T/probe.txt" '^Still putting blocks back; please wait\.$'
		restored "$name, stop in restore"

		probe_gone "$real" "$fake" "$wrap" 50
		check "$name, drive gone: exits 1" test "$rc" -eq 1
		check "$name, drive gone: sends device-gone" out_has \
			"$T/probe.txt" '^@f3 error cause=device-gone '
		check "$name, drive gone: counts no unrestored block" out_has \
			"$T/probe.txt" \
			'^@f3 error cause=device-gone errno=[0-9]+ unrestored=0$'
		restored "$name, drive gone"
	done <<EOF
good 64M 64M 26 good 0 500
limbo 32M 1G 30 limbo 102 500
wraparound 64M 128M 26 wraparound 103 500
chain 64M 1G 27 chain 104 500
heavy-wraparound 64M 1G 26 - - 100
EOF

	# From write 60 on, every write fails as on a failing drive: the
	# probe calls it damaged, and the blocks it couldn't put back are
	# counted, not hidden behind "Done".
	probe 64M 64M 26 --debug-io-error-from=60
	check "failing writes: verdict bad" out_has "$T/probe.txt" \
		'^@f3 result verdict=bad usable=0 '
	check "failing writes: counts the blocks not put back" out_has \
		"$T/probe.txt" '^@f3 result .* unrestored=[1-9][0-9]*$'
	check "failing writes: says so" out_has "$T/probe.txt" \
		'blocks? could not be put back\.$'
	check "failing writes: no Done" sh -c \
		"! grep -q 'putting blocks back\\.\\.\\. *Done' '$T/probe.txt'"

	rm -f "$T/probe.img"
	"$B/f3probe" --debug-unit-test "$T/probe.img" > "$T/unit.txt" 2>&1
	check "f3probe --debug-unit-test is perfect" \
		out_has "$T/unit.txt" '^SUMMARY: Perfect!$'
else
	echo "skip: f3probe not built"
fi
