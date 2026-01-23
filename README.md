# threaded_serial

Low-latency serial library for POSIX systems. Dedicated read/write threads with ring buffers. Callback-driven or polling-based data reception, connection state notifications and overflow detection. 

## Quick Start

### Option 1: Callback Mode (Recommended for Real-Time)

Data is delivered directly to your callback, bypassing the internal buffer:

```cpp
#include <threaded_serial/threaded_serial.hpp>

threaded_serial::ThreadedSerialConfig config;
config.port = "/dev/ttyUSB0";
config.baud_rate = 115200;
config.data_received_callback = [](const uint8_t* data, size_t len) {
    // Data delivered directly here - no buffering delay
    // Called from read thread - keep processing fast & thread-safe
    process_data(data, len);
};

threaded_serial::ThreadedSerial serial(config);
serial.start();
serial.write("Hello\n");
```

### Option 2: Polling Mode

Data is buffered internally; retrieve with `read()`:

```cpp
threaded_serial::ThreadedSerialConfig config;
config.port = "/dev/ttyUSB0";
config.baud_rate = 115200;
// No callback set - data goes to internal ring buffer

threaded_serial::ThreadedSerial serial(config);
serial.start();
serial.write("Hello\n");

// Poll for data
std::vector<uint8_t> data = serial.read();
if (!data.empty()) {
    process_data(data.data(), data.size());
}
```

> **Important**: Callback mode and polling mode are **mutually exclusive**. When a callback is set, data goes directly to the callback and `read()` returns nothing. When no callback is set, data accumulates in the ring buffer for `read()` to retrieve.

### Auto-Reconnect Handling

Monitor connection state and handle disconnects:

```cpp
config.connection_state_callback = [](bool connected, const std::string& error) {
    if (connected) {
        printf("Connected!\n");
    } else {
        printf("Disconnected: %s\n", error.c_str());
        // Trigger reconnect logic, alert user, etc.
    }
};

threaded_serial::ThreadedSerial serial(config);
serial.start();
```

### Blocking Writes (Prevents Tx Overflow)

```cpp
config.block_on_tx_full = true;       // Wait for buffer space instead of dropping
config.tx_block_timeout_ms = 1000;    // Timeout in ms (0 = wait forever)
```

## Build

```bash
mkdir build && cd build
cmake .. -DBUILD_EXAMPLES=ON -DBUILD_TESTS=ON
make -j
```

## Testing

```bash
# Unit tests (no hardware needed)
cd build
ctest --output-on-failure

cd ..
./scripts/run_full_tests.sh

# Virtual serial tests (requires socat)
./scripts/run_virtual_tests.sh

# Hardware tests (requires 2x FTDI-TTL USB adapters)
./scripts/run_hardware_tests.sh
```

Run `./scripts/<script>.sh --help` for options.

## Examples

```bash
# Run examples simple_example and echo_example with virtual serial ports
./scripts/run_examples.sh

# Or with real hardware
./build/examples/simple_example /dev/ttyUSB0 115200
./build/examples/echo_example /dev/ttyUSB0 115200
./build/examples/ftdi_example /dev/ttyUSB0 /dev/ttyUSB1

# Create virtual serial ports with socat
 socat -d -d pty,raw,echo=0 pty,raw,echo=0
```

## API

### Configuration

| Option | Default | Description |
|--------|---------|-------------|
| `port` | `""` | Serial port path (falls back to `SERIAL_PORT` env var) |
| `baud_rate` | `115200` | Baud rate |
| `rx_buffer_size` | `4096` | Receive buffer size in bytes |
| `tx_buffer_size` | `4096` | Transmit buffer size in bytes |
| `block_on_tx_full` | `false` | Wait for space instead of dropping data |
| `tx_block_timeout_ms` | `0` | Blocking write timeout (0 = forever) |
| `read_poll_interval_us` | `100` | Read thread polling interval |
| `write_poll_interval_us` | `100` | Write thread idle sleep |

### Methods

| Method | Description |
|--------|-------------|
| `start()` | Open port and start threads |
| `stop()` | Stop threads and close port |
| `write(data)` | Queue data (non-blocking by default) |
| `read(max)` or `read()` | Read from RX buffer (polling mode only) |
| `get_status()` | Get connection status & stats |
| `flush(timeout)` | Wait for TX buffer to empty |


### Callbacks

- `data_received_callback(const uint8_t* data, size_t len)` - called on the read thread; keep it fast. **When set, data bypasses the ring buffer.**
- `connection_state_callback(bool connected, const std::string& error)` - notified on connect/disconnect
- `rx_overflow_callback(size_t bytes_dropped)` / `tx_overflow_callback(size_t bytes_dropped)` - buffer overflow notifications (polling mode only for RX)

## CMake Integration

```cmake
include(FetchContent)
FetchContent_Declare(threaded_serial
  GIT_REPOSITORY https://github.com/vinn-ie/threaded_serial.git
  GIT_TAG main)
FetchContent_MakeAvailable(threaded_serial)
target_link_libraries(your_target PRIVATE threaded_serial)
```

## Python Bindings

Full Python bindings are available with identical API:

```python
from threaded_serial import ThreadedSerial, ThreadedSerialConfig

config = ThreadedSerialConfig.simple("/dev/ttyUSB0", 115200)

with ThreadedSerial(config) as serial:
    serial.set_data_received_callback(lambda data: print(f"Received: {data}"))
    serial.write(b"Hello\n")
```

### Install Python Bindings

```bash
cd python
pip install pybind11
pip install .
```

### Run Python Examples

```bash
cd python
./scripts/run_python_examples.sh                      # Run simple_example.py with virtual ports
./scripts/run_python_examples.sh echo_example.py      # Run echo example
./scripts/run_python_examples.sh --list               # List available examples
```

### Run Python Tests

```bash
cd python
./scripts/run_python_tests.sh -v
```

See [python/README.md](python/README.md) for complete Python documentation.

## Dependencies

- **wjwwood/serial**: Fetched automatically (pinned commit), built without catkin
- **GoogleTest**: For tests only (fetched automatically)
- **pybind11**: For Python bindings only


