# Sourced by tests/cli.sh: Stop through stdin.

ST="$B/tests/stop_stdin"

check "stop line on stdin stops" sh -c "printf 'stop\n' | '$ST'"
check "EOF on stdin stops" sh -c "'$ST' < /dev/null"
check "open stdin without a stop line doesn't stop" \
	sh -c "! ( (sleep 4) | '$ST' )"
