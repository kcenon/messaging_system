---
doc_id: "MSG-PERF-002"
doc_title: "Messaging System Performance Benchmarks"
doc_version: "1.2.0"
doc_date: "2026-12-20"
doc_status: "Released"
project: "messaging_system"
category: "PERF"
---

# Messaging System Performance Benchmarks

> **Language:** **English** | [한국어](BENCHMARKS.kr.md)

**Baseline Version**: 1.2.0 (`f8fc2cd`, `#267-#269`)
**Last Updated**: 2026-12-20

---

## Executive Summary

This document summarizes reproducible benchmark suites and measured 5-run median results for `messaging_system` (see [Performance Baseline](performance/BASELINE.md) for the full pre/post optimization tables and Tier 0-4 revalidation record).

**Reference Platform**: Apple M1 (8-core, `arm64`), 8 GB RAM, macOS 27.2.1, Apple Clang 21.0.0 (`Release`, `-O3 -DNDEBUG`)

**Measured Highlights (5-Run Medians, `BASELINE.md` v1.2.0)**:
- **Message Creation**: `0.099 us` (`13.56M ops/sec` throughput)
- **Queue Enqueue / Dequeue**: `0.076 us` / `0.064 us` (`17.31M ops/sec` enqueue throughput)
- **Topic Routing**: `0.052 us` single subscriber, `0.092 us` wildcard (`25.97M ops/sec` router throughput)
- **Handler Dispatch**: `7.343 us` (`3.14x` speedup over prior baseline)
- **Task Queue**: `2.32M ops/sec` enqueue and dequeue throughput
- **Single Worker (empty task)**: `823K ops/sec` (`823,203 ops/sec`)
- **Executor Roundtrip Dispatch (4w, 10k jobs)**: `3.869 us` (`3.03M ops/sec` batch dispatch)

---

## Table of Contents

