// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/logging.hpp>

#include <spdlog/sinks/null_sink.h>

#ifdef SPDLOG_USE_STD_FORMAT
#define FMT_HEADER_ONLY
#include <spdlog/fmt/bundled/format.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <iostream>
#include <iterator>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <utility>

#if !defined(__cpp_lib_format) || __cpp_lib_format < 202207L
#error "The logging benchmark requires checked C++23 std::format"
#endif

#ifdef LOGIC_BENCH_WRAP_ALLOCATORS
extern "C" void* __real_malloc(std::size_t size);
extern "C" void* __real_calloc(std::size_t count, std::size_t size);
extern "C" void* __real_realloc(void* pointer, std::size_t size);
#endif

namespace
{

constinit std::atomic<bool> count_allocations{false};
constinit std::atomic<std::uint64_t> allocation_count{0};

void record_allocation()
{
    if (count_allocations.load(std::memory_order_relaxed))
    {
        allocation_count.fetch_add(1, std::memory_order_relaxed);
    }
}

void* allocate(std::size_t size)
{
    for (;;)
    {
        void* result = nullptr;
#ifdef LOGIC_BENCH_WRAP_ALLOCATORS
        result = __real_malloc(size == 0 ? 1 : size);
#else
        result = std::malloc(size == 0 ? 1 : size);
#endif
        if (result != nullptr)
        {
            record_allocation();
            return result;
        }
        const auto handler = std::get_new_handler();
        if (handler == nullptr)
        {
            throw std::bad_alloc{};
        }
        handler();
    }
}

void* allocate_aligned(std::size_t size, std::size_t alignment)
{
    for (;;)
    {
        void* result = nullptr;
        if (posix_memalign(&result, alignment, size == 0 ? alignment : size) == 0)
        {
            record_allocation();
            return result;
        }
        const auto handler = std::get_new_handler();
        if (handler == nullptr)
        {
            throw std::bad_alloc{};
        }
        handler();
    }
}

struct Result
{
    double nanoseconds_per_operation;
    double operations_per_second;
    double p50_nanoseconds;
    double p95_nanoseconds;
    double p99_nanoseconds;
    double allocations_per_operation;
};

void do_not_optimize(std::uint64_t value)
{
    asm volatile("" : : "g"(value) : "memory");
}

template <typename Function> Result measure(std::uint64_t iterations, Function&& function)
{
    for (std::uint64_t index = 0; index < 1000; ++index)
    {
        do_not_optimize(index);
        function(index);
    }

    const auto start = std::chrono::steady_clock::now();
    for (std::uint64_t index = 0; index < iterations; ++index)
    {
        do_not_optimize(index);
        function(index);
    }
    const auto finish = std::chrono::steady_clock::now();
    const auto elapsed = std::chrono::duration<double, std::nano>(finish - start).count();
    const double nanoseconds_per_operation = elapsed / static_cast<double>(iterations);

    constexpr std::uint64_t batch_size = 64;
    std::array<double, 128> latency_samples{};
    for (std::size_t sample = 0; sample < latency_samples.size(); ++sample)
    {
        const auto batch_start = std::chrono::steady_clock::now();
        for (std::uint64_t index = 0; index < batch_size; ++index)
        {
            const auto iteration = sample * batch_size + index;
            do_not_optimize(iteration);
            function(iteration);
        }
        const auto batch_finish = std::chrono::steady_clock::now();
        latency_samples[sample] =
            std::chrono::duration<double, std::nano>(batch_finish - batch_start).count() /
            static_cast<double>(batch_size);
    }
    std::sort(latency_samples.begin(), latency_samples.end());

    constexpr std::uint64_t allocation_iterations = 1000;
    allocation_count.store(0, std::memory_order_relaxed);
    count_allocations.store(true, std::memory_order_relaxed);
    for (std::uint64_t index = 0; index < allocation_iterations; ++index)
    {
        do_not_optimize(index);
        function(index);
    }
    count_allocations.store(false, std::memory_order_relaxed);
    const double allocations_per_operation =
        static_cast<double>(allocation_count.load(std::memory_order_relaxed)) /
        static_cast<double>(allocation_iterations);

    return {
        nanoseconds_per_operation,
        1'000'000'000.0 / nanoseconds_per_operation,
        latency_samples[latency_samples.size() / 2],
        latency_samples[latency_samples.size() * 95 / 100],
        latency_samples[latency_samples.size() * 99 / 100],
        allocations_per_operation,
    };
}

void print_result(std::string_view scenario, std::string_view message_size, const Result& result)
{
    std::cout << scenario << ',' << message_size << ',' << result.nanoseconds_per_operation << ','
              << result.operations_per_second << ',' << result.p50_nanoseconds << ','
              << result.p95_nanoseconds << ',' << result.p99_nanoseconds << ','
              << result.allocations_per_operation << '\n';
}

template <typename Function>
void run_case(std::string_view name, std::string_view message_size, std::uint64_t iterations,
              Function&& function)
{
    print_result(name, message_size, measure(iterations, std::forward<Function>(function)));
}

} // namespace

void* operator new(std::size_t size)
{
    return allocate(size);
}

void* operator new[](std::size_t size)
{
    return allocate(size);
}

void* operator new(std::size_t size, std::align_val_t alignment)
{
    return allocate_aligned(size, static_cast<std::size_t>(alignment));
}

void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return allocate_aligned(size, static_cast<std::size_t>(alignment));
}

void operator delete(void* pointer) noexcept
{
    std::free(pointer);
}

