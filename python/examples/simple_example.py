#!/usr/bin/env python3
"""
Simple example demonstrating basic ThreadedSerial usage in Python.

This is the Python equivalent of examples/simple_example.cpp
"""

import signal
import sys
import time
from threaded_serial import ThreadedSerial, ThreadedSerialConfig


# Global flag for graceful shutdown
running = True


def signal_handler(signum, frame):
    global running
    running = False


def main():
    # Set up signal handlers for graceful shutdown
    signal.signal(signal.SIGINT, signal_handler)
    signal.signal(signal.SIGTERM, signal_handler)
    
    # Get port from command line or environment
    port = sys.argv[1] if len(sys.argv) > 1 else ""
    
    # Create configuration
    config = ThreadedSerialConfig()
    config.port = port  # If empty, will use SERIAL_PORT env var
    config.baud_rate = 115200
    config.rx_buffer_size = 4096
    config.tx_buffer_size = 4096
    
    # Create serial port
    serial = ThreadedSerial(config)
    
    # Set up callbacks
    def on_data_received(data: bytes):
        hex_str = " ".join(f"{b:02x}" for b in data[:32])
        suffix = "..." if len(data) > 32 else ""
        print(f"Received {len(data)} bytes: {hex_str}{suffix}")
    
    def on_rx_overflow(dropped: int):
        print(f"RX overflow: {dropped} bytes dropped", file=sys.stderr)
    
    def on_tx_overflow(dropped: int):
        print(f"TX overflow: {dropped} bytes dropped", file=sys.stderr)
    
    def on_connection_state(connected: bool, error: str):
        if connected:
            print("Serial port connected")
        else:
            msg = f"Serial port disconnected: {error}" if error else "Serial port disconnected"
            print(msg)
    
    serial.set_data_received_callback(on_data_received)
    serial.set_rx_overflow_callback(on_rx_overflow)
    serial.set_tx_overflow_callback(on_tx_overflow)
    serial.set_connection_state_callback(on_connection_state)
    
    # Start serial port
    print(f"Starting serial port on {serial.get_port()} at {serial.get_baud_rate()} baud...")
    
    if not serial.start():
        status = serial.get_status()
        print(f"Failed to start serial port: {status.last_error}", file=sys.stderr)
        return 1
    
    print("Serial port started. Press Ctrl+C to exit.")
    print("Sending 'Hello' every second...")
    
    # Main loop
    while running:
        # Send a test message
        serial.write(b"Hello\n")
        
        # Print status
        status = serial.get_status()
        print(f"Status: RX={status.bytes_received} TX={status.bytes_transmitted} "
              f"RX_buf={status.rx_buffer_used} TX_buf={status.tx_buffer_used}")
        
        time.sleep(1)
    
    print("Shutting down...")
    serial.stop()
    
    # Print final stats
    status = serial.get_status()
    print(f"\nFinal stats:")
    print(f"  Total bytes received: {status.bytes_received}")
    print(f"  Total bytes transmitted: {status.bytes_transmitted}")
    print(f"  Bytes dropped RX: {status.bytes_dropped_rx}")
    print(f"  Bytes dropped TX: {status.bytes_dropped_tx}")
    
    return 0


if __name__ == "__main__":
    sys.exit(main())
