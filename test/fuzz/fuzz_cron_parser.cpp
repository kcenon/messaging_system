/**
 * @file fuzz_cron_parser.cpp
 * @brief libFuzzer target for messaging_system cron_parser
 */

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>

#include <kcenon/messaging/task/cron_parser.h>

using namespace kcenon::messaging::task;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    // Bound input size to avoid pathological O(n) string splits on huge buffers
    if (size > 512) {
        size = 512;
    }

    std::string expr_str(reinterpret_cast<const char*>(data), size);

    (void)cron_parser::is_valid(expr_str);

    auto parsed = cron_parser::parse(expr_str);
    if (parsed.is_ok()) {
        const auto& expr = parsed.value();
        auto formatted = cron_parser::to_string(expr);
        (void)cron_parser::parse(formatted);

        // Compute next run time from a fixed deterministic reference point
        auto ref_time = std::chrono::system_clock::time_point{
            std::chrono::seconds{1735689600}};  // 2025-01-01 00:00:00 UTC
        (void)cron_parser::next_run_time(expr, ref_time);
    }

    return 0;
}
