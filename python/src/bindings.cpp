/**
 * @file bindings.cpp
 * @brief Python bindings for ThreadedSerial using pybind11
 */

#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <pybind11/functional.h>

#include <threaded_serial/threaded_serial.hpp>

namespace py = pybind11;
using namespace threaded_serial;

PYBIND11_MODULE(_threaded_serial, m) {
    m.doc() = "Python bindings for ThreadedSerial - a threaded serial communication library";

    // Parity enum
    py::enum_<Parity>(m, "Parity")
        .value("NONE", Parity::None)
        .value("ODD", Parity::Odd)
        .value("EVEN", Parity::Even)
        .export_values();

    // StopBits enum
    py::enum_<StopBits>(m, "StopBits")
        .value("ONE", StopBits::One)
        .value("TWO", StopBits::Two)
        .value("ONE_POINT_FIVE", StopBits::OnePointFive)
        .export_values();

    // FlowControl enum
    py::enum_<FlowControl>(m, "FlowControl")
        .value("NONE", FlowControl::None)
        .value("SOFTWARE", FlowControl::Software)
        .value("HARDWARE", FlowControl::Hardware)
        .export_values();

    // CallbackMetrics struct
    py::class_<CallbackMetrics>(m, "CallbackMetrics")
        .def(py::init<>())
        .def_readonly("invocation_count", &CallbackMetrics::invocation_count)
        .def_readonly("total_duration_ns", &CallbackMetrics::total_duration_ns)
        .def_readonly("max_duration_ns", &CallbackMetrics::max_duration_ns)
        .def_readonly("min_duration_ns", &CallbackMetrics::min_duration_ns)
        .def("average_duration_ns", &CallbackMetrics::average_duration_ns)
        .def("average_duration_us", &CallbackMetrics::average_duration_us)
        .def("__repr__", [](const CallbackMetrics& m) {
            return "<CallbackMetrics invocations=" + std::to_string(m.invocation_count) +
                   " avg_us=" + std::to_string(m.average_duration_us()) + ">";
        });

    // ThreadedSerialStatus struct
    py::class_<ThreadedSerialStatus>(m, "ThreadedSerialStatus")
        .def(py::init<>())
        .def_readonly("read_thread_running", &ThreadedSerialStatus::read_thread_running)
        .def_readonly("write_thread_running", &ThreadedSerialStatus::write_thread_running)
        .def_readonly("is_connected", &ThreadedSerialStatus::is_connected)
        .def_readonly("bytes_received", &ThreadedSerialStatus::bytes_received)
        .def_readonly("bytes_transmitted", &ThreadedSerialStatus::bytes_transmitted)
        .def_readonly("bytes_dropped_rx", &ThreadedSerialStatus::bytes_dropped_rx)
        .def_readonly("bytes_dropped_tx", &ThreadedSerialStatus::bytes_dropped_tx)
        .def_readonly("rx_buffer_used", &ThreadedSerialStatus::rx_buffer_used)
        .def_readonly("tx_buffer_used", &ThreadedSerialStatus::tx_buffer_used)
        .def_readonly("last_error", &ThreadedSerialStatus::last_error)
        .def_readonly("callback_metrics", &ThreadedSerialStatus::callback_metrics)
        .def("__repr__", [](const ThreadedSerialStatus& s) {
            return "<ThreadedSerialStatus connected=" + std::string(s.is_connected ? "True" : "False") +
                   " rx=" + std::to_string(s.bytes_received) +
                   " tx=" + std::to_string(s.bytes_transmitted) + ">";
        });

    // ThreadedSerialConfig struct
    py::class_<ThreadedSerialConfig>(m, "ThreadedSerialConfig")
        .def(py::init<>())
        .def_readwrite("port", &ThreadedSerialConfig::port)
        .def_readwrite("baud_rate", &ThreadedSerialConfig::baud_rate)
        .def_readwrite("data_bits", &ThreadedSerialConfig::data_bits)
        .def_readwrite("parity", &ThreadedSerialConfig::parity)
        .def_readwrite("stop_bits", &ThreadedSerialConfig::stop_bits)
        .def_readwrite("flow_control", &ThreadedSerialConfig::flow_control)
        .def_readwrite("rx_buffer_size", &ThreadedSerialConfig::rx_buffer_size)
        .def_readwrite("tx_buffer_size", &ThreadedSerialConfig::tx_buffer_size)
        .def_readwrite("read_poll_interval_us", &ThreadedSerialConfig::read_poll_interval_us)
        .def_readwrite("write_poll_interval_us", &ThreadedSerialConfig::write_poll_interval_us)
        .def_readwrite("inter_byte_timeout_ms", &ThreadedSerialConfig::inter_byte_timeout_ms)
        .def_readwrite("read_timeout_ms", &ThreadedSerialConfig::read_timeout_ms)
        .def_readwrite("write_timeout_ms", &ThreadedSerialConfig::write_timeout_ms)
        .def_readwrite("block_on_tx_full", &ThreadedSerialConfig::block_on_tx_full)
        .def_readwrite("tx_block_timeout_ms", &ThreadedSerialConfig::tx_block_timeout_ms)
        // Callbacks - stored in Python wrapper, set via ThreadedSerial methods
        .def("get_effective_port", &ThreadedSerialConfig::get_effective_port)
        .def_static("simple", &ThreadedSerialConfig::simple,
            py::arg("port"), py::arg("baud") = 115200,
            "Create a minimal config with just port and baud rate")
        .def_static("from_env", &ThreadedSerialConfig::from_env,
            py::arg("baud") = 115200,
            "Create config using SERIAL_PORT environment variable")
        .def("__repr__", [](const ThreadedSerialConfig& c) {
            return "<ThreadedSerialConfig port='" + c.get_effective_port() +
                   "' baud=" + std::to_string(c.baud_rate) + ">";
        });

    // ThreadedSerial class
    py::class_<ThreadedSerial>(m, "ThreadedSerial")
        .def(py::init<ThreadedSerialConfig>(), py::arg("config"))
        .def("start", &ThreadedSerial::start,
            "Start the serial port and communication threads")
        .def("stop", &ThreadedSerial::stop,
            "Stop the communication threads and close the serial port")
        .def("is_running", &ThreadedSerial::is_running,
            "Check if the serial port is currently running")
        
        // Write methods
        .def("write", [](ThreadedSerial& self, const std::string& data) {
            return self.write(data);
        }, py::arg("data"), "Write a string to the serial port")
        .def("write", [](ThreadedSerial& self, const py::bytes& data) {
            std::string str = data;
            return self.write(reinterpret_cast<const uint8_t*>(str.data()), str.size());
        }, py::arg("data"), "Write bytes to the serial port")
        .def("write", [](ThreadedSerial& self, const std::vector<uint8_t>& data) {
            return self.write(data.data(), data.size());
        }, py::arg("data"), "Write a list of bytes to the serial port")
        .def("write_byte", [](ThreadedSerial& self, uint8_t byte) {
            return self.write(byte);
        }, py::arg("byte"), "Write a single byte to the serial port")
        
        // Read methods
        .def("read", [](ThreadedSerial& self, size_t max_bytes) {
            auto data = self.read(max_bytes);
            return py::bytes(reinterpret_cast<const char*>(data.data()), data.size());
        }, py::arg("max_bytes"), "Read up to max_bytes from the RX buffer")
        .def("read", [](ThreadedSerial& self) {
            auto data = self.read();
            return py::bytes(reinterpret_cast<const char*>(data.data()), data.size());
        }, "Read all available data from the RX buffer")
        .def("read_byte", [](ThreadedSerial& self) -> py::object {
            auto byte = self.read_byte();
            if (byte.has_value()) {
                return py::int_(byte.value());
            }
            return py::none();
        }, "Read a single byte from the RX buffer, returns None if not available")
        
        .def("available", &ThreadedSerial::available,
            "Get the number of bytes available in the RX buffer")
        .def("get_status", &ThreadedSerial::get_status,
            "Get the current status of the serial port")
        
        // Callback setters - wrap Python callables (accept None to clear)
        .def("set_data_received_callback", [](ThreadedSerial& self, py::object callback) {
            if (callback.is_none()) {
                self.set_data_received_callback(nullptr);
            } else {
                py::function func = py::cast<py::function>(callback);
                self.set_data_received_callback([func](const uint8_t* data, size_t length) {
                    py::gil_scoped_acquire acquire;
                    try {
                        py::bytes bytes_data(reinterpret_cast<const char*>(data), length);
                        func(bytes_data);
                    } catch (py::error_already_set& e) {
                        // Log error but don't crash the read thread
                        py::print("Error in data_received_callback:", e.what());
                    }
                });
            }
        }, py::arg("callback").none(true),
            "Set callback for received data. Callback signature: callback(data: bytes). Pass None to clear.")
        
        .def("set_connection_state_callback", [](ThreadedSerial& self, py::object callback) {
            if (callback.is_none()) {
                self.set_connection_state_callback(nullptr);
            } else {
                py::function func = py::cast<py::function>(callback);
                self.set_connection_state_callback([func](bool connected, const std::string& error) {
                    py::gil_scoped_acquire acquire;
                    try {
                        func(connected, error);
                    } catch (py::error_already_set& e) {
                        py::print("Error in connection_state_callback:", e.what());
                    }
                });
            }
        }, py::arg("callback").none(true),
            "Set callback for connection state changes. Callback signature: callback(connected: bool, error: str). Pass None to clear.")
        
        .def("set_rx_overflow_callback", [](ThreadedSerial& self, py::object callback) {
            if (callback.is_none()) {
                self.set_rx_overflow_callback(nullptr);
            } else {
                py::function func = py::cast<py::function>(callback);
                self.set_rx_overflow_callback([func](size_t bytes_dropped) {
                    py::gil_scoped_acquire acquire;
                    try {
                        func(bytes_dropped);
                    } catch (py::error_already_set& e) {
                        py::print("Error in rx_overflow_callback:", e.what());
                    }
                });
            }
        }, py::arg("callback").none(true),
            "Set callback for RX buffer overflow. Callback signature: callback(bytes_dropped: int). Pass None to clear.")
        
        .def("set_tx_overflow_callback", [](ThreadedSerial& self, py::object callback) {
            if (callback.is_none()) {
                self.set_tx_overflow_callback(nullptr);
            } else {
                py::function func = py::cast<py::function>(callback);
                self.set_tx_overflow_callback([func](size_t bytes_dropped) {
                    py::gil_scoped_acquire acquire;
                    try {
                        func(bytes_dropped);
                    } catch (py::error_already_set& e) {
                        py::print("Error in tx_overflow_callback:", e.what());
                    }
                });
            }
        }, py::arg("callback").none(true),
            "Set callback for TX buffer overflow. Callback signature: callback(bytes_dropped: int). Pass None to clear.")
        
        .def("clear_rx_buffer", &ThreadedSerial::clear_rx_buffer,
            "Clear the RX buffer")
        .def("clear_tx_buffer", &ThreadedSerial::clear_tx_buffer,
            "Clear the TX buffer")
        .def("flush", &ThreadedSerial::flush, py::arg("timeout_ms") = 0,
            "Flush the TX buffer (block until all data is written)")
        .def("get_port", &ThreadedSerial::get_port,
            "Get the configured port path")
        .def("get_baud_rate", &ThreadedSerial::get_baud_rate,
            "Get the configured baud rate")
        .def("reset_callback_metrics", &ThreadedSerial::reset_callback_metrics,
            "Reset callback performance metrics")
        .def("get_last_error", &ThreadedSerial::get_last_error,
            "Get the last error message")
        
        // Context manager support
        .def("__enter__", [](ThreadedSerial& self) -> ThreadedSerial& {
            self.start();
            return self;
        })
        .def("__exit__", [](ThreadedSerial& self, py::object, py::object, py::object) {
            self.stop();
        })
        
        .def("__repr__", [](const ThreadedSerial& s) {
            return "<ThreadedSerial port='" + s.get_port() +
                   "' baud=" + std::to_string(s.get_baud_rate()) +
                   " running=" + (s.is_running() ? "True" : "False") + ">";
        });

    // Module-level constant
    m.attr("ENV_SERIAL_PORT") = ENV_SERIAL_PORT;
}
