#!/usr/bin/env bash
set -euo pipefail

# threaded_serial example runner
# - Builds examples (if missing)
# - Creates virtual serial PTYs with socat (unless ports provided)
# - Runs echo_example on PORT_A and simple_example on PORT_B
# - Prefixes process outputs and streams them to the terminal

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="${SCRIPT_DIR}/.."
BUILD_DIR="${ROOT_DIR}/build"

PORT_A="${VIRTUAL_PORT_A:-}"
PORT_B="${VIRTUAL_PORT_B:-}"
BAUD="115200"
AUTO_BUILD=true
VERBOSE=false
KEEP_SOCAT=false

log() { echo "[INFO] $*"; }
warn() { echo "[WARN] $*"; }
err() { echo "[ERROR] $*" >&2; }

usage() {
  cat <<USAGE
Usage: $(basename "$0") [options]

Options:
  --port-a PATH         Use existing serial device for A (skip socat)
  --port-b PATH         Use existing serial device for B (skip socat)
  --baud N              Baud rate (default: 115200)
  --no-build            Do not build; require existing binaries
  --keep-socat          Do not kill socat on exit (debug)
  --verbose             Print extra logs
  -h, --help            Show this help

If ports are not provided, a PTY pair will be created using socat.
USAGE
}

ARGS=()
while [[ $# -gt 0 ]]; do
  case "$1" in
    --port-a) PORT_A="$2"; shift 2;;
    --port-b) PORT_B="$2"; shift 2;;
    --baud)   BAUD="$2"; shift 2;;
    --no-build) AUTO_BUILD=false; shift;;
    --keep-socat) KEEP_SOCAT=true; shift;;
    --verbose) VERBOSE=true; shift;;
    -h|--help) usage; exit 0;;
    *) ARGS+=("$1"); shift;;
  esac
done

cd "$ROOT_DIR"

need_build() {
  [[ ! -x "$BUILD_DIR/examples/echo_example" ]] || [[ ! -x "$BUILD_DIR/examples/simple_example" ]]
}

if $AUTO_BUILD && need_build; then
  log "Configuring and building examples..."
  cmake -S . -B "$BUILD_DIR" -DBUILD_EXAMPLES=ON >/dev/null
  cmake --build "$BUILD_DIR" --target echo_example simple_example -- -j$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4) >/dev/null
  log "Build complete"
fi

SOCAT_PID=""
SOCAT_LOG="/tmp/socat_examples_$$.log"

cleanup() {
  local code=$?
  [[ -n "${ECHO_PID:-}" ]] && kill "$ECHO_PID" 2>/dev/null || true
  [[ -n "${SIMPLE_PID:-}" ]] && kill "$SIMPLE_PID" 2>/dev/null || true
  if [[ -n "$SOCAT_PID" ]] && ! $KEEP_SOCAT; then
    kill "$SOCAT_PID" 2>/dev/null || true
  fi
  rm -f "$SOCAT_LOG" 2>/dev/null || true
  exit $code
}
trap cleanup INT TERM EXIT

valid_char_dev() {
  [[ -n "$1" ]] && [[ -e "$1" ]] && [[ -c "$1" ]]
}

if [[ -z "$PORT_A" || -z "$PORT_B" ]] || ! valid_char_dev "$PORT_A" || ! valid_char_dev "$PORT_B"; then
  if ! command -v socat >/dev/null 2>&1; then
    err "socat not found. Install socat or provide --port-a/--port-b."
    exit 1
  fi
  log "Creating PTY pair with socat..."
  socat -d -d pty,raw,echo=0 pty,raw,echo=0 > "$SOCAT_LOG" 2>&1 &
  SOCAT_PID=$!
  sleep 1
  PORT_A=$(grep "PTY is" "$SOCAT_LOG" | sed -n '1p' | sed -n 's/.*PTY is \(\/dev\/[^ ]*\).*/\1/p')
  PORT_B=$(grep "PTY is" "$SOCAT_LOG" | sed -n '2p' | sed -n 's/.*PTY is \(\/dev\/[^ ]*\).*/\1/p')
  if [[ -z "$PORT_A" || -z "$PORT_B" ]]; then
    err "Failed to determine PTYs from socat output. See $SOCAT_LOG"
    exit 1
  fi
  log "Using PTYs: $PORT_A <-> $PORT_B"
else
  log "Using provided ports: $PORT_A (A), $PORT_B (B)"
fi

if [[ ! -x "$BUILD_DIR/examples/echo_example" || ! -x "$BUILD_DIR/examples/simple_example" ]]; then
  err "Example binaries not found. Build with --no-build omitted or run cmake build manually."
  exit 1
fi

log "Starting echo_example on $PORT_A @ $BAUD"
( "$BUILD_DIR/examples/echo_example" "$PORT_A" "$BAUD" 2>&1 | sed -e 's/^/[echo ] /' ) &
ECHO_PID=$!

sleep 0.2

log "Starting simple_example on $PORT_B @ $BAUD"
( "$BUILD_DIR/examples/simple_example" "$PORT_B" "$BAUD" 2>&1 | sed -e 's/^/[simple] /' ) &
SIMPLE_PID=$!

log "Examples running. Press Ctrl+C to stop."

# Wait for children; exit when either exits
wait -n "$ECHO_PID" "$SIMPLE_PID" || true
log "One example exited; stopping the other and cleaning up..."
