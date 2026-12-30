#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Flashes the board and talks to it from WSL, where its USB does not reach:
# Espressif's esptool and esp-idf-monitor run on Windows' Python and are given
# this side's files and pipes.
#
#   scripts/board.sh setup             once: their own Python environment, in
#                                      %LOCALAPPDATA%\hac-board\venv
#   scripts/board.sh port              the board's COM port, which changes
#   scripts/board.sh flash <dir>       everything that <dir>/flash_args names
#   scripts/board.sh monitor [--no-reset] [--log <name>] < commands
#                                      resets the board and prints what it says,
#                                      each line with the PC's time, also into
#                                      out/board/<UTC>_<name>.log
#
# The monitor's commands are esp-idf-monitor's, one a line, and end with stdin:
#   send <text>                        a line to the board's console
#   expect --timeout <s> <regex>       wait for a line, a past one too
#   reset, sleep <s>, exit
# It exits with 0 after the last one, with 110 when an expect ran out of time and
# with 3 when the port could not be opened.
#
#   printf '%s\n' 'expect --timeout 30 console ready' 'send fw' 'sleep 2' |
#       scripts/board.sh monitor --log fw
#
# A password goes in the environment, where a command says $HAC_SECRET, and is
# neither printed nor in the log:
#   printf '%s\n' 'send wifi_set home' 'expect --timeout 5 the password of' \
#       'send $HAC_SECRET' 'expect --timeout 20 WIFI_SET' |
#       HAC_SECRET=... scripts/board.sh monitor --no-reset --log wifi
#
# A session that takes commands as they come reads them from a file:
#   tail -n +1 -f commands | scripts/board.sh monitor --log night
#
# One program at a time can have the port: a terminal must close it first. A log
# holds the network's name and addresses, so out/ is gitignored.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

ESPTOOL_VERSION=5.2.0
MONITOR_VERSION=1.10.0

# The ESP32-S3's own USB: Espressif's vendor id and USB-Serial-JTAG's product id.
BOARD_VID=0x303A
BOARD_PID=0x1001
FLASH_BAUD=460800

# CHOICE: the port opens within some tenths of a second of the monitor's start.
OPEN_S=1

EXIT_NO_PORT=3

die() {
    echo "board.sh: $*" >&2
    exit 2
}

venv_windows() {
    local appdata
    # From a Windows directory: cmd.exe complains about any other. It also reads
    # what is on stdin, which is the monitor's commands.
    appdata="$(cd /mnt/c && cmd.exe /c 'echo %LOCALAPPDATA%' </dev/null 2>/dev/null | tr -d '\r')"
    [[ -n "$appdata" ]] || die "Windows does not answer: is WSL interop on?"
    echo "$appdata\\hac-board\\venv"
}

find_python() {
    PYTHON="$(wslpath -u "$(venv_windows)")/Scripts/python.exe"
    [[ -x "$PYTHON" ]] || die "no $PYTHON: run 'scripts/board.sh setup' first"
}

cmd_setup() {
    local venv
    venv="$(venv_windows)"
    python.exe -m venv "$venv"
    "$(wslpath -u "$venv")/Scripts/python.exe" -m pip install --disable-pip-version-check \
        "esptool==$ESPTOOL_VERSION" "esp-idf-monitor==$MONITOR_VERSION"
}

find_port() {
    # HAC_BOARD_PORT: which of two boards, or a test's stand-in.
    PORT="${HAC_BOARD_PORT:-}"
    [[ -z "$PORT" ]] || return 0
    local ports
    ports="$("$PYTHON" -c "
from serial.tools import list_ports
for p in list_ports.comports():
    if (p.vid, p.pid) == ($BOARD_VID, $BOARD_PID):
        print(p.device)" </dev/null | tr -d '\r')"
    [[ -n "$ports" ]] || die "no board on USB: unplugged, asleep, or lent as a disk"
    [[ "$ports" != *$'\n'* ]] || die "more than one board, name it in HAC_BOARD_PORT:" $ports
    PORT="$ports"
}

