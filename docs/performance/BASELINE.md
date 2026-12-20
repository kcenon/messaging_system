---
doc_id: "MSG-PERF-001"
doc_title: "Performance Baseline"
doc_version: "1.1.0"
doc_date: "2026-12-20"
doc_status: "Released"
project: "messaging_system"
category: "PERF"
---

# Performance Baseline

**Version**: 1.1.0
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

Performance history is tracked in CI artifacts and local A/B comparison snapshots.
