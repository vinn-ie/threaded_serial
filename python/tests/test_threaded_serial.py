"""
Comprehensive tests for threaded_serial Python bindings.

Tests are organized into:
- Unit tests: No hardware required, test API correctness
- Virtual serial tests: Use socat-created PTY pairs
- Hardware tests: Require actual serial hardware (skipped by default)

To run virtual serial tests:
    # Terminal 1: Create virtual ports
    socat -d -d pty,raw,echo=0,link=/tmp/port_a pty,raw,echo=0,link=/tmp/port_b
    
    # Terminal 2: Run tests
    export VIRTUAL_PORT_A=/tmp/port_a
    export VIRTUAL_PORT_B=/tmp/port_b
    pytest tests/test_threaded_serial.py -v
"""

import os
import sys
import time
import threading
import pytest

from threaded_serial import (
    ThreadedSerial,
    ThreadedSerialConfig,
    ThreadedSerialStatus,
    CallbackMetrics,
    Parity,
    StopBits,
    FlowControl,
    ENV_SERIAL_PORT,
)


# =============================================================================
# Fixtures
# =============================================================================

@pytest.fixture
def virtual_ports():
    """Get virtual port paths from environment, skip if not available."""
    port_a = os.environ.get("VIRTUAL_PORT_A", "")
    port_b = os.environ.get("VIRTUAL_PORT_B", "")
    
    if not port_a or not port_b:
        pytest.skip("Virtual ports not configured (set VIRTUAL_PORT_A and VIRTUAL_PORT_B)")
    
    if not os.path.exists(port_a) or not os.path.exists(port_b):
        pytest.skip(f"Virtual ports do not exist: {port_a}, {port_b}")
    
    return port_a, port_b


@pytest.fixture
def serial_pair(virtual_ports):
    """Create a connected pair of ThreadedSerial instances."""
    port_a, port_b = virtual_ports
    
    config_a = ThreadedSerialConfig.simple(port_a, 115200)
    config_b = ThreadedSerialConfig.simple(port_b, 115200)
    
    serial_a = ThreadedSerial(config_a)
    serial_b = ThreadedSerial(config_b)
    
    assert serial_a.start(), f"Failed to start serial_a: {serial_a.get_last_error()}"
    assert serial_b.start(), f"Failed to start serial_b: {serial_b.get_last_error()}"
    
    # Small delay for threads to initialize
    time.sleep(0.05)
    
    yield serial_a, serial_b
    
    serial_a.stop()
    serial_b.stop()


# =============================================================================
# Unit Tests - No Hardware Required
# =============================================================================

class TestImports:
    """Test module imports and exports."""
    
    def test_import_all_exports(self):
        """Test that all documented exports are available."""
        from threaded_serial import (
            ThreadedSerial,
            ThreadedSerialConfig,
            Parity,
            StopBits,
            FlowControl,
            ThreadedSerialStatus,
            CallbackMetrics,
            ENV_SERIAL_PORT,
        )
        
        assert ThreadedSerial is not None
        assert ThreadedSerialConfig is not None
        assert Parity is not None
        assert StopBits is not None
        assert FlowControl is not None
        assert ThreadedSerialStatus is not None
        assert CallbackMetrics is not None
        assert ENV_SERIAL_PORT == "SERIAL_PORT"
    
    def test_version(self):
        """Test that version is defined."""
        import threaded_serial
        assert hasattr(threaded_serial, "__version__")
        assert threaded_serial.__version__ == "1.0.0"


class TestEnums:
    """Test enum definitions and values."""
    
    def test_parity_values(self):
        assert Parity.NONE is not None
        assert Parity.ODD is not None
        assert Parity.EVEN is not None
        assert len(set([Parity.NONE, Parity.ODD, Parity.EVEN])) == 3
    
    def test_stop_bits_values(self):
        assert StopBits.ONE is not None
        assert StopBits.TWO is not None
        assert StopBits.ONE_POINT_FIVE is not None
        assert len(set([StopBits.ONE, StopBits.TWO, StopBits.ONE_POINT_FIVE])) == 3
    
    def test_flow_control_values(self):
        assert FlowControl.NONE is not None
        assert FlowControl.SOFTWARE is not None
        assert FlowControl.HARDWARE is not None
        assert len(set([FlowControl.NONE, FlowControl.SOFTWARE, FlowControl.HARDWARE])) == 3