cmd_flash() {
    [[ $# -eq 1 ]] || die "flash <build directory>"
    [[ -f "$1/flash_args" ]] || die "no $1/flash_args"
    find_port
    cd "$1"
    "$PYTHON" -m esptool --chip esp32s3 --port "$PORT" --baud "$FLASH_BAUD" \
        write-flash @flash_args </dev/null | tr -d '\r'
}

# The monitor's commands from stdin, HAC_SECRET's value in them. Without a value
# they end there: the board would take the word itself for a password.
feed() {
    # The monitor reads its first command before it has opened the port, and what
    # it sends then is lost: OPEN_S first.
    echo "sleep $OPEN_S"
    local line
    while IFS= read -r line || [[ -n "$line" ]]; do
        if [[ "$line" == *'$HAC_SECRET'* && -z "${HAC_SECRET:-}" ]]; then
            echo "board.sh: HAC_SECRET is empty: no more commands" >&2
            return 0
        fi
        printf '%s\n' "${line//'$HAC_SECRET'/"${HAC_SECRET:-}"}"
    done
}

# What came back, without it. The monitor repeats each command, but with quotes and
# markup of its own, in which the value would not be found: a `send` goes whole.
mask() {
    if [[ -z "${HAC_SECRET:-}" ]]; then
        exec cat
    fi
    local line
    while IFS= read -r line || [[ -n "$line" ]]; do
        [[ "$line" != '--- Command: '?'send '* ]] || line='--- Command: send, and HAC_SECRET is set'
        printf '%s\n' "${line//"$HAC_SECRET"/'$HAC_SECRET'}"
    done
}

cmd_monitor() {
    local name=monitor
    local options=()
    while [[ $# -gt 0 ]]; do
        case "$1" in
            --no-reset) options+=(--no-reset) ;;
            --log)
                [[ $# -ge 2 ]] || die "--log <name>"
                name="$2"
                shift
                ;;
            *) die "monitor does not know '$1'" ;;
        esac
        shift
    done
    [[ ! -t 0 ]] || die "monitor takes its commands from a pipe or a file"
    # The monitor takes [/...] in a command for the end of some markup, and fails.
    [[ "${HAC_SECRET:-}" != *'['* ]] || die "HAC_SECRET with a [: type it at a terminal"
    find_port

    local rc=0
    local log
    log="$ROOT/out/board/$(date -u +%Y%m%dT%H%M%SZ)_$name.log"
    mkdir -p "$(dirname "$log")"
    echo "board.sh: $PORT, $log" >&2
    exec 3< <(feed)
    local feeder=$!
    # The monitor's own words, the commands among them, go to stderr: into the
    # log too, beside the board's answers.
    PYTHONUNBUFFERED=1 WSLENV="${WSLENV:-}:PYTHONUNBUFFERED" \
        "$PYTHON" -m esp_idf_monitor --port "$PORT" --target esp32s3 \
        --disable-address-decoding --disable-auto-color \
        --timestamps --timestamp-format '%H:%M:%S.%f' "${options[@]}" 2>&1 <&3 |
        tr -d '\r' | mask | tee "$log" || rc=$?
    # Or a `tail -f` before it would wait for a reader that has gone.
    kill "$feeder" 2>/dev/null || true
    # The monitor ends with 0 when it never had the port.
    if grep -q '^--- ERROR: Connection to .* failed' "$log"; then
        echo "board.sh: $PORT did not open: does a terminal have it?" >&2
        exit "$EXIT_NO_PORT"
    fi
    return "$rc"
}

[[ $# -ge 1 ]] || die "setup, port, flash or monitor; the top of this file says more"
command="$1"
shift
case "$command" in
    setup) cmd_setup ;;
    port)
        find_python
        find_port
        echo "$PORT"
        ;;
    flash)
        find_python
        cmd_flash "$@"
        ;;
    monitor)
        find_python
        cmd_monitor "$@"
        ;;
    *) die "no command '$command'" ;;
esac
