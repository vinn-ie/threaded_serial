/**
 * @file cpu_benchmark.cpp
 * @brief CPU consumption benchmarks for ThreadedSerial
 * 
 * Tests different configurations to measure CPU usage:
 * - Write thread idle sleep behavior
 * - Buffer sizes
 * - Data throughput patterns
 */

#include <threaded_serial/threaded_serial.hpp>
#include <chrono>
#include <iostream>
#include <iomanip>
#include <thread>
#include <vector>

#ifdef __APPLE__
#include <mach/mach.h>
#include <sys/resource.h>
#elif __linux__
#include <sys/resource.h>
#include <unistd.h>
#endif

using namespace threaded_serial;
using namespace std::chrono;

struct CPUMeasurement {
    double user_cpu_percent = 0.0;
    double system_cpu_percent = 0.0;
    double total_cpu_percent = 0.0;
};

class CPUMonitor {
public:
    void start() {
        start_time_ = steady_clock::now();
#ifdef __APPLE__
        struct rusage usage;
        getrusage(RUSAGE_SELF, &usage);
        start_user_ = timeval_to_ms(usage.ru_utime);
        start_sys_ = timeval_to_ms(usage.ru_stime);
#elif __linux__
        struct rusage usage;
        getrusage(RUSAGE_SELF, &usage);
        start_user_ = timeval_to_ms(usage.ru_utime);
        start_sys_ = timeval_to_ms(usage.ru_stime);
#endif
    }

    CPUMeasurement stop() {
        auto end_time = steady_clock::now();
        double wall_ms = duration<double, std::milli>(end_time - start_time_).count();

#ifdef __APPLE__
        struct rusage usage;
        getrusage(RUSAGE_SELF, &usage);
        double end_user = timeval_to_ms(usage.ru_utime);
        double end_sys = timeval_to_ms(usage.ru_stime);
#elif __linux__
        struct rusage usage;
        getrusage(RUSAGE_SELF, &usage);
        double end_user = timeval_to_ms(usage.ru_utime);
        double end_sys = timeval_to_ms(usage.ru_stime);
#else
        double end_user = start_user_;
        double end_sys = start_sys_;
#endif

        CPUMeasurement result;
        result.user_cpu_percent = ((end_user - start_user_) / wall_ms) * 100.0;
        result.system_cpu_percent = ((end_sys - start_sys_) / wall_ms) * 100.0;
        result.total_cpu_percent = result.user_cpu_percent + result.system_cpu_percent;
        
        return result;
    }

private:
    steady_clock::time_point start_time_;
    double start_user_ = 0.0;
    double start_sys_ = 0.0;

    double timeval_to_ms(const struct timeval& tv) {
        return tv.tv_sec * 1000.0 + tv.tv_usec / 1000.0;
    }
};

struct BenchmarkConfig {
    std::string name;
    size_t buffer_size;
    size_t write_chunk_size;
    size_t write_interval_us;  // Microseconds between writes
};

CPUMeasurement run_benchmark(const BenchmarkConfig& bench_config, int duration_sec) {
    ThreadedSerialConfig config;
    config.port = "/dev/null";  // Use /dev/null to avoid needing hardware
    config.baud_rate = 115200;
    config.rx_buffer_size = bench_config.buffer_size;
    config.tx_buffer_size = bench_config.buffer_size;

    // Suppress connection errors
    config.connection_state_callback = [](bool, const std::string&) {};

    ThreadedSerial serial(config);
    
    // Try to start (will fail on /dev/null but threads will start)
    serial.start();

    // Generate dummy data
    std::vector<uint8_t> data(bench_config.write_chunk_size);
    for (size_t i = 0; i < data.size(); i++) {
        data[i] = static_cast<uint8_t>(i & 0xFF);
    }

    CPUMonitor monitor;
    monitor.start();

    auto end_time = steady_clock::now() + seconds(duration_sec);
    
    // Write pattern
    while (steady_clock::now() < end_time) {
        serial.write(data.data(), data.size());
        
        if (bench_config.write_interval_us > 0) {
            std::this_thread::sleep_for(microseconds(bench_config.write_interval_us));
        }
    }

    auto result = monitor.stop();
    
    serial.stop();
    
    return result;
}

int main() {
    std::cout << "ThreadedSerial CPU Benchmark\n";
    std::cout << "=============================\n\n";

    const int duration_sec = 3;

    std::vector<BenchmarkConfig> benchmarks = {
        // Test 1: Idle threads (no writes)
        {"Idle threads (no activity)", 4096, 64, 100000},
        
        // Buffer sizes
        {"Small buffers (1KB)", 1024, 64, 1000},
        {"Medium buffers (4KB)", 4096, 64, 1000},
        {"Large buffers (16KB)", 16384, 64, 1000},
        
        // Write patterns
        {"High frequency writes", 4096, 64, 100},
        {"Low frequency writes", 4096, 64, 10000},
        {"Burst writes", 4096, 256, 500},
    };

    std::vector<CPUMeasurement> results;
    
    for (const auto& bench : benchmarks) {
        std::cout << "Running: " << bench.name << "..." << std::flush;
        
        auto result = run_benchmark(bench, duration_sec);
        results.push_back(result);
        
        std::cout << " Done\n";
        std::cout << "  User CPU: " << std::fixed << std::setprecision(2) 
                  << result.user_cpu_percent << "%\n";
        std::cout << "  System CPU: " << result.system_cpu_percent << "%\n";
        std::cout << "  Total CPU: " << result.total_cpu_percent << "%\n\n";
        
        // Brief pause between benchmarks
        std::this_thread::sleep_for(milliseconds(500));
    }

    // Summary
    std::cout << "\nSummary\n";
    std::cout << "-------\n";
    for (size_t i = 0; i < benchmarks.size(); i++) {
        std::cout << benchmarks[i].name << ": " 
                  << std::fixed << std::setprecision(2)
                  << results[i].total_cpu_percent << "% CPU\n";
    }

    return 0;
}