class TestConfig:
    """Test ThreadedSerialConfig."""
    
    def test_default_values(self):
        """Test default configuration values."""
        config = ThreadedSerialConfig()
        
        assert config.port == ""
        assert config.baud_rate == 115200
        assert config.data_bits == 8
        assert config.parity == Parity.NONE
        assert config.stop_bits == StopBits.ONE
        assert config.flow_control == FlowControl.NONE
        assert config.rx_buffer_size == 4096
        assert config.tx_buffer_size == 4096
        assert config.read_poll_interval_us == 100
        assert config.write_poll_interval_us == 100
        assert config.inter_byte_timeout_ms == 0
        assert config.read_timeout_ms == 10
        assert config.write_timeout_ms == 10
        assert config.block_on_tx_full == False
        assert config.tx_block_timeout_ms == 0
    
    def test_modify_all_settings(self):
        """Test that all settings can be modified."""
        config = ThreadedSerialConfig()
        
        config.port = "/dev/ttyUSB0"
        config.baud_rate = 9600
        config.data_bits = 7
        config.parity = Parity.EVEN
        config.stop_bits = StopBits.TWO
        config.flow_control = FlowControl.HARDWARE
        config.rx_buffer_size = 8192
        config.tx_buffer_size = 16384
        config.read_poll_interval_us = 50
        config.write_poll_interval_us = 200
        config.inter_byte_timeout_ms = 5
        config.read_timeout_ms = 100
        config.write_timeout_ms = 100
        config.block_on_tx_full = True
        config.tx_block_timeout_ms = 1000
        
        assert config.port == "/dev/ttyUSB0"
        assert config.baud_rate == 9600
        assert config.data_bits == 7
        assert config.parity == Parity.EVEN
        assert config.stop_bits == StopBits.TWO
        assert config.flow_control == FlowControl.HARDWARE
        assert config.rx_buffer_size == 8192
        assert config.tx_buffer_size == 16384
        assert config.read_poll_interval_us == 50
        assert config.write_poll_interval_us == 200
        assert config.inter_byte_timeout_ms == 5
        assert config.read_timeout_ms == 100
        assert config.write_timeout_ms == 100
        assert config.block_on_tx_full == True
        assert config.tx_block_timeout_ms == 1000
    
    def test_simple_factory(self):
        """Test ThreadedSerialConfig.simple() factory."""
        config = ThreadedSerialConfig.simple("/dev/ttyUSB0", 9600)
        assert config.port == "/dev/ttyUSB0"
        assert config.baud_rate == 9600
        
        # Default baud rate
        config2 = ThreadedSerialConfig.simple("/dev/ttyUSB1")
        assert config2.port == "/dev/ttyUSB1"
        assert config2.baud_rate == 115200
    
    def test_from_env_factory(self):
        """Test ThreadedSerialConfig.from_env() factory."""
        config = ThreadedSerialConfig.from_env(9600)
        assert config.port == ""
        assert config.baud_rate == 9600
        
        config2 = ThreadedSerialConfig.from_env()
        assert config2.baud_rate == 115200
    
    def test_get_effective_port(self):
        """Test get_effective_port() method."""
        config = ThreadedSerialConfig()
        config.port = "/dev/explicit"
        assert config.get_effective_port() == "/dev/explicit"
        
        config.port = ""
        # Will return env var or empty string
        effective = config.get_effective_port()
        assert isinstance(effective, str)
    
    def test_repr(self):
        """Test string representation."""
        config = ThreadedSerialConfig()
        config.port = "/dev/test"
        config.baud_rate = 9600
        
        repr_str = repr(config)
        assert "ThreadedSerialConfig" in repr_str
        assert "/dev/test" in repr_str
        assert "9600" in repr_str


