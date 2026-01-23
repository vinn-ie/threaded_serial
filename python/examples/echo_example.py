#!/usr/bin/env python3
"""
Echo example demonstrating ThreadedSerial as an echo server.

This is the Python equivalent of examples/echo_example.cpp
"""

import signal
import sys
import time
from threaded_serial import ThreadedSerial, ThreadedSerialConfig


running = True


def signal_handler(signum, frame):
    global running
    running = False


def main():
    signal.signal(signal.SIGINT, signal_handler)
    signal.signal(signal.SIGTERM, signal_handler)
    
    port = sys.argv[1] if len(sys.argv) > 1 else ""
    
    # Create configuration
    config = ThreadedSerialConfig()
    config.port = port
    config.baud_rate = 115200
    config.rx_buffer_size = 4096
    config.tx_buffer_size = 4096
    
    # Create serial port
    serial = ThreadedSerial(config)
    
    # Echo callback - sends back whatever is received
    def on_data_received(data: bytes):
        print(f"Echoing {len(data)} bytes")
        serial.write(data)
    
    serial.set_data_received_callback(on_data_received)
    
    def on_connection_state(connected: bool, error: str):
        if connected:
            print("Serial port connected - echo server ready")
        else:
            print(f"Serial port disconnected: {error}")
    
    serial.set_connection_state_callback(on_connection_state)
    
    # Start
    print(f"Starting echo server on {serial.get_port()} at {serial.get_baud_rate()} baud...")
    
    if not serial.start():
        print(f"Failed to start: {serial.get_last_error()}", file=sys.stderr)
        return 1
    
    print("Echo server running. Press Ctrl+C to exit.")
    
    # Main loop - just keep alive
    while running:
        status = serial.get_status()
        print(f"\rRX: {status.bytes_received} TX: {status.bytes_transmitted}", end="", flush=True)
        time.sleep(0.5)
    
    print("\nShutting down...")
    serial.stop()
    
    return 0


if __name__ == "__main__":
    sys.exit(main())
