#!/bin/bash
#
# Virtual Serial Test Script for threaded_serial library
# Creates a virtual serial pair using socat and runs virtual_serial_test
#
# Usage:
#   ./scripts/run_virtual_tests.sh                              # Auto-create PTY pair
#   ./scripts/run_virtual_tests.sh /dev/ttys001 /dev/ttys002   # Use existing ports
#   ./scripts/run_virtual_tests.sh --help                       # Show help
#

set -e

# Colors
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
CYAN='\033[0;36m'
NC='\033[0m'

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="$PROJECT_ROOT/build"

SOCAT_PID=""
PORT_A=""
PORT_B=""

log_info() { echo -e "${BLUE}[INFO]${NC} $1"; }
log_success() { echo -e "${GREEN}[PASS]${NC} $1"; }
log_warn() { echo -e "${YELLOW}[WARN]${NC} $1"; }
log_error() { echo -e "${RED}[FAIL]${NC} $1"; }

usage() {
    cat <<EOF
Usage: $(basename "$0") [options] [PORT_A PORT_B]

Run virtual serial tests using socat-created PTY pairs.

Options:
  -h, --help     Show this help message
  --keep-socat   Don't terminate socat on exit (for debugging)

Arguments:
  PORT_A PORT_B  Use existing PTY devices instead of creating new ones

Examples:
  $(basename "$0")                              # Auto-create PTY pair with socat
  $(basename "$0") /dev/ttys001 /dev/ttys002   # Use existing PTYs
EOF
}

cleanup() {
    local code=$?
    if [ -n "$SOCAT_PID" ]; then
        log_info "Stopping socat (PID: $SOCAT_PID)..."
        kill "$SOCAT_PID" 2>/dev/null || true
        wait "$SOCAT_PID" 2>/dev/null || true
    fi
    exit $code
}

trap cleanup EXIT INT TERM

check_socat() {
    if ! command -v socat &>/dev/null; then
        log_error "socat is not installed"
        echo ""
        echo "Install socat:"
        echo "  macOS:  brew install socat"
        echo "  Ubuntu: sudo apt install socat"
        echo "  Fedora: sudo dnf install socat"
        exit 1
    fi
}

build_if_needed() {
    if [ ! -f "$BUILD_DIR/tests/virtual_serial_test" ]; then
        log_info "Building virtual_serial_test..."
        
        mkdir -p "$BUILD_DIR"
        cd "$BUILD_DIR"
        cmake "$PROJECT_ROOT" -DBUILD_TESTS=ON
        
        local ncpu
        ncpu=$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)
        cmake --build . --target virtual_serial_test -j"$ncpu"
        
        cd "$PROJECT_ROOT"
        log_success "Build complete"
    fi
}

start_socat() {
    log_info "Creating virtual serial pair with socat..."
    
    local socat_log="/tmp/socat_virtual_$$.log"
    
    # Start socat in background, capture output to parse PTY paths
    socat -d -d pty,raw,echo=0 pty,raw,echo=0 2>"$socat_log" &
    SOCAT_PID=$!
    
    # Wait for socat to create the PTYs
    sleep 1
    
    if ! kill -0 "$SOCAT_PID" 2>/dev/null; then
        log_error "socat failed to start"
        cat "$socat_log"
        rm -f "$socat_log"
        exit 1
    fi
    
    # Parse PTY paths from socat output
    PORT_A=$(grep -o '/dev/[a-z/]*[0-9]*' "$socat_log" | head -1)
    PORT_B=$(grep -o '/dev/[a-z/]*[0-9]*' "$socat_log" | tail -1)
    
    rm -f "$socat_log"
    
    if [ -z "$PORT_A" ] || [ -z "$PORT_B" ]; then
        log_error "Failed to parse PTY paths from socat output"
        exit 1
    fi
    
    log_success "Virtual serial pair created:"
    echo "  PORT_A: $PORT_A"
    echo "  PORT_B: $PORT_B"
}

run_tests() {
    echo ""
    echo -e "${CYAN}=== Running Virtual Serial Tests ===${NC}"
    echo ""
    
    export VIRTUAL_PORT_A="$PORT_A"
    export VIRTUAL_PORT_B="$PORT_B"
    
    log_info "Using ports: $PORT_A <-> $PORT_B"
    echo ""
    
    if "$BUILD_DIR/tests/virtual_serial_test" --gtest_color=yes; then
        echo ""
        log_success "All virtual serial tests passed!"
        return 0
    else
        echo ""
        log_error "Some tests failed"
        return 1
    fi
}

# Parse arguments
KEEP_SOCAT=false
POSITIONAL=()

while [[ $# -gt 0 ]]; do
    case "$1" in
        -h|--help)
            usage
            exit 0
            ;;
        --keep-socat)
            KEEP_SOCAT=true
            shift
            ;;
        *)
            POSITIONAL+=("$1")
            shift
            ;;
    esac
done

# Check if ports were provided
if [ ${#POSITIONAL[@]} -ge 2 ]; then
    PORT_A="${POSITIONAL[0]}"
    PORT_B="${POSITIONAL[1]}"
    
    if [ ! -e "$PORT_A" ]; then
        log_error "Port not found: $PORT_A"
        exit 1
    fi
    if [ ! -e "$PORT_B" ]; then
        log_error "Port not found: $PORT_B"
        exit 1
    fi
    
    log_info "Using provided ports: $PORT_A <-> $PORT_B"
elif [ ${#POSITIONAL[@]} -eq 1 ]; then
    log_error "Both PORT_A and PORT_B must be provided, or neither"
    usage
    exit 1
fi

# Main execution
echo ""
echo -e "${CYAN}╔══════════════════════════════════════════════════════════════╗${NC}"
echo -e "${CYAN}║${NC}     Virtual Serial Tests for threaded_serial"
echo -e "${CYAN}╚══════════════════════════════════════════════════════════════╝${NC}"
echo ""

build_if_needed

if [ -z "$PORT_A" ]; then
    check_socat
    start_socat
fi

run_tests
exit_code=$?

if $KEEP_SOCAT && [ -n "$SOCAT_PID" ]; then
    log_info "Keeping socat running (PID: $SOCAT_PID)"
    log_info "Ports: VIRTUAL_PORT_A=$PORT_A VIRTUAL_PORT_B=$PORT_B"
    SOCAT_PID=""  # Prevent cleanup from killing it
fi

exit $exit_code