class TestThreadedSerialUnit:
    """Unit tests for ThreadedSerial that don't require hardware."""
    
    def test_creation(self):
        """Test creating a ThreadedSerial instance."""
        config = ThreadedSerialConfig.simple("/dev/nonexistent")
        serial = ThreadedSerial(config)
        
        assert not serial.is_running()
        assert serial.get_port() == "/dev/nonexistent"
        assert serial.get_baud_rate() == 115200
        assert serial.available() == 0
    
    def test_status_before_start(self):
        """Test status of a non-started instance."""
        config = ThreadedSerialConfig.simple("/dev/nonexistent")
        serial = ThreadedSerial(config)
        
        status = serial.get_status()
        assert isinstance(status, ThreadedSerialStatus)
        assert not status.is_connected
        assert not status.read_thread_running
        assert not status.write_thread_running
        assert status.bytes_received == 0
        assert status.bytes_transmitted == 0
        assert status.bytes_dropped_rx == 0
        assert status.bytes_dropped_tx == 0
        assert status.rx_buffer_used == 0
        assert status.tx_buffer_used == 0
    
    def test_callback_metrics_initial(self):
        """Test initial callback metrics."""
        config = ThreadedSerialConfig.simple("/dev/nonexistent")
        serial = ThreadedSerial(config)
        
        status = serial.get_status()
        metrics = status.callback_metrics
        
        assert isinstance(metrics, CallbackMetrics)
        assert metrics.invocation_count == 0
        assert metrics.total_duration_ns == 0
        assert metrics.max_duration_ns == 0
        assert metrics.min_duration_ns == 0
        assert metrics.average_duration_ns() == 0.0
        assert metrics.average_duration_us() == 0.0
    
    def test_repr(self):
        """Test string representation."""
        config = ThreadedSerialConfig.simple("/dev/test", 9600)
        serial = ThreadedSerial(config)
        
        repr_str = repr(serial)
        assert "ThreadedSerial" in repr_str
        assert "/dev/test" in repr_str
        assert "9600" in repr_str
        assert "False" in repr_str  # not running
    
    def test_start_nonexistent_port(self):
        """Test that starting with nonexistent port fails gracefully."""
        config = ThreadedSerialConfig.simple("/dev/this_port_does_not_exist_12345")
        serial = ThreadedSerial(config)
        
        result = serial.start()
        assert result == False
        assert not serial.is_running()
        assert len(serial.get_last_error()) > 0
    
    def test_stop_without_start(self):
        """Test that stop() is safe to call without start()."""
        config = ThreadedSerialConfig.simple("/dev/nonexistent")
        serial = ThreadedSerial(config)
        
        # Should not raise
        serial.stop()
        assert not serial.is_running()
    
    def test_double_stop(self):
        """Test that double stop() is safe."""
        config = ThreadedSerialConfig.simple("/dev/nonexistent")
        serial = ThreadedSerial(config)
        
        serial.stop()
        serial.stop()  # Should not raise
    
    def test_set_callbacks_before_start(self):
        """Test that callbacks can be set before start()."""
        config = ThreadedSerialConfig.simple("/dev/nonexistent")
        serial = ThreadedSerial(config)
        
        callback_called = []
        
        serial.set_data_received_callback(lambda data: callback_called.append(data))
        serial.set_connection_state_callback(lambda c, e: None)
        serial.set_rx_overflow_callback(lambda n: None)
        serial.set_tx_overflow_callback(lambda n: None)
        
        # Should not raise
        assert True
    
    def test_clear_callbacks(self):
        """Test that callbacks can be cleared with None."""
        config = ThreadedSerialConfig.simple("/dev/nonexistent")
        serial = ThreadedSerial(config)
        
        serial.set_data_received_callback(lambda data: None)
        serial.set_data_received_callback(None)  # Clear
        
        serial.set_connection_state_callback(lambda c, e: None)
        serial.set_connection_state_callback(None)  # Clear
        
        # Should not raise
        assert True


class TestStatus:
    """Test ThreadedSerialStatus."""
    
    def test_status_repr(self):
        """Test status string representation."""
        config = ThreadedSerialConfig.simple("/dev/nonexistent")
        serial = ThreadedSerial(config)
        
        status = serial.get_status()
        repr_str = repr(status)
        
        assert "ThreadedSerialStatus" in repr_str
        assert "False" in repr_str  # not connected


class TestCallbackMetrics:
    """Test CallbackMetrics."""
    
    def test_metrics_repr(self):
        """Test metrics string representation."""
        config = ThreadedSerialConfig.simple("/dev/nonexistent")
        serial = ThreadedSerial(config)
        
        metrics = serial.get_status().callback_metrics
        repr_str = repr(metrics)
        
        assert "CallbackMetrics" in repr_str
        assert "invocations" in repr_str


