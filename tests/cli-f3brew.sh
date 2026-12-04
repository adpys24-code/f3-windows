# Sourced by tests/cli.sh: f3brew's events and Stop, on an emulated drive
# whose first 32 MiB of 64 MiB are real.

if have f3brew; then
	BREW="--debug --debug-real-size=33554432 --debug-fake-size=67108864"

	rm -f "$T/brew.img"
	"$B/f3brew" $BREW --machine-readable -p 1 "$T/brew.img" \
		> "$T/brew.txt" 2>&1
	check "f3brew finds the fake area" test $? -eq 1
	check "f3brew has the write step" \
		out_has "$T/brew.txt" '^@f3 step id=write index=1 count=3$'
	check "f3brew has the reset step" \
		out_has "$T/brew.txt" '^@f3 step id=reset index=2 count=3$'
	check "f3brew has the read step" \
		out_has "$T/brew.txt" '^@f3 step id=read index=3 count=3$'
	check "f3brew reports progress in bytes" out_has "$T/brew.txt" \
		'^@f3 progress done=[0-9]+ total=67108864 unit=bytes rate=[0-9]+'
	check "f3brew sends one result" \
		test "$(grep -c '^@f3 result ' "$T/brew.txt")" -eq 1
	check "f3brew result" out_has "$T/brew.txt" \
		'^@f3 result good=65536 bad=65536 changed=0 overwritten=0 first-good=0 last-good=65535$'
	check "f3brew --machine-readable prints no backspaces" \
		sh -c "test \$(tr -dc '\\010' < '$T/brew.txt' | wc -c) -eq 0"

	rm -f "$T/brew.img"
	(sleep 1; echo stop) | "$B/f3brew" $BREW --max-write-rate=8192 \
		--machine-readable --stop-from-stdin "$T/brew.img" \
		> "$T/brew-stop.txt" 2>&1
	check "stopped f3brew exits 130" test $? -eq 130
	check "f3brew says it was stopped" \
		out_has "$T/brew-stop.txt" '^Stopped by user\.$'
	check "f3brew sends stopped" \
		out_has "$T/brew-stop.txt" '^@f3 stopped unrestored=0$'
	check "stopped f3brew reads nothing" \
		sh -c "! grep -q '^@f3 step id=read' '$T/brew-stop.txt'"

	# The drive is unplugged: f3brew ends there, once, with device-gone.
	for io in write read; do
		if [ $io = write ]; then
			fail=--debug-fail-after=3
		else
			fail=--debug-fail-read-after=3
		fi
		rm -f "$T/brew.img"
		"$B/f3brew" $BREW --machine-readable $fail "$T/brew.img" \
			> "$T/brew-gone.txt" 2>&1
		check "f3brew, drive gone in $io: exits 1" test $? -eq 1
		check "f3brew, drive gone in $io: sends device-gone" \
			out_has "$T/brew-gone.txt" \
			'^@f3 error cause=device-gone errno=[0-9]+$'
		check "f3brew, drive gone in $io: no result" \
			sh -c "! grep -q '^@f3 result' '$T/brew-gone.txt'"
		check "f3brew, drive gone in $io: ends with code 1" \
			sh -c "tail -n 1 '$T/brew-gone.txt' | grep -q '^@f3 end code=1'"
		check "f3brew, drive gone in $io: says so once" \
			test "$(grep -c -e 'Failed to' -e 'stopped responding' \
				"$T/brew-gone.txt")" -eq 1
		if [ $io = write ]; then
			check "f3brew, drive gone in write: reads nothing" \
				sh -c "! grep -q '^@f3 step id=read' '$T/brew-gone.txt'"
		fi
	done
	rm -f "$T/brew.img"
else
	echo "skip: f3brew not built"
fi
