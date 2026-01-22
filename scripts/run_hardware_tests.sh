#!/bin/bash
#
# Hardware Test Script for threaded_serial library
# Tests using two FTDI-TTL USB converters in loopback configuration
#
# Wiring:
#   TX(A) -> RX(B)
#   TX(B) -> RX(A)
#   GND   -> GND
#
# Usage:
#   ./scripts/run_hardware_tests.sh                              # Auto-detect
#   ./scripts/run_hardware_tests.sh /dev/ttyUSB0 /dev/ttyUSB1   # Specify ports
#   ./scripts/run_hardware_tests.sh --list                       # List devices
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

log_info() { echo -e "${BLUE}[INFO]${NC} $1"; }
log_success() { echo -e "${GREEN}[PASS]${NC} $1"; }
log_warn() { echo -e "${YELLOW}[WARN]${NC} $1"; }
log_error() { echo -e "${RED}[FAIL]${NC} $1"; }

# Find serial devices - returns newline-separated list
find_devices() {
    local found=""
    # macOS FTDI devices
    for dev in /dev/tty.usbserial-*; do
        [ -e "$dev" ] && found="${found}${dev}\n"
    done
    # Linux USB serial devices
    for dev in /dev/ttyUSB*; do
        [ -e "$dev" ] && found="${found}${dev}\n"
    done
    for dev in /dev/ttyACM*; do
        [ -e "$dev" ] && found="${found}${dev}\n"
    done
    echo -e "$found" | grep -v '^$' | sort -u
}

list_devices() {
    echo ""
    echo -e "${CYAN}=== Available Serial Devices ===${NC}"
    echo ""
    
    local devices
    devices=$(find_devices)
    
    if [ -z "$devices" ]; then
        log_warn "No USB serial devices found"
        echo "Make sure your FTDI-TTL adapters are connected."
        return 1
    fi
    
    echo "$devices" | while read -r dev; do
        [ -n "$dev" ] && echo "  $dev"
    done
    echo ""
}

build_if_needed() {
    if [ ! -f "$BUILD_DIR/tests/hardware_serial_test" ] || [ ! -f "$BUILD_DIR/examples/ftdi_example" ]; then
        log_info "Building test binaries..."
        
        if [ ! -d "$BUILD_DIR" ]; then
            mkdir -p "$BUILD_DIR"
        fi
        
        cd "$BUILD_DIR"
        cmake "$PROJECT_ROOT" -DBUILD_TESTS=ON -DBUILD_EXAMPLES=ON
        
        local ncpu
        ncpu=$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)
        cmake --build . --target hardware_serial_test ftdi_example -j"$ncpu"

        cd "$PROJECT_ROOT"
        log_success "Build complete"
    fi
}

run_gtest() {
    local port_a="$1"
    local port_b="$2"
    
    echo ""
    echo -e "${CYAN}=== Running GTest Hardware Tests ===${NC}"
    echo ""
    
    export FTDI_PORT_A="$port_a"
    export FTDI_PORT_B="$port_b"
    
    log_info "Port A: $port_a"
    log_info "Port B: $port_b"
    echo ""
    
    "$BUILD_DIR/tests/hardware_serial_test" --gtest_color=yes
    local result=$?
    
    unset FTDI_PORT_A FTDI_PORT_B
    
    return $result
}

run_example() {
    local port_a="$1"
    local port_b="$2"
    local baud="${3:-115200}"
    
    echo ""
    echo -e "${CYAN}=== Running Interactive FTDI Example ===${NC}"
    echo ""
    
    "$BUILD_DIR/examples/ftdi_example" "$port_a" "$port_b" "$baud"
}

print_wiring_diagram() {
    echo ""
    echo -e "${YELLOW}=== Required Wiring (Crossover) ===${NC}"
    echo ""
    echo "   FTDI Adapter A          FTDI Adapter B"
    echo "   +-----------+           +-----------+"
    echo "   |   TX  o---|-----------|---o RX    |"
    echo "   |   RX  o---|-----------|---o TX    |"
    echo "   |  GND  o---|-----------|---o GND   |"
    echo "   |  VCC      |           |      VCC  |"
    echo "   +-----------+           +-----------+"
    echo ""
    echo "   Note: Do NOT connect VCC between adapters!"
    echo ""
}

usage() {
    echo "Usage: $0 [OPTIONS] [PORT_A] [PORT_B]"
    echo ""
    echo "Options:"
    echo "  --list, -l      List available serial devices"
    echo "  --gtest, -g     Run only GTest suite"
    echo "  --example, -e   Run only interactive example"
    echo "  --baud RATE     Set baud rate (default: 115200)"
    echo "  --help, -h      Show this help"
    echo ""
    echo "Examples:"
    echo "  $0                                    # Auto-detect and run all"
    echo "  $0 /dev/ttyUSB0 /dev/ttyUSB1         # Specify ports"
    echo "  $0 --gtest /dev/ttyUSB0 /dev/ttyUSB1 # GTest only"
    echo "  $0 --list                            # Show devices"
    echo ""
}

# Main
main() {
    local port_a=""
    local port_b=""
    local baud="115200"
    local run_gtest_flag=1
    local run_example_flag=1
    
    # Parse arguments
    while [ $# -gt 0 ]; do
        case $1 in
            --list|-l)
                list_devices
                exit 0
                ;;
            --gtest|-g)
                run_example_flag=0
                shift
                ;;
            --example|-e)
                run_gtest_flag=0
                shift
                ;;
            --baud)
                baud="$2"
                shift 2
                ;;
            --help|-h)
                usage
                exit 0
                ;;
            -*)
                log_error "Unknown option: $1"
                usage
                exit 1
                ;;
            *)
                if [ -z "$port_a" ]; then
                    port_a="$1"
                elif [ -z "$port_b" ]; then
                    port_b="$1"
                fi
                shift
                ;;
        esac
    done
    
    # Auto-detect if ports not specified
    if [ -z "$port_a" ] || [ -z "$port_b" ]; then
        log_info "Auto-detecting serial devices..."
        local devices
        devices=$(find_devices)
        
        local count
        count=$(echo "$devices" | grep -c . 2>/dev/null || echo 0)
        
        if [ "$count" -lt 2 ]; then
            log_error "Need at least 2 USB serial devices connected (found: $count)"
            echo ""
            list_devices
            print_wiring_diagram
            exit 1
        fi
        
        port_a=$(echo "$devices" | sed -n '1p')
        port_b=$(echo "$devices" | sed -n '2p')
        log_info "Auto-detected: $port_a and $port_b"
    fi
    
    # Verify devices exist
    if [ ! -e "$port_a" ]; then
        log_error "Port A not found: $port_a"
        exit 1
    fi
    if [ ! -e "$port_b" ]; then
        log_error "Port B not found: $port_b"
        exit 1
    fi
    
    print_wiring_diagram
    
    # Build
    build_if_needed
    
    local overall_result=0
    
    # Run tests
    if [ $run_gtest_flag -eq 1 ]; then
        if ! run_gtest "$port_a" "$port_b"; then
            overall_result=1
        fi
    fi
    
    if [ $run_example_flag -eq 1 ]; then
        if ! run_example "$port_a" "$port_b" "$baud"; then
            overall_result=1
        fi
    fi
    
    echo ""
    if [ $overall_result -eq 0 ]; then
        log_success "All hardware tests completed successfully!"
    else
        log_error "Some tests failed"
    fi
    
    exit $overall_result
}

main "$@"