void operator delete[](void* pointer) noexcept
{
    std::free(pointer);
}

void operator delete(void* pointer, std::size_t) noexcept
{
    std::free(pointer);
}

void operator delete[](void* pointer, std::size_t) noexcept
{
    std::free(pointer);
}

void operator delete(void* pointer, std::align_val_t) noexcept
{
    std::free(pointer);
}

void operator delete[](void* pointer, std::align_val_t) noexcept
{
    std::free(pointer);
}

void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept
{
    std::free(pointer);
}

void operator delete[](void* pointer, std::size_t, std::align_val_t) noexcept
{
    std::free(pointer);
}

int main(int argc, char** argv)
{
    const auto iterations = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 50000;
    if (iterations == 0)
    {
        std::cerr << "Usage: logging-bench [positive-iteration-count]\n";
        return EXIT_FAILURE;
    }

    logic_compat::initialize_logging();
    auto sink = std::make_shared<spdlog::sinks::null_sink_mt>();
    auto logger = std::make_shared<spdlog::logger>("logging-bench", sink);
    spdlog::set_default_logger(logger);
    logger->set_level(spdlog::level::info);

    std::string small_text = "x86_64";
    std::string large_text(1024, 'x');
    std::string standard_buffer;
    standard_buffer.reserve(2048);
    fmt::memory_buffer fmt_buffer;
    fmt_buffer.reserve(2048);

    std::cout << "# compiler=" << __VERSION__ << ",fmt=" << FMT_VERSION
              << ",spdlog=" << SPDLOG_VER_MAJOR << '.' << SPDLOG_VER_MINOR << '.'
              << SPDLOG_VER_PATCH << ",active_level=" << SPDLOG_ACTIVE_LEVEL;
#ifdef SPDLOG_USE_STD_FORMAT
    std::cout << ",backend=std\n";
#else
    std::cout << ",backend=fmt\n";
#endif
    std::cout << "scenario,message,ns_per_op,ops_per_second,p50_ns,p95_ns,p99_ns,heap_alloc_calls_"
                 "per_op\n";

    const auto run_scenarios = [&](std::string_view size_name, std::string_view text)
    {
        run_case("direct_spdlog", size_name, iterations,
                 [&](std::uint64_t index)
                 {
                     logger->info("id={} rate={:.3f} text={}", index, 3.14159, text);
                 });
        run_case("project_wrapper", size_name, iterations,
                 [&](std::uint64_t index)
                 {
                     logic_compat::log_info("id={} rate={:.3f} text={}", index, 3.14159, text);
                 });
        run_case("std_format_then_sink", size_name, iterations,
                 [&](std::uint64_t index)
                 {
                     const auto message =
                         std::format("id={} rate={:.3f} text={}", index, 3.14159, text);
                     logger->log(spdlog::level::info,
                                 spdlog::string_view_t(message.data(), message.size()));
                 });
        run_case("std_format_to_reused_string", size_name, iterations,
                 [&](std::uint64_t index)
                 {
                     std::format_to(std::back_inserter(standard_buffer),
                                    "id={} rate={:.3f} text={}", index, 3.14159, text);
                     logger->log(
                         spdlog::level::info,
                         spdlog::string_view_t(standard_buffer.data(), standard_buffer.size()));
                     standard_buffer.clear();
                 });
        run_case("fmt_format_to_reused_buffer", size_name, iterations,
                 [&](std::uint64_t index)
                 {
                     fmt::format_to(std::back_inserter(fmt_buffer), "id={} rate={:.3f} text={}",
                                    index, 3.14159, text);
                     logger->log(spdlog::level::info,
                                 spdlog::string_view_t(fmt_buffer.data(), fmt_buffer.size()));
                     fmt_buffer.clear();
                 });
        logger->set_level(spdlog::level::off);
        run_case("disabled_direct_spdlog", size_name, iterations,
                 [&](std::uint64_t index)
                 {
                     logger->info("id={} rate={:.3f} text={}", index, 3.14159, text);
                 });
        run_case("disabled_project_wrapper", size_name, iterations,
                 [&](std::uint64_t index)
                 {
                     logic_compat::log_info("id={} rate={:.3f} text={}", index, 3.14159, text);
                 });
        std::uint64_t evaluated_arguments = 0;
        for (std::uint64_t index = 0; index < iterations; ++index)
        {
            LOGIC_COMPAT_DEBUG("evaluated={}", ++evaluated_arguments);
        }
        logger->set_level(spdlog::level::info);
        std::cout << "# " << size_name
                  << " compiletime_disabled_debug_argument_evaluations=" << evaluated_arguments
                  << '/' << iterations << '\n';
    };

    run_scenarios("small", small_text);
    run_scenarios("large", large_text);
    return EXIT_SUCCESS;
}

#ifdef LOGIC_BENCH_WRAP_ALLOCATORS
extern "C" void* __wrap_malloc(std::size_t size)
{
    void* result = __real_malloc(size);
    if (result != nullptr)
    {
        record_allocation();
    }
    return result;
}

extern "C" void* __wrap_calloc(std::size_t count, std::size_t size)
{
    void* result = __real_calloc(count, size);
    if (result != nullptr)
    {
        record_allocation();
    }
    return result;
}

extern "C" void* __wrap_realloc(void* pointer, std::size_t size)
{
    void* result = __real_realloc(pointer, size);
    if (result != nullptr)
    {
        record_allocation();
    }
    return result;
}
#endif