# =============================================================================
# Virtual Serial Tests - Require socat PTY pairs
# =============================================================================

class TestVirtualSerial:
    """Tests using virtual serial ports created by socat."""
    
    def test_open_close(self, virtual_ports):
        """Test basic open and close."""
        port_a, port_b = virtual_ports
        
        config = ThreadedSerialConfig.simple(port_a)
        serial = ThreadedSerial(config)
        
        assert serial.start()
        assert serial.is_running()
        
        # Wait for threads to fully start
        time.sleep(0.1)
        
        status = serial.get_status()
        assert status.is_connected
        assert status.read_thread_running
        assert status.write_thread_running
        
        serial.stop()
        assert not serial.is_running()
    
    def test_context_manager(self, virtual_ports):
        """Test context manager usage."""
        port_a, _ = virtual_ports
        
        config = ThreadedSerialConfig.simple(port_a)
        
        with ThreadedSerial(config) as serial:
            assert serial.is_running()
            status = serial.get_status()
            assert status.is_connected
        
        # After context, should be stopped
        assert not serial.is_running()
    
    def test_write_bytes(self, serial_pair):
        """Test writing bytes."""
        serial_a, serial_b = serial_pair
        
        data = b"Hello, World!"
        bytes_written = serial_a.write(data)
        
        assert bytes_written == len(data)
        
        # Wait for data to be transmitted
        serial_a.flush(1000)
        time.sleep(0.1)
        
        status = serial_a.get_status()
        assert status.bytes_transmitted >= len(data)
    
    def test_write_string(self, serial_pair):
        """Test writing string."""
        serial_a, serial_b = serial_pair
        
        data = "Hello, String!"
        bytes_written = serial_a.write(data)
        
        assert bytes_written == len(data)
    
    def test_write_list(self, serial_pair):
        """Test writing list of bytes."""
        serial_a, serial_b = serial_pair
        
        data = [0x01, 0x02, 0x03, 0x04, 0x05]
        bytes_written = serial_a.write(data)
        
        assert bytes_written == len(data)
    
    def test_write_byte(self, serial_pair):
        """Test writing single byte."""
        serial_a, serial_b = serial_pair
        
        result = serial_a.write_byte(0x42)
        assert result == True
    
    def test_bidirectional_communication(self, serial_pair):
        """Test sending data in both directions."""
        serial_a, serial_b = serial_pair
        
        received_a = []
        received_b = []
        
        serial_a.set_data_received_callback(lambda d: received_a.append(d))
        serial_b.set_data_received_callback(lambda d: received_b.append(d))
        
        # A -> B
        serial_a.write(b"From A to B")
        time.sleep(0.1)
        
        # B -> A
        serial_b.write(b"From B to A")
        time.sleep(0.1)
        
        # Check both directions received data
        assert len(received_b) > 0, "B should have received data from A"
        assert len(received_a) > 0, "A should have received data from B"
        
        assert b"From A to B" in b"".join(received_b)
        assert b"From B to A" in b"".join(received_a)
    
    def test_polling_read(self, serial_pair):
        """Test reading with polling instead of callbacks."""
        serial_a, serial_b = serial_pair
        
        test_data = b"Polling test data"
        serial_a.write(test_data)
        
        # Wait for data to arrive
        time.sleep(0.1)
        
        # Read from B
        assert serial_b.available() > 0
        received = serial_b.read()
        
        assert test_data in received
    
    def test_read_with_max_bytes(self, serial_pair):
        """Test read() with max_bytes parameter."""
        serial_a, serial_b = serial_pair
        
        serial_a.write(b"ABCDEFGHIJ")
        time.sleep(0.1)
        
        # Read only 5 bytes
        received = serial_b.read(5)
        assert len(received) <= 5
    
    def test_read_byte(self, serial_pair):
        """Test read_byte() method."""
        serial_a, serial_b = serial_pair
        
        serial_a.write(b"\x42\x43\x44")
        time.sleep(0.1)
        
        byte = serial_b.read_byte()
        assert byte is not None
        assert byte == 0x42
    
    def test_read_byte_empty(self, serial_pair):
        """Test read_byte() returns None when empty."""
        serial_a, serial_b = serial_pair
        
        # Clear any existing data
        serial_b.read()
        time.sleep(0.05)
        serial_b.read()
        
        byte = serial_b.read_byte()
        assert byte is None
    
    def test_clear_rx_buffer(self, serial_pair):
        """Test clearing RX buffer."""
        serial_a, serial_b = serial_pair
        
        serial_a.write(b"Data to be cleared")
        time.sleep(0.1)
        
        assert serial_b.available() > 0
        serial_b.clear_rx_buffer()
        assert serial_b.available() == 0
    
    def test_clear_tx_buffer(self, serial_pair):
        """Test clearing TX buffer."""
        serial_a, serial_b = serial_pair
        
        # This is harder to test directly, but should not error
        serial_a.clear_tx_buffer()
        assert True
    
    def test_flush(self, serial_pair):
        """Test flush() method."""
        serial_a, serial_b = serial_pair
        
        serial_a.write(b"Flush test")
        result = serial_a.flush(timeout_ms=1000)
        
        assert result == True
    
    def test_callback_receives_data(self, serial_pair):
        """Test that data_received_callback is invoked."""
        serial_a, serial_b = serial_pair
        
        received_data = []
        event = threading.Event()
        
        def callback(data: bytes):
            received_data.append(data)
            event.set()
        
        serial_b.set_data_received_callback(callback)
        
        serial_a.write(b"Callback test")
        
        # Wait for callback
        assert event.wait(timeout=1.0), "Callback was not invoked"
        assert len(received_data) > 0
        assert b"Callback test" in b"".join(received_data)
    
    def test_connection_state_callback(self, virtual_ports):
        """Test connection state callback."""
        port_a, _ = virtual_ports
        
        config = ThreadedSerialConfig.simple(port_a)
        serial = ThreadedSerial(config)
        
        states = []
        event = threading.Event()
        
        def callback(connected: bool, error: str):
            states.append((connected, error))
            if connected:
                event.set()
        
        serial.set_connection_state_callback(callback)
        
        serial.start()
        assert event.wait(timeout=1.0), "Connection callback was not invoked"
        
        serial.stop()
        time.sleep(0.1)
        
        # Should have received at least connected=True
        assert any(s[0] == True for s in states)
    
    def test_statistics_update(self, serial_pair):
        """Test that statistics are updated correctly."""
        serial_a, serial_b = serial_pair
        
        initial_status = serial_a.get_status()
        initial_tx = initial_status.bytes_transmitted
        
        # Send known amount of data
        data = b"X" * 100
        serial_a.write(data)
        serial_a.flush(1000)
        time.sleep(0.1)
        
        final_status = serial_a.get_status()
        assert final_status.bytes_transmitted >= initial_tx + 100
    
    def test_multiple_writes(self, serial_pair):
        """Test multiple sequential writes."""
        serial_a, serial_b = serial_pair
        
        received = []
        serial_b.set_data_received_callback(lambda d: received.append(d))
        
        for i in range(10):
            serial_a.write(f"Message {i}\n".encode())
        
        time.sleep(0.3)
        
        all_data = b"".join(received)
        for i in range(10):
            assert f"Message {i}".encode() in all_data
    
    def test_large_transfer(self, virtual_ports):
        """Test transferring larger amounts of data."""
        port_a, port_b = virtual_ports
        
        # Use larger buffers for this test
        config_a = ThreadedSerialConfig.simple(port_a, 115200)
        config_a.rx_buffer_size = 16384
        config_a.tx_buffer_size = 16384
        
        config_b = ThreadedSerialConfig.simple(port_b, 115200)
        config_b.rx_buffer_size = 16384
        config_b.tx_buffer_size = 16384
        
        serial_a = ThreadedSerial(config_a)
        serial_b = ThreadedSerial(config_b)
        
        assert serial_a.start()
        assert serial_b.start()
        time.sleep(0.05)
        
        try:
            # Send 10KB of data
            data = bytes(range(256)) * 40  # ~10KB
            
            received = []
            done = threading.Event()
            total_received = [0]
            
            def callback(d: bytes):
                received.append(d)
                total_received[0] += len(d)
                if total_received[0] >= len(data):
                    done.set()
            
            serial_b.set_data_received_callback(callback)
            
            # Send data in chunks to avoid overwhelming the buffer
            chunk_size = 1024
            for i in range(0, len(data), chunk_size):
                serial_a.write(data[i:i+chunk_size])
                time.sleep(0.01)  # Small delay between chunks
            
            # Wait for all data
            done.wait(timeout=10.0)
            
            all_received = b"".join(received)
            assert len(all_received) >= len(data) * 0.95  # Allow small loss
        finally:
            serial_a.stop()
            serial_b.stop()
    
    def test_rapid_open_close(self, virtual_ports):
        """Test rapidly opening and closing the port."""
        port_a, _ = virtual_ports
        
        for _ in range(5):
            config = ThreadedSerialConfig.simple(port_a)
            serial = ThreadedSerial(config)
            assert serial.start()
            assert serial.is_running()
            serial.stop()
            assert not serial.is_running()
    
    def test_reset_callback_metrics(self, serial_pair):
        """Test resetting callback metrics."""
        serial_a, serial_b = serial_pair
        
        invocations = [0]
        serial_b.set_data_received_callback(lambda d: invocations.__setitem__(0, invocations[0] + 1))
        
        # Generate some callbacks
        for _ in range(5):
            serial_a.write(b"X")
            time.sleep(0.02)
        
        time.sleep(0.1)
        
        status = serial_b.get_status()
        assert status.callback_metrics.invocation_count > 0
        
        serial_b.reset_callback_metrics()
        
        status = serial_b.get_status()
        assert status.callback_metrics.invocation_count == 0


