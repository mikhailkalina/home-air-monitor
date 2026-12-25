#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# scripts/board.sh against a stand-in for the board's console, on a TCP port of
# this machine: that the commands arrive, that the log has the answers, and that
# each way to end has its exit code. By hand, in WSL after `scripts/board.sh
# setup`: CI has no Windows, and there this says so and passes nothing.
#
# WSL's localhost must be Windows' too (networkingMode=mirrored).

set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BOARD="$ROOT/scripts/board.sh"
TMP="$(mktemp -d)"

if ! command -v cmd.exe >/dev/null; then
    echo "SKIPPED: no Windows here, nothing was tested"
    exit 0
fi

python3 - "$TMP/port" <<'PY' &
import socket, sys, threading, time

BOOT = (b"I (89) main: previous reset reason=usb rom_code=21\r\n"
        b"I (900) console: console ready on USB-Serial-JTAG prompt=hac>\r\nhac> ")

def serve(conn):
    # A boot takes its time. Said at once, it is lost now and then: pyserial
    # empties the buffer right after it has opened the port.
    time.sleep(1)
    conn.sendall(BOOT)
    line = b""
    while True:
        data = conn.recv(1)
        if not data:
            return
        if data != b"\r":  # what esp_console takes for the end of a line
            line += data
            conn.sendall(data)
            continue
        answer = b"SD mounted card=FAKE" if line == b"sd" else b"Unrecognized command"
        conn.sendall(b"\r\n" + answer + b"\r\nhac> ")
        line = b""

def serve_quietly(conn):
    try:
        serve(conn)
    except OSError:
        pass

server = socket.create_server(("127.0.0.1", 0))
with open(sys.argv[1], "w") as f:
    f.write(str(server.getsockname()[1]))
while True:
    threading.Thread(target=serve_quietly, args=(server.accept()[0],), daemon=True).start()
PY
fake=$!
trap 'kill $fake 2>/dev/null; rm -rf "$TMP"' EXIT
for _ in $(seq 50); do [[ -s "$TMP/port" ]] && break; sleep 0.1; done
FAKE="socket://127.0.0.1:$(cat "$TMP/port")"

# $1 its name, $2 the port, $3 the exit code, $4 what the log must hold; the
# commands on stdin.
check() {
    HAC_BOARD_PORT="$2" timeout 30 "$BOARD" monitor --log "test-$$-$1" >"$TMP/$1.out" 2>&1
    local rc=$?
    local log
    log="$(sed -n 's/^board.sh: .*, \(.*\.log\)$/\1/p' "$TMP/$1.out")"
    if [[ $rc -eq $3 ]] && grep -qE "$4" "$log"; then
        echo "ok: $1"
        rm -f "$log"
    else
        echo "FAILED: $1: exit code $rc, not $3, or no '$4' in $log"
        touch "$TMP/failed"
    fi
}

printf '%s\n' 'expect --timeout 10 console ready' 'send sd' 'expect --timeout 5 SD mounted' |
    check answers "$FAKE" 0 '^[0-9:.]+ SD mounted card=FAKE' &
cases=($!)

# Nothing to wait for before the first command, as with --no-reset.
printf '%s\n' 'send sd' 'expect --timeout 5 SD mounted' |
    check first-command "$FAKE" 0 '^[0-9:.]+ SD mounted card=FAKE' &
cases+=($!)

printf '%s\n' 'expect --timeout 2 never said' | check expect-timeout "$FAKE" 110 'timed out' &
cases+=($!)

printf 'exit\n' | check no-port "socket://127.0.0.1:1" 3 'Connection to' &
cases+=($!)

# Commands that come while it runs.
echo 'expect --timeout 10 console ready' >"$TMP/commands"
(
    sleep 6
    printf '%s\n' 'send sd' 'expect --timeout 5 SD mounted' 'exit' >>"$TMP/commands"
) &
cases+=($!)
tail -n +1 -f "$TMP/commands" | check session "$FAKE" 0 '^[0-9:.]+ SD mounted card=FAKE' &
cases+=($!)

wait "${cases[@]}"

mkdir "$TMP/empty"
"$BOARD" flash "$TMP/empty" >/dev/null 2>&1
if [[ $? -eq 2 ]]; then echo "ok: flash-nothing"; else echo "FAILED: flash-nothing"; touch "$TMP/failed"; fi

[[ ! -e "$TMP/failed" ]] && echo "board.sh: all cases passed"
