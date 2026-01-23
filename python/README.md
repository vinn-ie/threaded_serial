# ThreadedSerial Python Bindings

Python bindings for the [ThreadedSerial](../README.md) C++ library. See main README for full documentation.

## Installation

```bash
cd python
pip install pybind11
pip install .
```

## Quick Start

### Option 1: Callback Mode

Data is delivered directly to your callback, bypassing the internal buffer:

```python
from threaded_serial import ThreadedSerial, ThreadedSerialConfig
import threading

lock = threading.Lock()
config = ThreadedSerialConfig.simple("/dev/ttyUSB0", 115200)

def on_data(data: bytes):
    # Handle received data in thread-safe manner
    with lock:
        print(f"RX: {data}")

serial = ThreadedSerial(config)
serial.start()
serial.set_data_received_callback(on_data)
serial.write(b"Hello\n")
```

### Option 2: Polling Mode

Data is buffered internally; retrieve with `read()`:

```python
from threaded_serial import ThreadedSerial, ThreadedSerialConfig

config = ThreadedSerialConfig.simple("/dev/ttyUSB0", 115200)
# No callback set - data goes to internal ring buffer

serial = ThreadedSerial(config)
serial.start()
serial.write(b"Hello\n")

# Poll for data
data = serial.read()
if data:
    print(f"RX: {data}")
```

> **Important**: Callback mode and polling mode are **mutually exclusive**. When a callback is set, data goes directly to the callback and `read()` returns nothing. When no callback is set, data accumulates in the ring buffer for `read()` to retrieve.

## Testing

```bash
# Run tests with virtual serial ports (requires socat)
./scripts/run_python_tests.sh -v

# Run examples
./scripts/run_python_examples.sh --list
./scripts/run_python_examples.sh simple_example.py
```

## Requirements

- Python 3.8+, CMake 3.16+, C++17 compiler, pybind11
- socat (for virtual serial port testing)