1. [Core Performance Summary](#core-performance-summary)
2. [Message Creation Benchmarks](#message-creation-benchmarks)
3. [Queue Performance](#queue-performance)
4. [Topic Router Performance](#topic-router-performance)
5. [Task Module and Backend Executor Performance](#task-module-and-backend-executor-performance)
6. [Running Benchmarks](#running-benchmarks)
7. [Continuous Performance Monitoring](#continuous-performance-monitoring)
8. [Feature Comparison](#feature-comparison)

---

## Core Performance Summary

Measured out-of-tree against Tier 0-4 `main` checkouts (`thread_system` P0-P3 `1e025c97`, `container_system` `6d315e3e`, `network_system` `6cfb13a4`) with `-DMESSAGING_BUILD_BENCHMARKS=ON -DMESSAGING_USE_LOCAL_SYSTEMS=ON`.

| Component | Operation | 5-Run Median | Source Target |
|-----------|-----------|--------------|---------------|
| **Message** | Basic Creation | `0.099 us` (`13,561,621 ops/sec`) | `bench_message_creation` |
| **Message Queue** | Enqueue | `0.076 us` (`17,305,155 ops/sec`) | `bench_message_queue` |
| **Message Queue** | Dequeue | `0.064 us` | `bench_message_queue` |
| **Topic Router** | Single Subscriber Route | `0.052 us` (`25,973,183 ops/sec`) | `bench_topic_router` |
| **Topic Router** | Wildcard Route (`*`, `#`) | `0.092 us` | `bench_topic_router` |
| **Task Worker** | Handler Dispatch | `7.343 us` (`823,203 ops/sec` 1w empty) | `bench_worker_throughput` |
| **Task Queue** | Enqueue / Dequeue | `2,323,173` / `2,319,652 ops/sec` | `bench_task_queue` |
| **Standalone Backend** | Executor Roundtrip (4w) | `3.869 us` (`3,029,576 ops/sec` batch) | `standalone_backend` |

---

## Message Creation Benchmarks

`bench_message_creation` (5-run medians):

| Metric | Prior (`e8422dd`) | Current (`1e025c97` Tier 0-4) | Delta |
|--------|-------------------|-------------------------------|-------|
| Basic Message Creation | `0.105 us` | `0.099 us` (`0.000099 ms`) | -5.7% |
| Message with Metadata | `0.101 us` | `0.094 us` (`0.000094 ms`) | -6.9% |
| Message with Full Metadata | `0.169 us` | `0.161 us` (`0.000161 ms`) | -4.7% |
| Message Copy | `0.026 us` | `0.041 us` (`0.000041 ms`) | +57.7% |
| Message Creation Throughput | `12,652,089 ops/sec` | `13,561,621 ops/sec` | +7.2% |

---

## Queue Performance

`bench_message_queue` (5-run medians):

| Metric | Prior (`e8422dd`) | Current (`1e025c97` Tier 0-4) | Delta |
|--------|-------------------|-------------------------------|-------|
| Queue Enqueue | `0.081 us` | `0.076 us` (`0.000076 ms`) | -6.2% |
| Queue Dequeue | `0.069 us` | `0.064 us` (`0.000064 ms`) | -7.2% |
| Priority Queue Enqueue | `0.122 us` | `0.113 us` (`0.000113 ms`) | -7.4% |
| Queue Enqueue Throughput | `11,762,457 ops/sec` | `17,305,155 ops/sec` | +47.1% |
| Concurrent Enqueue/Dequeue | -- | `12,837,382 ops/sec` | -- |

---

## Topic Router Performance

`bench_topic_router` (5-run medians):

| Metric | Prior (`e8422dd`) | Current (`1e025c97` Tier 0-4) | Delta |
|--------|-------------------|-------------------------------|-------|
| Router Subscribe | `0.159 us` | `0.142 us` (`0.000142 ms`) | -10.7% |
| Route to Single Subscriber | `0.054 us` | `0.052 us` (`0.000052 ms`) | -3.7% |
| Route with Wildcards | `0.094 us` | `0.092 us` (`0.000092 ms`) | -2.1% |
| Route to 10 Subscribers | `0.061 us` | `0.059 us` (`0.000059 ms`) | -3.3% |
| Complex Routing | `0.178 us` | `0.170 us` (`0.000170 ms`) | -4.5% |
| Router Throughput | `28,161,740 ops/sec` | `25,973,183 ops/sec` | -7.8% |

---

## Task Module and Backend Executor Performance

`bench_worker_throughput`, `bench_task_queue`, `bench_result_backend` (5-run medians):

| Metric | Prior (`e8422dd`) | Current (`1e025c97` Tier 0-4) | Delta |
|--------|-------------------|-------------------------------|-------|
| Handler Dispatch | `23.022 us` | `7.343 us` (`0.007343 ms`) | -68.1% (`3.14x`) |
| Wait For Result | `170.645 us` | `145.699 us` (`0.145699 ms`) | -14.6% (`1.17x`) |
| Single Worker (empty task) | `883,887 ops/sec` | `823,203 ops/sec` | -6.9% |
| Worker Scalability (1w) | `665,282 tasks/sec` | `799,592 tasks/sec` | +20.2% |
| Worker Scalability (2w) | `367,685 tasks/sec` | `799,171 tasks/sec` | +117.4% (`2.17x`) |
| Worker Scalability (4w) | `396,180 tasks/sec` | `399,597 tasks/sec` | +0.9% |
| Worker Scalability (8w) | `183,939 tasks/sec` | `209,168 tasks/sec` | +13.7% |
| Mixed Workload Overall | `102,628 tasks/sec` | `136,306 tasks/sec` | +32.8% |
| Task Queue Enqueue Throughput | `1,766,475 ops/sec` | `2,323,173 ops/sec` | +31.5% |
| Task Queue Dequeue Throughput | `1,653,526 ops/sec` | `2,319,652 ops/sec` | +40.3% |

### Standalone Backend Executor (`thread_pool_executor`, 4 Workers)

| Metric | Pre-Optimization (`shared_ptr<promise>`) | Current (Embedded `promise` + P0-P3) | Speedup |
|--------|------------------------------------------|--------------------------------------|---------|
| Executor Roundtrip Dispatch (Mean, 10k jobs) | `14.435 us` | `3.869 us` (`0.003869 ms`) | `3.73x` |
| Executor Batch Dispatch (4w, 50k jobs) | `1,311,308 ops/sec` | `3,029,576 ops/sec` | `2.31x` |

### Verification Status

`171/171` active CTest cases pass (`4` pre-existing `DISABLED_`, `0` failures) in Release (`-O3 -DNDEBUG`), Debug ASan+UBSan, and Debug TSan.

---

## Running Benchmarks

```bash
cmake -S . -B build_release -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DMESSAGING_BUILD_BENCHMARKS=ON \
  -DMESSAGING_BUILD_TESTS=ON \
  -DMESSAGING_USE_LOCAL_SYSTEMS=ON \
  -DKCENON_NETWORK_ENABLE_TLS=OFF
cmake --build build_release --parallel

# Core messaging benchmarks
./build_release/test/benchmarks/bench_message_creation
./build_release/test/benchmarks/bench_message_queue
./build_release/test/benchmarks/bench_topic_router
./build_release/test/benchmarks/bench_pub_sub_throughput
./build_release/test/benchmarks/bench_request_reply_latency

# Task module benchmarks
./build_release/test/benchmarks/bench_task_queue
./build_release/test/benchmarks/bench_worker_throughput
./build_release/test/benchmarks/bench_result_backend
./build_release/test/benchmarks/bench_scheduler
```

---

## Continuous Performance Monitoring

The [Performance Regression workflow](../.github/workflows/performance-regression.yml) runs interleaved A/B comparisons of `bench_message_creation`, `bench_message_queue`, and `bench_topic_router` (5 repetitions) against `main` with a 10% regression threshold.

For full optimization history and raw deltas, see [Performance Baseline](performance/BASELINE.md).

---

## Feature Comparison

| Feature | `messaging_system` | RabbitMQ | Kafka | Redis |
|---------|--------------------|----------|-------|-------|
| **In-Process** | Yes | No | No | No |
| **Persistence** | Optional | Yes | Yes | Optional |
| **Clustering** | No | Yes | Yes | Yes |

> Note: Cross-broker latency and throughput numbers are omitted because this repository does not run side-by-side benchmarks against external message brokers; `messaging_system` targets in-process C++20 messaging and task execution.

---

## Related Documentation

- [Performance Baseline](performance/BASELINE.md)
- [Architecture](ARCHITECTURE.md)
- [Production Quality](PRODUCTION_QUALITY.md)
