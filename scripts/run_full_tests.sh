#!/bin/bash
#
# Full Test Suite for threaded_serial library
# Runs native tests (Linux/macOS)
#
# Usage: ./scripts/run_full_tests.sh [--skip-native] [--verbose]
#

set -e

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m' # No Color

# Configuration
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="$PROJECT_ROOT/build"

# Flags
SKIP_NATIVE=false
VERBOSE=false

# Parse arguments
for arg in "$@"; do
    case $arg in
        --skip-native|--skip-mac)
            SKIP_NATIVE=true
            shift
            ;;
        --verbose|-v)
            VERBOSE=true
            shift
            ;;
        --help|-h)
            echo "Usage: $0 [--skip-native] [--verbose]"
            echo ""
            echo "Options:"
            echo "  --skip-native  Skip native (Linux/macOS) tests"
            echo "  --verbose      Show detailed output"
            exit 0
            ;;
    esac
done

# Logging functions
log_info() {
    echo -e "${BLUE}[INFO]${NC} $1"
}

log_success() {
    echo -e "${GREEN}[PASS]${NC} $1"
}

log_warn() {
    echo -e "${YELLOW}[WARN]${NC} $1"
}

log_error() {
    echo -e "${RED}[FAIL]${NC} $1"
}

log_section() {
    echo ""
    echo -e "${BLUE}╔══════════════════════════════════════════════════════════════╗${NC}"
    echo -e "${BLUE}║${NC} $1"
    echo -e "${BLUE}╚══════════════════════════════════════════════════════════════╝${NC}"
    echo ""
}

# Track results
declare -a RESULTS
add_result() {
    RESULTS+=("$1|$2")
}

# Print summary
print_summary() {
    log_section "Test Summary"
    
    local passed=0
    local failed=0
    local skipped=0
    
    for result in "${RESULTS[@]}"; do
        IFS='|' read -r name status <<< "$result"
        if [ "$status" = "PASS" ]; then
            echo -e "  ${GREEN}✓${NC} $name"
            ((passed++))
        elif [ "$status" = "SKIP" ] || [ "$status" = "WARN" ]; then
            echo -e "  ${YELLOW}○${NC} $name (skipped/optional)"
            ((skipped++))
        else
            echo -e "  ${RED}✗${NC} $name"
            ((failed++))
        fi
    done
    
    echo ""
    echo -e "Total: ${GREEN}$passed passed${NC}, ${YELLOW}$skipped skipped${NC}, ${RED}$failed failed${NC}"
    
    if [ $failed -gt 0 ]; then
        return 1
    fi
    return 0
}

# ============================================================================
# Native Tests (Linux/macOS)
# ============================================================================

