# shellcheck shell=bash
# Shared by deploy-ios.sh and deploy-android.sh: arguments, Qt kit, local core for --sim runs.

QD="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
EMULEQT=${QDONKEY_EMULEQT_DIR:-$(cd "$QD/../.." && pwd -P)}
QT_VER=${QT_VER:-6.12.1}
QT_DIR=${QT_DIR:-$HOME/Qt/$QT_VER}
CONFIG=${EMULE_CONFIG:-$HOME/eMuleQt/Config}
PREFS="$CONFIG/preferences.yml"

BUILD=true
LOG=false
FRESH=false
SIM_RUN=false
DEVICE=""
CORE_PID=""
IPC_PORT=""
TOKEN=""

die() { echo "$*" >&2; exit 1; }

# usage = the comment block on top of the calling script
usage() { awk 'NR > 1 && !/^#/ { exit } NR > 1 { sub(/^# ?/, ""); print }' "$0"; }

parse_args() {
    while [ $# -gt 0 ]; do
        case "$1" in
            --sim) SIM_RUN=true ;;
            --no-build) BUILD=false ;;
            --log) LOG=true ;;
            --fresh) FRESH=true ;;
            --device) [ $# -ge 2 ] || die "--device needs an ID"; DEVICE=$2; shift ;;
            -h|--help) usage; exit 0 ;;
            *) echo "unknown argument: $1" >&2; usage >&2; exit 2 ;;
        esac
        shift
    done
}

# a build dir configured with another Qt kit: start over
fresh_build_dir() {
    if [ -f "$1/CMakeCache.txt" ] && ! grep -q "$QT_DIR/" "$1/CMakeCache.txt"; then
        echo "Removing $1 (configured for another Qt)"
        rm -rf "$1"
    fi
}

# ipc block of preferences.yml: port + first token
yaml_ipc() {
    awk -v key="$1" '
        /^ipc:/ { inipc = 1; next }
        inipc && /^[^ ]/ { exit }
        inipc && key == "port" && $1 == "port:" { print $2; exit }
        inipc && key == "token" && $1 == "tokens:" { intok = 1; next }
        intok && $1 == "-" { print $2; exit }
    ' "$PREFS"
}

stop_core() {
    if [ -n "$CORE_PID" ]; then
        echo "Stopping the core this script started (pid $CORE_PID)"
        kill "$CORE_PID" 2>/dev/null || true
        wait "$CORE_PID" 2>/dev/null || true
    fi
}

# --sim: use the core on ipc.port, else start one; it is stopped when the script ends
start_core() {
    [ -f "$PREFS" ] || die "no $PREFS (set EMULE_CONFIG)"
    IPC_PORT=$(yaml_ipc port); IPC_PORT=${IPC_PORT:-4712}
    TOKEN=$(yaml_ipc token)
    [ -n "$TOKEN" ] || die "no ipc.tokens entry in $PREFS: add one in Options > General > Core"
    if nc -z 127.0.0.1 "$IPC_PORT" 2>/dev/null; then
        echo "Core already listening on 127.0.0.1:$IPC_PORT"
        return
    fi
    local core="$EMULEQT/build/src/daemon/emulecored"
    if $BUILD || [ ! -x "$core" ]; then
        "$EMULEQT/scripts/build.sh" --target emulecored
    fi
    echo "Starting the core ($CONFIG)"
    trap stop_core EXIT
    "$core" --config "$CONFIG" &
    CORE_PID=$!
    for _ in $(seq 1 60); do
        nc -z 127.0.0.1 "$IPC_PORT" 2>/dev/null && return
        kill -0 "$CORE_PID" 2>/dev/null || { CORE_PID=""; die "core exited"; }
        sleep 0.5
    done
    die "core not listening on $IPC_PORT"
}

# --sim without --log: keep a core we started until Ctrl-C
hold_core() {
    if [ -n "$CORE_PID" ]; then
        echo "Core runs until Ctrl-C"
        wait "$CORE_PID"
    fi
}