class TestConcurrency:
    """Test thread safety and concurrent operations."""
    
    def test_concurrent_writes(self, serial_pair):
        """Test writing from multiple threads simultaneously."""
        serial_a, serial_b = serial_pair
        
        received = []
        lock = threading.Lock()
        serial_b.set_data_received_callback(lambda d: (lock.acquire(), received.append(d), lock.release()))
        
        def writer(thread_id: int, count: int):
            for i in range(count):
                serial_a.write(f"T{thread_id}M{i}\n".encode())
                time.sleep(0.001)
        
        threads = [
            threading.Thread(target=writer, args=(i, 10))
            for i in range(3)
        ]
        
        for t in threads:
            t.start()
        for t in threads:
            t.join()
        
        time.sleep(0.3)
        
        all_data = b"".join(received).decode('utf-8', errors='replace')
        
        # Each thread should have sent 10 messages
        for thread_id in range(3):
            for msg_id in range(10):
                assert f"T{thread_id}M{msg_id}" in all_data
    
    def test_concurrent_read_write(self, serial_pair):
        """Test simultaneous reading and writing."""
        serial_a, serial_b = serial_pair
        
        received_a = []
        received_b = []
        
        serial_a.set_data_received_callback(lambda d: received_a.append(d))
        serial_b.set_data_received_callback(lambda d: received_b.append(d))
        
        stop_flag = threading.Event()
        
        def writer_a():
            i = 0
            while not stop_flag.is_set():
                serial_a.write(f"A{i}\n".encode())
                i += 1
                time.sleep(0.01)
        
        def writer_b():
            i = 0
            while not stop_flag.is_set():
                serial_b.write(f"B{i}\n".encode())
                i += 1
                time.sleep(0.01)
        
        thread_a = threading.Thread(target=writer_a)
        thread_b = threading.Thread(target=writer_b)
        
        thread_a.start()
        thread_b.start()
        
        time.sleep(0.5)
        stop_flag.set()
        
        thread_a.join()
        thread_b.join()
        
        time.sleep(0.1)
        
        # Both should have received some data
        assert len(received_a) > 0
        assert len(received_b) > 0


# =============================================================================
# Hardware Tests - Require actual serial hardware
# =============================================================================

@pytest.mark.skip(reason="Requires actual serial hardware")
class TestHardware:
    """Tests that require actual serial hardware."""
    
    def test_hardware_loopback(self):
        """Test with hardware loopback (TX connected to RX)."""
        pass
    
    def test_hardware_flow_control(self):
        """Test hardware flow control."""
        pass