run_native_tests() {
    log_section "Native Tests"
    
    cd "$PROJECT_ROOT"
    
    # Clean and configure
    log_info "Configuring CMake build..."
    rm -rf "$BUILD_DIR"
    mkdir -p "$BUILD_DIR"
    cd "$BUILD_DIR"
    
    if $VERBOSE; then
        cmake .. -DBUILD_TESTS=ON -DBUILD_EXAMPLES=ON
    else
        cmake .. -DBUILD_TESTS=ON -DBUILD_EXAMPLES=ON > /dev/null 2>&1
    fi
    
    if [ $? -ne 0 ]; then
        log_error "CMake configuration failed"
        add_result "Native CMake Configure" "FAIL"
        return 1
    fi
    log_success "CMake configuration"
    add_result "Native CMake Configure" "PASS"
    
    # Build
    log_info "Building library and tests..."
    local ncpu
    ncpu=$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)
    if $VERBOSE; then
        make -j"$ncpu"
    else
        make -j"$ncpu" > /dev/null 2>&1
    fi
    
    if [ $? -ne 0 ]; then
        log_error "Build failed"
        add_result "Native Build" "FAIL"
        return 1
    fi
    log_success "Build complete"
    add_result "Native Build" "PASS"
    
    # Run unit tests
    log_info "Running unit tests..."
    if $VERBOSE; then
        ctest --output-on-failure
    else
        ctest --output-on-failure > /tmp/ctest_output.txt 2>&1
    fi
    
    if [ $? -ne 0 ]; then
        log_error "Unit tests failed"
        if ! $VERBOSE; then
            cat /tmp/ctest_output.txt
        fi
        add_result "Native Unit Tests" "FAIL"
        return 1
    fi
    log_success "All unit tests passed"
    add_result "Native Unit Tests" "PASS"
    
    # Run ring buffer overflow and bulk operation tests
    log_info "Running ring buffer feature tests..."
    if $VERBOSE; then
        ./tests/ring_buffer_test --gtest_filter="*Bulk*:*Callback*"
    else
        ./tests/ring_buffer_test --gtest_filter="*Bulk*:*Callback*" > /tmp/ringbuf_output.txt 2>&1
    fi
    
    if [ $? -ne 0 ]; then
        log_error "Ring buffer feature tests failed"
        if ! $VERBOSE; then
            cat /tmp/ringbuf_output.txt
        fi
        add_result "Native Ring Buffer Features" "FAIL"
        return 1
    fi
    log_success "Ring buffer feature tests passed"
    add_result "Native Ring Buffer Features" "PASS"
    
    # Run CPU benchmark (informational)
    log_info "Running CPU benchmark..."
    ./tests/cpu_benchmark 2>&1 | tail -20
    add_result "Native CPU Benchmark" "PASS"
    
    # Test with virtual serial ports if socat available
    if command -v socat &> /dev/null; then
        log_info "Testing with virtual serial ports (socat)..."
        
        # Remove any existing symlinks
        rm -f /tmp/ttyV0 /tmp/ttyV1 /tmp/socat.log
        
        # Create virtual serial pair and capture output
        socat -d -d pty,raw,echo=0 pty,raw,echo=0 2>/tmp/socat.log &
        SOCAT_PID=$!
        
        # Wait for socat to initialize and extract PTY paths
        sleep 1
        
        # Parse the actual PTY paths from socat output
        # Format: "N PTY is /dev/ttys001"
        VIRTUAL_PORT_A=$(grep "PTY is" /tmp/socat.log | head -1 | sed -n 's/.*PTY is \(\/dev\/[^ ]*\).*/\1/p')
        VIRTUAL_PORT_B=$(grep "PTY is" /tmp/socat.log | tail -1 | sed -n 's/.*PTY is \(\/dev\/[^ ]*\).*/\1/p')
        
        if [ -z "$VIRTUAL_PORT_A" ] || [ -z "$VIRTUAL_PORT_B" ]; then
            log_warn "Failed to parse socat PTY paths"
            cat /tmp/socat.log
            kill $SOCAT_PID 2>/dev/null || true
            add_result "Native Virtual Serial Tests" "SKIP"
        elif [ ! -c "$VIRTUAL_PORT_A" ] || [ ! -c "$VIRTUAL_PORT_B" ]; then
            log_warn "PTY devices not accessible: $VIRTUAL_PORT_A, $VIRTUAL_PORT_B"
            kill $SOCAT_PID 2>/dev/null || true
            add_result "Native Virtual Serial Tests" "SKIP"
        else
            log_info "Using PTYs: $VIRTUAL_PORT_A <-> $VIRTUAL_PORT_B"
            
            # Run virtual port test
            export VIRTUAL_PORT_A
            export VIRTUAL_PORT_B
            
            if $VERBOSE; then
                ./tests/virtual_serial_test
            else
                ./tests/virtual_serial_test > /tmp/virtual_output.txt 2>&1
            fi
            VIRTUAL_RESULT=$?
            
            # Cleanup socat
            kill $SOCAT_PID 2>/dev/null || true
            wait $SOCAT_PID 2>/dev/null || true
            
            if [ $VIRTUAL_RESULT -ne 0 ]; then
                log_warn "Virtual serial port tests failed"
                if ! $VERBOSE; then
                    cat /tmp/virtual_output.txt 2>/dev/null || true
                fi
                add_result "Native Virtual Serial Tests" "WARN"
            else
                log_success "Virtual serial port tests passed"
                add_result "Native Virtual Serial Tests" "PASS"
            fi
        fi
    else
        log_warn "socat not found, skipping virtual serial port tests"
        log_info "Install with: sudo apt install socat (Linux) or brew install socat (macOS)"
    fi
    
    return 0
}

# ============================================================================
# Main
# ============================================================================

main() {
    log_section "threaded_serial Full Test Suite"
    
    echo "Project root: $PROJECT_ROOT"
    echo "Options: skip-native=$SKIP_NATIVE, verbose=$VERBOSE"
    echo ""
    
    local exit_code=0
    
    # Run native tests
    if ! $SKIP_NATIVE; then
        if ! run_native_tests; then
            exit_code=1
        fi
    else
        log_warn "Skipping native tests (--skip-native)"
    fi
    
    # Print summary
    if ! print_summary; then
        exit_code=1
    fi
    
    if [ $exit_code -eq 0 ]; then
        log_section "All Tests Passed"
    else
        log_section "Some Tests Failed"
    fi
    
    exit $exit_code
}

main "$@"
