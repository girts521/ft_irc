#!/usr/bin/env bash
# Tests for PASS, NICK collisions (433) and PRIVMSG lookup (401).
# Usage: make && tests/test_pass_nick.sh
# Pure bash (/dev/tcp), so no nc needed; works with macOS bash 3.2 too.

PORT=${PORT:-6767}
PASSWORD=secret
BIN=./ircserv
LOG=/tmp/ircserv_test.log
FAILS=0

# start the server, stop it on exit
"$BIN" "$PORT" "$PASSWORD" >"$LOG" 2>&1 &
SERVER_PID=$!
trap 'kill $SERVER_PID 2>/dev/null' EXIT

# wait until it accepts connections (max ~2s)
for _ in 1 2 3 4 5 6 7 8 9 10; do
	(exec 9<>/dev/tcp/127.0.0.1/"$PORT") 2>/dev/null && break
	sleep 0.2
done

# open a connection on the given fd (3, 4, 5)
open_conn() { eval "exec $1<>/dev/tcp/127.0.0.1/$PORT"; }
close_conn() { eval "exec $1>&-"; }

# send IRC lines with \r\n: send <fd> <line>...
send() {
	local fd=$1; shift
	local l
	for l in "$@"; do printf '%s\r\n' "$l" >&"$fd"; done
}

# read everything the server sends until it is quiet for 1s
RECV=""
recv() {
	local line
	RECV=""
	while IFS= read -r -t 1 -u "$1" line; do
		RECV+="${line%$'\r'}"$'\n'
	done
}

# true if the server closed the connection (EOF, not a timeout)
is_closed() {
	local line
	read -r -t 1 -u "$1" line
	[ $? -eq 1 ]
}

pass() { echo "PASS  $1"; }
fail() { echo "FAIL  $1"; echo "      got: $(printf '%s' "$RECV" | tr '\n' '|')"; FAILS=$((FAILS + 1)); }

expect()     { if printf '%s' "$RECV" | grep -qF -- "$2"; then pass "$1"; else fail "$1"; fi; }
expect_not() { if printf '%s' "$RECV" | grep -qF -- "$2"; then fail "$1"; else pass "$1"; fi; }
expect_closed() { if is_closed "$2"; then pass "$1"; else fail "$1"; fi; }

echo "== PASS =="

open_conn 3
send 3 "PASS $PASSWORD" "NICK alice" "USER alice 0 * :Alice"
recv 3
expect "correct PASS registers (001)" " 001 alice "
send 3 "PASS $PASSWORD"
recv 3
expect "PASS after registering -> 462" " 462 "
close_conn 3

open_conn 3
send 3 "PASS wrong"
recv 3
expect "wrong PASS -> 464" " 464 "
expect "wrong PASS -> ERROR" "ERROR :Closing Link"
expect_closed "wrong PASS -> disconnected" 3
close_conn 3

open_conn 3
send 3 "NICK nopass" "USER nopass 0 * :No Pass"
recv 3
expect "no PASS -> 464" " 464 "
expect_not "no PASS -> no 001" " 001 "
expect_closed "no PASS -> disconnected" 3
close_conn 3

open_conn 3
send 3 "PASS"
recv 3
expect "PASS without parameter -> 461" " 461 "
close_conn 3

echo "== NICK / PRIVMSG =="

# fd 3: alice (registered), fd 4: second client
open_conn 3
send 3 "PASS $PASSWORD" "NICK alice" "USER alice 0 * :Alice"
recv 3

open_conn 4
send 4 "PASS $PASSWORD" "NICK ALICE"
recv 4
expect "taken nick, other case -> 433" " 433 * ALICE "

send 4 "NICK bob" "NICK bob"
recv 4
expect_not "re-sending own nick -> no 433" " 433 "

send 4 "USER bob 0 * :Bob"
recv 4
expect "bob registers (001)" " 001 bob "

send 4 "PRIVMSG nobody :hi"
recv 4
expect "PRIVMSG unknown nick -> 401" " 401 bob nobody "

send 4 "PRIVMSG Alice :hello alice"
recv 3
expect "PRIVMSG reaches alice (any case)" "PRIVMSG Alice :hello alice"

# half-registered client: has a nick, no USER yet
open_conn 5
send 5 "PASS $PASSWORD" "NICK carol"
recv 5
send 4 "PRIVMSG carol :hi"
recv 4
expect "PRIVMSG to half-registered -> 401" " 401 bob carol "

close_conn 3
close_conn 4
close_conn 5

echo
if [ "$FAILS" -eq 0 ]; then echo "all tests passed"; else echo "$FAILS test(s) failed, server log: $LOG"; fi
[ "$FAILS" -eq 0 ]
