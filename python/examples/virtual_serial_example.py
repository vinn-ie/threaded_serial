#!/usr/bin/env python3
"""
Virtual serial port test example using socat.

This example demonstrates using ThreadedSerial with virtual serial ports
created by socat. It creates two ThreadedSerial instances that communicate
with each other through the virtual port pair.

Usage:
    # First, create virtual serial ports:
    socat -d -d pty,raw,echo=0,link=/tmp/port_a pty,raw,echo=0,link=/tmp/port_b
    
    # Then run this script:
    python virtual_serial_example.py
    
    # Or use the helper script:
    ../scripts/run_python_examples.sh virtual_serial_example.py
"""

import os
import sys
import time
import threading
from threaded_serial import ThreadedSerial, ThreadedSerialConfig


def main():
    # Get ports from environment or command line
    port_a = os.environ.get("VIRTUAL_PORT_A", "/tmp/port_a")
    port_b = os.environ.get("VIRTUAL_PORT_B", "/tmp/port_b")
    
    if len(sys.argv) >= 3:
        port_a = sys.argv[1]
        port_b = sys.argv[2]
    elif len(sys.argv) == 2:
        # Single port provided - just use that
        port_a = sys.argv[1]
        print(f"Single port mode: {port_a}")
        print("For bidirectional test, provide two ports or set VIRTUAL_PORT_A/B")
        return single_port_test(port_a)
    
    print(f"Using virtual serial ports:")
    print(f"  Port A: {port_a}")
    print(f"  Port B: {port_b}")
    print()
    
    # Check if ports exist
    if not os.path.exists(port_a) or not os.path.exists(port_b):
        print("Error: Virtual ports not found!")
        print()
        print("Create them with socat:")
        print("  socat -d -d pty,raw,echo=0,link=/tmp/port_a pty,raw,echo=0,link=/tmp/port_b")
        print()
        print("Or use the helper script:")
        print("  ./scripts/run_python_examples.sh virtual_serial_example.py")
        return 1
    
    return bidirectional_test(port_a, port_b)


def single_port_test(port: str) -> int:
    """Test with a single port (loopback or external device)."""
    config = ThreadedSerialConfig.simple(port, 115200)
    
    received_data = []
    
    def on_data(data: bytes):
        received_data.append(data)
        print(f"Received: {data}")
    
    serial = ThreadedSerial(config)
    serial.set_data_received_callback(on_data)
    
    print(f"Opening {port}...")
    if not serial.start():
        print(f"Failed to open port: {serial.get_last_error()}")
        return 1
    
    print("Port opened. Sending test data...")
    
    # Send some test data
    for i in range(5):
        msg = f"Test message {i}\n".encode()
        serial.write(msg)
        print(f"Sent: {msg}")
        time.sleep(0.2)
    
    # Wait for any response
    time.sleep(0.5)
    
    status = serial.get_status()
    print(f"\nStatus: TX={status.bytes_transmitted} RX={status.bytes_received}")
    
    serial.stop()
    return 0


def bidirectional_test(port_a: str, port_b: str) -> int:
    """Test bidirectional communication between two virtual ports."""
    
    # Create configs
    config_a = ThreadedSerialConfig.simple(port_a, 115200)
    config_b = ThreadedSerialConfig.simple(port_b, 115200)
    
    # Track received data
    received_a = []
    received_b = []
    
    def on_data_a(data: bytes):
        received_a.append(data)
        print(f"[A] Received: {data.decode('utf-8', errors='replace').strip()}")
    
    def on_data_b(data: bytes):
        received_b.append(data)
        print(f"[B] Received: {data.decode('utf-8', errors='replace').strip()}")
    
    # Create serial instances
    serial_a = ThreadedSerial(config_a)
    serial_b = ThreadedSerial(config_b)
    
    serial_a.set_data_received_callback(on_data_a)
    serial_b.set_data_received_callback(on_data_b)
    
    # Start both
    print("Starting serial ports...")
    
    if not serial_a.start():
        print(f"Failed to start port A: {serial_a.get_last_error()}")
        return 1
    
    if not serial_b.start():
        print(f"Failed to start port B: {serial_b.get_last_error()}")
        serial_a.stop()
        return 1
    
    print("Both ports started successfully!\n")
    
    # Test 1: A -> B
    print("=== Test 1: A sends to B ===")
    for i in range(3):
        msg = f"Hello from A #{i}\n"
        serial_a.write(msg.encode())
        time.sleep(0.1)
    
    time.sleep(0.3)
    
    # Test 2: B -> A
    print("\n=== Test 2: B sends to A ===")
    for i in range(3):
        msg = f"Hello from B #{i}\n"
        serial_b.write(msg.encode())
        time.sleep(0.1)
    
    time.sleep(0.3)
    
    # Test 3: Simultaneous bidirectional
    print("\n=== Test 3: Simultaneous bidirectional ===")
    
    def send_from_a():
        for i in range(5):
            serial_a.write(f"Rapid A-{i}\n".encode())
            time.sleep(0.05)
    
    def send_from_b():
        for i in range(5):
            serial_b.write(f"Rapid B-{i}\n".encode())
            time.sleep(0.05)
    
    thread_a = threading.Thread(target=send_from_a)
    thread_b = threading.Thread(target=send_from_b)
    
    thread_a.start()
    thread_b.start()
    
    thread_a.join()
    thread_b.join()
    
    time.sleep(0.3)
    
    # Print statistics
    print("\n=== Statistics ===")
    status_a = serial_a.get_status()
    status_b = serial_b.get_status()
    
    print(f"Port A: TX={status_a.bytes_transmitted} RX={status_a.bytes_received}")
    print(f"Port B: TX={status_b.bytes_transmitted} RX={status_b.bytes_received}")
    print(f"Messages received by A: {len(received_a)}")
    print(f"Messages received by B: {len(received_b)}")
    
    # Cleanup
    serial_a.stop()
    serial_b.stop()
    
    print("\n=== Test Complete ===")
    
    # Verify we got data
    if len(received_a) > 0 and len(received_b) > 0:
        print("✓ Bidirectional communication successful!")
        return 0
    else:
        print("✗ Some data was not received")
        return 1


if __name__ == "__main__":
    sys.exit(main())
