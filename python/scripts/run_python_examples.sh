#!/bin/bash
#
# Run Python examples with virtual serial ports using socat
#
# Usage:
#   ./run_python_examples.sh                    # Auto-create PTY pair
#   ./run_python_examples.sh simple_example.py  # Run specific example
#   ./run_python_examples.sh --help             # Show help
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
PYTHON_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
EXAMPLES_DIR="$PYTHON_DIR/examples"

SOCAT_PID=""
PORT_A=""
PORT_B=""

log_info() { echo -e "${BLUE}[INFO]${NC} $1"; }
log_success() { echo -e "${GREEN}[OK]${NC} $1"; }
log_warn() { echo -e "${YELLOW}[WARN]${NC} $1"; }
log_error() { echo -e "${RED}[ERROR]${NC} $1"; }

usage() {
    cat <<EOF
Usage: $(basename "$0") [options] [example_name.py]

Run Python examples with virtual serial ports created via socat.

Options:
  -h, --help          Show this help message
  --keep-socat        Don't terminate socat on exit (for debugging)
  --port-a PORT       Use specific port for PORT_A
  --port-b PORT       Use specific port for PORT_B
  --list              List available examples

Examples:
  $(basename "$0")                          # Run simple_example.py with auto PTY
  $(basename "$0") echo_example.py          # Run echo example
  $(basename "$0") --list                   # List examples
  $(basename "$0") --port-a /dev/ttys001 --port-b /dev/ttys002 simple_example.py

Environment Variables:
  VIRTUAL_PORT_A      Port A device path (overridden by --port-a)
  VIRTUAL_PORT_B      Port B device path (overridden by --port-b)
  PYTHONPATH          Python module search path (auto-set if needed)
EOF
}

cleanup() {
    if [[ -n "$SOCAT_PID" ]] && kill -0 "$SOCAT_PID" 2>/dev/null; then
        log_info "Stopping socat (PID: $SOCAT_PID)..."
        kill "$SOCAT_PID" 2>/dev/null || true
        wait "$SOCAT_PID" 2>/dev/null || true
    fi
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
    
    # Create temporary file for socat output
    local socat_output
    socat_output=$(mktemp)
    
    # Start socat with PTY pair
    socat -d -d pty,raw,echo=0,link=/tmp/virtual_port_a pty,raw,echo=0,link=/tmp/virtual_port_b 2>"$socat_output" &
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
        cat "$socat_output"
        rm -f "$socat_output"
        exit 1
    fi
    
    # Resolve symlinks to actual PTY devices
    PORT_A=$(readlink -f /tmp/virtual_port_a 2>/dev/null || realpath /tmp/virtual_port_a)
    PORT_B=$(readlink -f /tmp/virtual_port_b 2>/dev/null || realpath /tmp/virtual_port_b)
    
    rm -f "$socat_output"
    
    log_success "Virtual serial ports created:"
    echo -e "  ${CYAN}PORT_A${NC}: $PORT_A"
    echo -e "  ${CYAN}PORT_B${NC}: $PORT_B"
}

list_examples() {
    log_info "Available Python examples:"
    for f in "$EXAMPLES_DIR"/*.py; do
        if [[ -f "$f" ]]; then
            basename "$f"
        fi
    done
}

run_example() {
    local example="$1"
    local example_path="$EXAMPLES_DIR/$example"
    
    if [[ ! -f "$example_path" ]]; then
        log_error "Example not found: $example"
        log_info "Use --list to see available examples"
        exit 1
    fi
    
    # Set up environment
    export VIRTUAL_PORT_A="$PORT_A"
    export VIRTUAL_PORT_B="$PORT_B"
    export SERIAL_PORT="$PORT_A"
    
    # Add python directory to PYTHONPATH if needed
    if [[ ":$PYTHONPATH:" != *":$PYTHON_DIR:"* ]]; then
        export PYTHONPATH="$PYTHON_DIR:$PYTHONPATH"
    fi
    
    log_info "Running: $example"
    echo -e "  Using port: ${CYAN}$PORT_A${NC}"
    echo ""
    
    # Activate venv if it exists
    if [[ -f "$PYTHON_DIR/.venv/bin/activate" ]]; then
        source "$PYTHON_DIR/.venv/bin/activate"
    fi
    
    # Run the example
    python "$example_path" "$PORT_A"
}

# Parse arguments
KEEP_SOCAT=false
EXAMPLE="simple_example.py"
CUSTOM_PORT_A=""
CUSTOM_PORT_B=""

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
        --port-a)
            CUSTOM_PORT_A="$2"
            shift 2
            ;;
        --port-b)
            CUSTOM_PORT_B="$2"
            shift 2
            ;;
        --list)
            list_examples
            exit 0
            ;;
        *.py)
            EXAMPLE="$1"
            shift
            ;;
        *)
            log_error "Unknown option: $1"
            usage
            exit 1
            ;;
    esac
done

# Set up cleanup
if [[ "$KEEP_SOCAT" == "false" ]]; then
    trap cleanup EXIT INT TERM
fi

# Check for socat
check_socat

# Use custom ports or start socat
if [[ -n "$CUSTOM_PORT_A" ]] && [[ -n "$CUSTOM_PORT_B" ]]; then
    PORT_A="$CUSTOM_PORT_A"
    PORT_B="$CUSTOM_PORT_B"
    log_info "Using provided ports:"
    echo -e "  ${CYAN}PORT_A${NC}: $PORT_A"
    echo -e "  ${CYAN}PORT_B${NC}: $PORT_B"
elif [[ -n "$VIRTUAL_PORT_A" ]] && [[ -n "$VIRTUAL_PORT_B" ]]; then
    PORT_A="$VIRTUAL_PORT_A"
    PORT_B="$VIRTUAL_PORT_B"
    log_info "Using environment ports:"
    echo -e "  ${CYAN}PORT_A${NC}: $PORT_A"
    echo -e "  ${CYAN}PORT_B${NC}: $PORT_B"
else
    start_socat
fi

# Run the example
run_example "$EXAMPLE"
