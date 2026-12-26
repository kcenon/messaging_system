# Messaging System

**Status: experimental** | **Source version:** 2.0.0-alpha.1 (no tagged release published yet)

[![CI](https://github.com/kcenon/messaging_system/actions/workflows/ci.yml/badge.svg)](https://github.com/kcenon/messaging_system/actions/workflows/ci.yml)
[![Coverage](https://github.com/kcenon/messaging_system/actions/workflows/coverage.yml/badge.svg)](https://github.com/kcenon/messaging_system/actions/workflows/coverage.yml)
[![Static Analysis](https://github.com/kcenon/messaging_system/actions/workflows/static-analysis.yml/badge.svg)](https://github.com/kcenon/messaging_system/actions/workflows/static-analysis.yml)

> **Language:** **English** | [한국어](README.kr.md)

## Overview

`messaging_system` is an **experimental** C++20 messaging infrastructure library in the [kcenon](https://github.com/kcenon) ecosystem providing topic-based pub/sub (`message_bus`, `topic_router`), request/reply, event streaming, pipes-and-filters pipelines, distributed task queues, and Zero-Asio HTTP/WebSocket transports built on `network_system` and `container_system` (`#253`).

> **Experimental Status Notice:** No official release tag has been published yet and public APIs remain subject to change prior to `v2.0.0`. Benchmark methodology and measured figures are maintained separately in [docs/BENCHMARKS.md](docs/BENCHMARKS.md) and [docs/performance/BASELINE.md](docs/performance/BASELINE.md).

## Key Features

- **Core Messaging**: `message_bus`, wildcard `topic_router` (`*`, `#`) with lock-free two-epoch unsubscribe draining, `message_broker` with content filtering and DLQ replay, priority `message_queue`, and `message_serializer`.
- **Patterns & Task Queues**: Pub/Sub (`publisher`, `subscriber`), Request/Reply, Event Streaming, Message Pipeline, and `task_system` distributed task queues with `cron_parser` (`#255`).
- **Backends & Transports**: `standalone_backend` and `integration_backend` (`IExecutor`), plus Zero-Asio HTTP and WebSocket transport adapters (`KCENON_WITH_NETWORK_SYSTEM=ON`).
- **Observability & Stability**: Optional `monitoring_system` collector (`MESSAGING_ENABLE_MONITORING=ON`), runtime `common_system::ILogger` binding (`GlobalLoggerRegistry`), libFuzzer harnesses, A/B perf CI, and diagnostic soak CI (`#254`, `#255`, `#257`, `#259`).
- **C++20 Modules (Experimental)**: Optional `kcenon::messaging_modules` target (`MESSAGING_BUILD_MODULES=ON`, CMake 3.28+).

## Getting Started

### Requirements

| Dependency | Version | Required | Notes |
|------------|---------|----------|-------|
| C++20 Compiler | GCC 13+ / Clang 16+ / Apple Clang 15+ / MSVC 2022+ | Yes | Verified on Ubuntu 24.04, macOS 15, Windows 2022 |
| CMake | 3.16+ (3.28+ for modules) | Yes | Build system |
| Required Ecosystem | `common_system`, `thread_system`, `container_system` | Yes | Logging uses `common_system::ILogger` + `GlobalLoggerRegistry` (no direct `logger_system` CMake/vcpkg dependency) |
| [network_system](https://github.com/kcenon/network_system) | main / v1.0.0 (Zero-Asio) | Optional | Default `ON` (`KCENON_WITH_NETWORK_SYSTEM=ON`, built privately with `KCENON_NETWORK_ENABLE_TLS=OFF`) |
| [monitoring_system](https://github.com/kcenon/monitoring_system) | latest | Optional | Default `ON` (`MESSAGING_ENABLE_MONITORING=ON`) |
| [database_system](https://github.com/kcenon/database_system) | latest | Optional | Optional persistence support |
| OpenSSL | 3.x | Optional | Used when `MESSAGING_ENABLE_TLS=ON` (`vcpkg.json` pins `openssl` `3.4.1`) |

### Building from Source

```bash
# Using local sibling checkouts (common_system, thread_system, container_system, plus optional deps)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DMESSAGING_USE_LOCAL_SYSTEMS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure

# Or using FetchContent (for local build/test; install rules are disabled in FetchContent mode)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DMESSAGING_USE_FETCHCONTENT=ON
cmake --build build --parallel
```

> **Install & CMake Consumption Note:** `install()` exports `messaging_system-targets.cmake` without a `messaging_system-config.cmake` yet (and skips `install()` when `MESSAGING_USE_LOCAL_SYSTEMS=ON` or `MESSAGING_USE_FETCHCONTENT=ON`). Downstream projects should consume `messaging_system` via `FetchContent` or `add_subdirectory` and link `MessagingSystem::messaging_system_core`.

### Consuming via CMake (`FetchContent`)

```cmake
include(FetchContent)
FetchContent_Declare(
    messaging_system
    GIT_REPOSITORY https://github.com/kcenon/messaging_system.git
    GIT_TAG main
)
FetchContent_MakeAvailable(messaging_system)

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
| `MESSAGING_USE_FETCHCONTENT` | `OFF` | Fetch ecosystem dependencies via FetchContent |
| `KCENON_WITH_NETWORK_SYSTEM` | `ON` | Enable `network_system` HTTP/WebSocket transport adapters |
| `MESSAGING_ENABLE_MONITORING` | `ON` | Enable `monitoring_system` metrics collector integration |
| `MESSAGING_ENABLE_LOGGING` | `ON` | Enable logging integration via `common_system::ILogger` |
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

`messaging_system` sits at **Tier 5** (`experimental`) of the 14-repository kcenon C++20 ecosystem, requiring `common_system`, `thread_system`, and `container_system`, with optional `network_system`, `monitoring_system`, and `database_system` support (logging uses `common_system::ILogger` rather than a direct `logger_system` dependency). `pacs_bridge` optionally integrates `messaging_system`.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/assets/diagrams/ecosystem-self-dark.svg">
  <img src="docs/assets/diagrams/ecosystem-self.svg" alt="kcenon 14-repository ecosystem topology highlighting messaging_system">
</picture>

See [docs/ECOSYSTEM.md](docs/ECOSYSTEM.md) for the dependency matrix and [kcenon Ecosystem Overview](https://github.com/kcenon/common_system/blob/main/docs/ECOSYSTEM_OVERVIEW.md) for the full 14-repository catalog.

## Documentation

| Document | Description |
|----------|-------------|
| [Architecture](docs/ARCHITECTURE.md) | Message bus, router, backend, and transport design |
| [API Reference](docs/API_REFERENCE.md) | Public classes, patterns, and error codes |
| [Features](docs/FEATURES.md) | Feature overview and messaging patterns |
| [Benchmarks](docs/BENCHMARKS.md) | Reproducible benchmark suites and methodology |
| [Performance Baseline](docs/performance/BASELINE.md) | Measured 5-run median baselines and verification matrix |
| [Project Structure](docs/PROJECT_STRUCTURE.md) | Directory layout and module boundaries |
| [Ecosystem Integration](docs/ECOSYSTEM.md) | Position in the 14-repository kcenon ecosystem |
| [Agent Guide](CLAUDE.md) | Repository build, architecture, and invariant summary |
| [Changelog](CHANGELOG.md) | Recent development history |
| [Documentation Index](docs/README.md) | Full SSOT documentation registry |

## Contributing & License

Contributions are welcome via Pull Request; see [docs/contributing/CONTRIBUTING.md](docs/contributing/CONTRIBUTING.md) and [GitHub Issues](https://github.com/kcenon/messaging_system/issues).

Licensed under the BSD 3-Clause License — see [LICENSE](LICENSE) for details.
