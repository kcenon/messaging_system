# Messaging System

**Status: experimental** | **Source version:** 1.0.0 (no tagged release published yet)

[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](https://isocpp.org/std/the-standard)
[![CI](https://github.com/kcenon/messaging_system/actions/workflows/ci.yml/badge.svg)](https://github.com/kcenon/messaging_system/actions/workflows/ci.yml)
[![Coverage](https://github.com/kcenon/messaging_system/actions/workflows/coverage.yml/badge.svg)](https://github.com/kcenon/messaging_system/actions/workflows/coverage.yml)
[![Static Analysis](https://github.com/kcenon/messaging_system/actions/workflows/static-analysis.yml/badge.svg)](https://github.com/kcenon/messaging_system/actions/workflows/static-analysis.yml)
[![License](https://img.shields.io/github/license/kcenon/messaging_system)](LICENSE)

> **Language:** **English** | [한국어](README.kr.md)

## Overview

`messaging_system` is an **experimental** C++20 messaging infrastructure library in the [kcenon](https://github.com/kcenon) ecosystem providing topic-based pub/sub (`message_bus`, `topic_router`), request/reply, event streaming, pipes-and-filters pipelines, task scheduling, and Zero-Asio HTTP/WebSocket transports migrated onto `network_system` v1.0.0 and `container_system` v1.0.0 (`#253`).

> **Experimental Status Notice:** No official release tag has been published yet and public APIs remain subject to change prior to `v1.0.0`. Benchmark methodology and measured figures are maintained separately in [docs/BENCHMARKS.md](docs/BENCHMARKS.md).

## Key Features

- **Core Messaging**: `message_bus`, wildcard `topic_router` (`*`, `#`), thread-safe priority `message_queue`, dead-letter queues, and container-based `message_serializer`.
- **Patterns**: Pub/Sub (`publisher`, `subscriber`), Request/Reply, Event Streaming, Message Pipeline, and scheduled task queues (`cron_parser`, fuzzed in `#255`).
- **Backends & Transports**: `standalone_backend` and `integration_backend` (`IExecutor`), plus Zero-Asio HTTP and WebSocket transport adapters (`KCENON_WITH_NETWORK_SYSTEM=ON`).
- **Observability & Stability**: Optional `monitoring_system` collector (`MESSAGING_ENABLE_MONITORING=ON`), `logger_system` integration (`MESSAGING_ENABLE_LOGGING=ON`), libFuzzer harnesses, A/B perf CI, and diagnostic soak CI (`#254`, `#255`, `#257`, `#259`).
- **C++20 Modules (Experimental)**: Optional `kcenon::messaging_modules` target (`MESSAGING_BUILD_MODULES=ON`, CMake 3.28+).

## Quick Start

### Requirements

| Dependency | Version | Required | Notes |
|------------|---------|----------|-------|
| C++20 Compiler | GCC 13+ / Clang 16+ / Apple Clang 15+ / MSVC 2022+ | Yes | Verified on Ubuntu 24.04, macOS 15, Windows 2022 |
| CMake | 3.20+ (minimum declared 3.16; 3.28+ for modules) | Yes | Build system |
| kcenon Ecosystem | `common_system`, `thread_system`, `container_system`, `logger_system` | Yes | Required dependencies |
| [network_system](https://github.com/kcenon/network_system) | v1.0.0 (Zero-Asio) | Optional | Enabled by default (`KCENON_WITH_NETWORK_SYSTEM=ON`) |
| [monitoring_system](https://github.com/kcenon/monitoring_system) | latest | Optional | Enabled by default (`MESSAGING_ENABLE_MONITORING=ON`) |
| OpenSSL | 3.x | Optional | Note: `vcpkg.json` currently pins `openssl` `3.4.1`, whereas `network_system` v1.0.0 targets OpenSSL 3.5+ when TLS is enabled (`MESSAGING_ENABLE_TLS=ON`) |

### Building from Source

```bash
# Using local sibling checkouts (common_system, thread_system, container_system, logger_system, network_system, monitoring_system)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DMESSAGING_USE_LOCAL_SYSTEMS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure

# Or using FetchContent (for local build/test; install rules are disabled in FetchContent mode)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DMESSAGING_USE_FETCHCONTENT=ON
cmake --build build --parallel
```

> **Install Note:** `CMakeLists.txt` disables `cmake --install` when `MESSAGING_USE_FETCHCONTENT=ON` because FetchContent targets cannot be exported. To install `messaging_system` as a CMake package, configure with `MESSAGING_USE_FETCHCONTENT=OFF` against installed/vcpkg dependencies, then run `cmake --install build`.

### Consuming via CMake

```cmake
find_package(messaging_system CONFIG REQUIRED)
target_link_libraries(your_target PRIVATE MessagingSystem::messaging_system_core)
```

### Basic Pub/Sub Example (`examples/patterns/pub_sub/example_pub_sub.cpp`)

```cpp
#include <kcenon/messaging/backends/standalone_backend.h>
#include <kcenon/messaging/patterns/pub_sub.h>

#include <atomic>
#include <iostream>
#include <memory>

using namespace kcenon;
using namespace kcenon::messaging;
using namespace kcenon::messaging::patterns;

int main() {
    auto backend = std::make_shared<standalone_backend>(2);
    message_bus_config config;
    config.worker_threads = 2;
    config.queue_capacity = 100;

    auto bus = std::make_shared<message_bus>(backend, config);
    if (!bus->start().is_ok()) {
        return 1;
    }

    subscriber sub(bus);
    std::atomic<int> count{0};
    auto sub_res = sub.subscribe("events.user.*", [&count](const message& msg) {
        ++count;
        std::cout << "Received: " << msg.metadata().topic << "\n";
        return common::ok();
    });

    if (sub_res.is_ok()) {
        message msg("events.user.created");
        (void)bus->publish(msg);
    }

    (void)bus->stop();
    return 0;
}
```

## Build Options

| Option | Default | Description |
|--------|---------|-------------|
| `MESSAGING_USE_EXTERNAL_SYSTEMS` | `ON` | Discover installed / vcpkg ecosystem packages |
| `MESSAGING_USE_LOCAL_SYSTEMS` | `OFF` | Use sibling source directories |
| `MESSAGING_USE_FETCHCONTENT` | `OFF` | Fetch ecosystem dependencies via FetchContent (disables `install()`) |
| `KCENON_WITH_NETWORK_SYSTEM` | `ON` | Enable `network_system` HTTP/WebSocket transport adapters |
| `MESSAGING_ENABLE_MONITORING` | `ON` | Enable `monitoring_system` metrics collector integration |
| `MESSAGING_ENABLE_LOGGING` | `ON` | Enable `logger_system` integration |
| `MESSAGING_ENABLE_TLS` | `OFF` | Enable TLS/SSL support |
| `MESSAGING_ENABLE_TRACING` | `ON` | Enable distributed tracing context |
| `MESSAGING_ENABLE_HEALTH_CHECKS` | `ON` | Enable health checks and circuit breakers |
| `MESSAGING_USE_LOCKFREE` | `OFF` | Enable lock-free queue structures |
| `MESSAGING_BUILD_TESTS` | `ON` | Build unit tests |
| `MESSAGING_BUILD_INTEGRATION_TESTS` | `ON` | Build integration tests |
| `MESSAGING_BUILD_EXAMPLES` | `ON` | Build example applications |
| `MESSAGING_BUILD_BENCHMARKS` | `OFF` | Build benchmark targets |
| `MESSAGING_BUILD_MODULES` | `OFF` | Build experimental C++20 module target (`kcenon::messaging_modules`) |

The `isolated` CMake preset (`cmake --preset isolated`) disables optional `network_system` and `monitoring_system` dependencies (`KCENON_WITH_NETWORK_SYSTEM=OFF`, `MESSAGING_ENABLE_MONITORING=OFF`) to verify standalone fallback paths.

## Ecosystem Integration

`messaging_system` sits at **Tier 5** (`experimental`) of the 14-repository kcenon C++20 ecosystem, depending on `common_system`, `thread_system`, `container_system`, `logger_system`, and optionally `monitoring_system` and `network_system`. `pacs_bridge` optionally integrates `messaging_system`.

See [docs/ECOSYSTEM.md](docs/ECOSYSTEM.md) for the dependency matrix and [kcenon Ecosystem Overview](https://github.com/kcenon/common_system/blob/main/docs/ECOSYSTEM_OVERVIEW.md) for the full 14-repository catalog.

## Documentation

| Document | Description |
|----------|-------------|
| [Architecture](docs/architecture.md) | Message bus, router, backend, and transport design |
| [API Reference](docs/API_REFERENCE.md) | Public classes, patterns, and error codes |
| [Features](docs/FEATURES.md) | Feature overview and messaging patterns |
| [Benchmarks](docs/BENCHMARKS.md) | Reproducible benchmark suites and methodology |
| [Project Structure](docs/PROJECT_STRUCTURE.md) | Directory layout and module boundaries |
| [Ecosystem Integration](docs/ECOSYSTEM.md) | Position in the 14-repository kcenon ecosystem |
| [Changelog](CHANGELOG.md) | Recent development history |
| [Documentation Index](docs/README.md) | Full documentation registry |

## Contributing & License

Contributions are welcome via Pull Request; see [docs/contributing/](docs/contributing/) and [GitHub Issues](https://github.com/kcenon/messaging_system/issues).

Licensed under the BSD 3-Clause License — see [LICENSE](LICENSE) for details.
