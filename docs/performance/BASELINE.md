---
doc_id: "MSG-PERF-001"
doc_title: "Performance Baseline"
doc_version: "1.2.0"
doc_date: "2026-12-20"
doc_status: "Released"
project: "messaging_system"
category: "PERF"
---

# Performance Baseline

> **Language:** **English** | [한국어](BASELINE.kr.md)

**Version**: 1.2.0
**Last Updated**: 2026-12-20

---

## Overview

This document establishes performance baselines and pre/post-optimization benchmark measurements for `messaging_system` (issues #267, #268, #269) to enable regression detection across CI and local builds.

---

## Baseline Metrics (5-Run Medians)

### Message Creation (`bench_message_creation`)

| Metric | Pre-Optimization (`origin/main`) | Post-Optimization | Speedup |
|--------|----------------------------------|-------------------|---------|
| Basic Message Creation | 0.724 us (0.000724 ms) | 0.105 us (0.000105 ms) | 6.90x |
| Message with Metadata | 0.679 us (0.000679 ms) | 0.101 us (0.000101 ms) | 6.72x |
| Message with Full Metadata | 0.765 us (0.000765 ms) | 0.169 us (0.000169 ms) | 4.53x |
| Message Copy | 0.039 us (0.000039 ms) | 0.026 us (0.000026 ms) | 1.50x |
| Message Creation Throughput | 1,357,935 ops/sec | 12,652,089 ops/sec | 9.32x |

### Message Queue (`bench_message_queue`)

| Metric | Pre-Optimization (`origin/main`) | Post-Optimization | Speedup |
|--------|----------------------------------|-------------------|---------|
| Queue Enqueue | 0.083 us (0.000083 ms) | 0.081 us (0.000081 ms) | 1.02x |
| Queue Dequeue | 0.072 us (0.000072 ms) | 0.069 us (0.000069 ms) | 1.04x |
| Priority Queue Enqueue | 0.126 us (0.000126 ms) | 0.122 us (0.000122 ms) | 1.03x |
| Queue Enqueue Throughput | 7,914,601 ops/sec | 11,762,457 ops/sec | 1.49x |

### Topic Router (`bench_topic_router`)

| Metric | Pre-Optimization (`origin/main`) | Post-Optimization | Speedup |
|--------|----------------------------------|-------------------|---------|
| Router Subscribe | 0.735 us (0.000735 ms) | 0.159 us (0.000159 ms) | 4.62x |
| Route to Single Subscriber | 0.166 us (0.000166 ms) | 0.054 us (0.000054 ms) | 3.07x |
| Route with Wildcards | 0.863 us (0.000863 ms) | 0.094 us (0.000094 ms) | 9.18x |
| Route to 10 Subscribers | 0.598 us (0.000598 ms) | 0.061 us (0.000061 ms) | 9.80x |
| Complex Routing | 1.766 us (0.001766 ms) | 0.178 us (0.000178 ms) | 9.92x |
| Router Throughput | 6,983,708 ops/sec | 28,161,740 ops/sec | 4.03x |

### Worker Pool and Task Queue (`bench_worker_throughput`, `bench_task_queue`)

| Metric | Pre-Optimization (`origin/main`) | Post-Optimization | Speedup |
|--------|----------------------------------|-------------------|---------|
| Handler Dispatch | 1,658.565 us (1.658565 ms) | 23.022 us (0.023022 ms) | 72.04x |
| Wait For Result | 214.508 us (0.214508 ms) | 170.645 us (0.170645 ms) | 1.26x |
| Single Worker (empty task) | 34,057 ops/sec | 883,887 ops/sec | 25.95x |
| Worker Scalability (1w) | 40,768 tasks/sec | 665,282 tasks/sec | 16.32x |
| Worker Scalability (2w) | 114,901 tasks/sec | 367,685 tasks/sec | 3.20x |
| Worker Scalability (4w) | 245,820 tasks/sec | 396,180 tasks/sec | 1.61x |
| Mixed Workload Overall | 64,555 tasks/sec | 102,628 tasks/sec | 1.59x |
| Task Queue Enqueue Throughput | Timed out (5/5 runs) | 1,766,475 ops/sec | Unblocked |
| Task Queue Dequeue Throughput | Timed out (5/5 runs) | 1,653,526 ops/sec | Unblocked |

---

## Test Environment

### Reference Platform

- **CPU**: Apple M1 (8-core, arm64)
- **RAM**: 8 GB
- **OS**: macOS 27.2.1
- **Compiler**: Apple clang version 21.0.0 (`Release`, `-O3`)
- **Build Options**: `-DMESSAGING_BUILD_BENCHMARKS=ON -DMESSAGING_USE_LOCAL_SYSTEMS=ON -DKCENON_NETWORK_NO_TLS=ON`

---

## Benchmark Commands

```bash
# Configure out-of-tree Release build with benchmarks enabled
cmake -S . -B build_release -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DMESSAGING_BUILD_BENCHMARKS=ON \
  -DMESSAGING_BUILD_TESTS=ON \
  -DMESSAGING_USE_LOCAL_SYSTEMS=ON \
  -DKCENON_NETWORK_NO_TLS=ON
cmake --build build_release -j

# CI performance-regression binaries
./build_release/test/benchmarks/bench_message_creation
./build_release/test/benchmarks/bench_message_queue
./build_release/test/benchmarks/bench_topic_router

# Task worker and queue benchmarks
./build_release/test/benchmarks/bench_worker_throughput
./build_release/test/benchmarks/bench_task_queue
```

---

## Regression Detection

The `.github/workflows/performance-regression.yml` workflow compares 5 repetitions of `bench_message_creation`, `bench_message_queue`, and `bench_topic_router` against `main` with a 10% regression threshold.

---

## Historical Data

Performance history is tracked in CI artifacts, local A/B comparison snapshots, and the release entries below.

---

## Post-Tier-4 / `thread_system` P0-P3 (`1e025c97`) Re-measurement

Revalidated `messaging_system` out-of-tree against updated Tier 0-4 `main` checkouts (`common_system` `31978e90`, `thread_system` `1e025c97` with P0-P3, `logger_system` `aa67751e`, `container_system` `6d315e3e`, `database_system` `720ddf57`, `monitoring_system` `d6a8a073`, `network_system` `6cfb13a4`) on Apple M1 (8-core, `arm64`, 8 GB RAM, macOS 27.2.1, Apple Clang 21.0.0, Release `-O3 -DNDEBUG`).

### Tier 0-4 Integration Summary

- `standalone_backend` (`src/impl/backends/standalone_backend.cpp`) creates `kcenon::thread::thread_worker` instances on `kcenon::thread::thread_pool` and automatically inherits `thread_system` P0-P3 (`1e025c97`: TLS block job-ID allocation, lazy `enqueue_time_` diagnostics gating, deferred `cancellation_token` allocation, batch draining, bounded spinners, and proportional batch wakeups). `executor_job_wrapper` now embeds `std::promise<void>` directly (matching `thread_system` `future_job`) to eliminate the per-dispatch `std::shared_ptr<std::promise<void>>` heap allocation while preserving `IJob` `execute()` error and exception semantics.
- `task_pool_worker`, `delayed_task_worker`, and `scheduler_worker` inherit from `kcenon::thread::thread_base` and automatically inherit `thread_system` P0-P3's lock-free atomic `wake_interval_rep_` and fast continuation path.
- `topic_router::unsubscribe()` and `topic_router::clear()` (`src/impl/core/topic_router.cpp`) use a lock-free per-thread reader-slot two-epoch drain (zero RMWs on `route()`, reentrant-safe for callbacks) so `unsubscribe()` fences in-flight callbacks before returning.
- `http_transport` and `websocket_transport` guard null facade clients when `network_system` is built with `KCENON_NETWORK_ENABLE_TLS=OFF`, and `memory_result_backend::wait_for_result()` preserves stored failure messages alongside `messaging_error_category::task_failed`.

### Message Creation (`bench_message_creation`, 5-Run Medians)

| Metric | Prior `e8422dd` | Post-Tier-4 / P0-P3 (`1e025c97`) | Delta |
|--------|-----------------|----------------------------------|-------|
| Basic Message Creation | 0.105 us (0.000105 ms) | 0.099 us (0.000099 ms) | -5.7% |
| Message with Metadata | 0.101 us (0.000101 ms) | 0.094 us (0.000094 ms) | -6.9% |
| Message with Full Metadata | 0.169 us (0.000169 ms) | 0.161 us (0.000161 ms) | -4.7% |
| Message Copy | 0.026 us (0.000026 ms) | 0.041 us (0.000041 ms) | +57.7% |
| Message Creation Throughput | 12,652,089 ops/sec | 13,561,621 ops/sec | +7.2% |

### Message Queue (`bench_message_queue`, 5-Run Medians)

| Metric | Prior `e8422dd` | Post-Tier-4 / P0-P3 (`1e025c97`) | Delta |
|--------|-----------------|----------------------------------|-------|
| Queue Enqueue | 0.081 us (0.000081 ms) | 0.076 us (0.000076 ms) | -6.2% |
| Queue Dequeue | 0.069 us (0.000069 ms) | 0.064 us (0.000064 ms) | -7.2% |
| Priority Queue Enqueue | 0.122 us (0.000122 ms) | 0.113 us (0.000113 ms) | -7.4% |
| Queue Enqueue Throughput | 11,762,457 ops/sec | 17,305,155 ops/sec | +47.1% |
| Concurrent Enqueue/Dequeue | -- | 12,837,382 ops/sec | -- |

### Topic Router (`bench_topic_router`, 5-Run Medians)

| Metric | Prior `e8422dd` | Post-Tier-4 / P0-P3 (`1e025c97`) | Delta |
|--------|-----------------|----------------------------------|-------|
| Router Subscribe | 0.159 us (0.000159 ms) | 0.142 us (0.000142 ms) | -10.7% |
| Route to Single Subscriber | 0.054 us (0.000054 ms) | 0.052 us (0.000052 ms) | -3.7% |
| Route with Wildcards | 0.094 us (0.000094 ms) | 0.092 us (0.000092 ms) | -2.1% |
| Route to 10 Subscribers | 0.061 us (0.000061 ms) | 0.059 us (0.000059 ms) | -3.3% |
| Complex Routing | 0.178 us (0.000178 ms) | 0.170 us (0.000170 ms) | -4.5% |
| Router Throughput | 28,161,740 ops/sec | 25,973,183 ops/sec | -7.8% |

### Worker Pool, Task Queue, and Result Backend (`bench_worker_throughput`, `bench_task_queue`, `bench_result_backend`, 5-Run Medians)

| Metric | Prior `e8422dd` | Post-Tier-4 / P0-P3 (`1e025c97`) | Delta |
|--------|-----------------|----------------------------------|-------|
| Handler Dispatch | 23.022 us (0.023022 ms) | 7.343 us (0.007343 ms) | -68.1% (3.14x) |
| Wait For Result | 170.645 us (0.170645 ms) | 145.699 us (0.145699 ms) | -14.6% (1.17x) |
| Single Worker (empty task) | 883,887 ops/sec | 823,203 ops/sec | -6.9% |
| Worker Scalability (1w) | 665,282 tasks/sec | 799,592 tasks/sec | +20.2% |
| Worker Scalability (2w) | 367,685 tasks/sec | 799,171 tasks/sec | +117.4% (2.17x) |
| Worker Scalability (4w) | 396,180 tasks/sec | 399,597 tasks/sec | +0.9% |
| Worker Scalability (8w) | 183,939 tasks/sec | 209,168 tasks/sec | +13.7% |
| Mixed Workload Overall | 102,628 tasks/sec | 136,306 tasks/sec | +32.8% |
| Task Queue Enqueue Throughput | 1,766,475 ops/sec | 2,323,173 ops/sec | +31.5% |
| Task Queue Dequeue Throughput | 1,653,526 ops/sec | 2,319,652 ops/sec | +40.3% |

### Standalone Backend Executor (`thread_pool_executor`, 4 Workers)

Measured end-to-end via `standalone_backend::get_executor()->execute(std::unique_ptr<IJob>&&)` with `thread_system` P0-P3 (`1e025c97`):

| Metric | Pre-Optimization (`shared_ptr<promise>`, 1-Run) | Post-Optimization (Embedded `promise` + P0-P3, 5-Run Median) | Speedup |
|--------|-------------------------------------------------|---------------------------------------------------------------|---------|
| Executor Roundtrip Dispatch (Mean, 10k jobs) | 14.435 us (0.014435 ms) | 3.869 us (0.003869 ms) | 3.73x |
| Executor Batch Dispatch (4w, 50k jobs) | 1,311,308 ops/sec | 3,029,576 ops/sec | 2.31x |

### Verification Status

- Release (`-O3 -DNDEBUG`, `-DMESSAGING_USE_LOCAL_SYSTEMS=ON`): `171/171` active CTest cases passed (`4` pre-existing `DISABLED_`, `0` failures).
- Debug ASan+UBSan (`ASAN_OPTIONS=detect_container_overflow=0` for uninstrumented Homebrew `libgtest.a`): `171/171` active CTest cases passed (`0` failures, `0` sanitizer findings).
- Debug TSan: `171/171` active CTest cases passed (`0` failures, `0` data races).

---

## Historical Changes

| Date | Version | Change |
|------|---------|--------|
| 2026-12-20 | 1.1.0 | Initial performance baseline for issues #267, #268, #269 (`e8422dd`) |
| 2026-12-20 | 1.2.0 | Revalidated Release/ASan+UBSan/TSan suites and refreshed 5-run medians against final Tier 0-4 `main` (`thread_system` P0-P3 `1e025c97`), added `standalone_backend` embedded-promise optimization, and added lock-free reader-slot drain in `topic_router::unsubscribe()` |
