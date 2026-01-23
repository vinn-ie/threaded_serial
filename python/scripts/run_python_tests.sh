#!/bin/bash
#
# Run Python tests with virtual serial ports using socat
#
# Usage:
#   ./run_python_tests.sh           # Run all tests with auto PTY
#   ./run_python_tests.sh -v        # Run with verbose output
#   ./run_python_tests.sh -k test_  # Run specific tests
#

set -e

# Colors
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PYTHON_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

SOCAT_PID=""

log_info() { echo -e "${BLUE}[INFO]${NC} $1"; }
log_success() { echo -e "${GREEN}[OK]${NC} $1"; }
log_error() { echo -e "${RED}[ERROR]${NC} $1"; }

cleanup() {
    if [[ -n "$SOCAT_PID" ]] && kill -0 "$SOCAT_PID" 2>/dev/null; then
        log_info "Stopping socat (PID: $SOCAT_PID)..."
        kill "$SOCAT_PID" 2>/dev/null || true
        wait "$SOCAT_PID" 2>/dev/null || true
    fi
    rm -f /tmp/virtual_port_a /tmp/virtual_port_b 2>/dev/null || true
}

check_socat() {
    if ! command -v socat &>/dev/null; then
        log_error "socat is not installed"
        echo "Install with:"
        echo "  macOS:  brew install socat"
        echo "  Ubuntu: sudo apt-get install socat"
        exit 1
    fi
}

start_socat() {
    log_info "Starting socat to create virtual serial port pair..."
    
    # Start socat with PTY pair
    socat -d -d pty,raw,echo=0,link=/tmp/virtual_port_a pty,raw,echo=0,link=/tmp/virtual_port_b 2>/dev/null &
    SOCAT_PID=$!
    
    # Wait for socat to create ports
    local retries=20
    while [[ $retries -gt 0 ]]; do
        if [[ -e /tmp/virtual_port_a ]] && [[ -e /tmp/virtual_port_b ]]; then
            break
        fi
        sleep 0.1
        ((retries--))
    done
    
    if [[ ! -e /tmp/virtual_port_a ]] || [[ ! -e /tmp/virtual_port_b ]]; then
        log_error "Failed to create virtual serial ports"
        exit 1
    fi
    
    # Resolve symlinks
    export VIRTUAL_PORT_A=$(readlink -f /tmp/virtual_port_a 2>/dev/null || realpath /tmp/virtual_port_a)
    export VIRTUAL_PORT_B=$(readlink -f /tmp/virtual_port_b 2>/dev/null || realpath /tmp/virtual_port_b)
    
    log_success "Virtual serial ports created:"
    echo "  VIRTUAL_PORT_A: $VIRTUAL_PORT_A"
    echo "  VIRTUAL_PORT_B: $VIRTUAL_PORT_B"
    echo ""
}

trap cleanup EXIT INT TERM

check_socat
start_socat

# Activate venv if it exists
if [[ -f "$PYTHON_DIR/.venv/bin/activate" ]]; then
    source "$PYTHON_DIR/.venv/bin/activate"
fi

# Add python directory to PYTHONPATH
export PYTHONPATH="$PYTHON_DIR:$PYTHONPATH"

# Run pytest with all arguments passed through
log_info "Running pytest..."
echo ""

cd "$PYTHON_DIR"
pytest tests/test_threaded_serial.py "$@"
