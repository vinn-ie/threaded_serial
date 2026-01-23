"""
ThreadedSerial - Python bindings for threaded serial port communication

This module provides Python bindings for the ThreadedSerial C++ library,
offering high-performance serial communication with dedicated read and write threads.

Example:
    >>> from threaded_serial import ThreadedSerial, ThreadedSerialConfig
    >>>
    >>> # Create configuration
    >>> config = ThreadedSerialConfig()
    >>> config.port = "/dev/ttyUSB0"
    >>> config.baud_rate = 115200
    >>>
    >>> # Create and start serial port
    >>> serial = ThreadedSerial(config)
    >>> serial.set_data_received_callback(lambda data: print(f"Received: {data}"))
    >>> serial.start()
    >>>
    >>> # Write data
    >>> serial.write(b"Hello\\n")
    >>>
    >>> # Read data
    >>> data = serial.read()
    >>>
    >>> # Stop when done
    >>> serial.stop()

Using context manager:
    >>> with ThreadedSerial(config) as serial:
    ...     serial.write(b"Hello\\n")
    ...     data = serial.read()
"""

from ._threaded_serial import (
    # Main class
    ThreadedSerial,
    
    # Configuration
    ThreadedSerialConfig,
    
    # Enums
    Parity,
    StopBits,
    FlowControl,
    
    # Status types
    ThreadedSerialStatus,
    CallbackMetrics,
    
    # Constants
    ENV_SERIAL_PORT,
)

__version__ = "1.0.0"
__all__ = [
    "ThreadedSerial",
    "ThreadedSerialConfig",
    "Parity",
    "StopBits",
    "FlowControl",
    "ThreadedSerialStatus",
    "CallbackMetrics",
    "ENV_SERIAL_PORT",
]
