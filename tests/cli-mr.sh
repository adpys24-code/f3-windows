# Sourced by tests/cli.sh: f3write and f3read with --machine-readable and
# --stop-from-stdin.

# sample_sum FILE: the bytes of FILE's sample events, added up.
sample_sum() {
	awk '/^@f3 sample /{for (i = 3; i <= NF; i++) if (sub(/^bytes=/, "", $i)) s += $i}
		END {printf "%.0f\n", s}' "$1"
}

# no_backspace FILE: FILE has no backspace character.
no_backspace() {
	test "$(tr -dc '\010' < "$1" | wc -c | tr -d ' ')" -eq 0
}

# stop_after_2s TOOL ARGS...: run TOOL with "stop" sent on stdin after 2 s.
# Sets rc and secs; the output goes to $T/stop.txt.
stop_after_2s() {
	tool=$1
	shift
	t0=$(date +%s)
	(sleep 2; echo stop) | "$B/$tool" --machine-readable --stop-from-stdin \
		"$@" > "$T/stop.txt" 2>&1
	rc=$?
	secs=$(( $(date +%s) - t0 ))
}

if have f3write && have f3read; then
	d="$T/mr"
	mkdir -p "$d"

	"$B/f3write" --machine-readable -p 1 -s 1 -e 1 "$d" > "$T/mw.txt" 2>&1
	check "f3write --machine-readable exits 0" test $? -eq 0
	check "f3write starts" \
		out_has "$T/mw.txt" '^@f3 start tool=f3write version='
	check "f3write has the write step" \
		out_has "$T/mw.txt" '^@f3 step id=write index=1 count=1$'
	check "f3write reports progress in bytes" out_has "$T/mw.txt" \
		'^@f3 progress done=[0-9]+ total=1073741824 unit=bytes rate=[0-9]+'
	check "f3write result" out_has "$T/mw.txt" \
		'^@f3 result bytes=1073741824 rate=[1-9][0-9]* first=1 last=1 full=0$'
	check "f3write samples add up to the bytes written" \
		test "$(sample_sum "$T/mw.txt")" = 1073741824
	check "f3write --machine-readable prints no backspaces" \
		no_backspace "$T/mw.txt"
	check "f3write ends with code 0" out_has "$T/mw.txt" '^@f3 end code=0$'

	"$B/f3read" --machine-readable -p 1 -s 1 -e 1 "$d" > "$T/mr.txt" 2>&1
	check "f3read --machine-readable exits 0" test $? -eq 0
	check "f3read has the read step" \
		out_has "$T/mr.txt" '^@f3 step id=read index=1 count=1$'
	check "f3read reports progress in bytes" out_has "$T/mr.txt" \
		'^@f3 progress done=[0-9]+ total=1073741824 unit=bytes rate=[0-9]+'
	check "f3read result" out_has "$T/mr.txt" \
		'^@f3 result ok=2097152 bad=0 changed=0 overwritten=0 bytes=1073741824 rate=[1-9][0-9]* complete=1$'
	check "f3read samples add up to the bytes read" \
		test "$(sample_sum "$T/mr.txt")" = 1073741824
	check "f3read --machine-readable prints no backspaces" \
		no_backspace "$T/mr.txt"
	check "f3read ends with code 0" out_has "$T/mr.txt" '^@f3 end code=0$'

	# The rate limits make each run last about 20 s.
	stop_after_2s f3read --max-read-rate=51200 -s 1 -e 1 "$d"
	check "stopped f3read exits 130" test "$rc" -eq 130
	check "f3read stops within 5 s" test "$secs" -le 5
	check "f3read says it was stopped" \
		out_has "$T/stop.txt" '^Stopped by user\.$'
	check "f3read sends stopped" \
		out_has "$T/stop.txt" '^@f3 stopped unrestored=0$'
	check "stopped f3read ends with code 130" \
		out_has "$T/stop.txt" '^@f3 end code=130$'

	stop_after_2s f3write --max-write-rate=51200 -s 1 -e 1 "$d"
	check "stopped f3write exits 130" test "$rc" -eq 130
	check "f3write stops within 5 s" test "$secs" -le 5
	check "f3write says it was stopped" \
		out_has "$T/stop.txt" '^Stopped by user\.$'
	check "f3write sends stopped" \
		out_has "$T/stop.txt" '^@f3 stopped unrestored=0$'
	check "stopped f3write ends with code 130" \
		out_has "$T/stop.txt" '^@f3 end code=130$'

	rm -rf "$d"
else
	echo "skip: f3write/f3read not built"
fi
