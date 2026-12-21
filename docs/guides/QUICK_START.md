---
doc_id: "MSG-GUID-005"
doc_title: "Quick Start Guide"
doc_version: "1.0.0"
doc_date: "2026-12-21"
doc_status: "Released"
project: "messaging_system"
category: "GUID"
---

# Quick Start Guide

Get up and running with `messaging_system` (`kcenon::messaging`, C++20) in minutes.

## Table of Contents

1. [Prerequisites](#prerequisites)
2. [Building from Source](#building-from-source)
3. [Consuming via CMake](#consuming-via-cmake)
4. [First Pub/Sub Application](#first-pubsub-application)
5. [Request/Reply and Task Queue](#requestreply-and-task-queue)
6. [Next Steps](#next-steps)

---

## Prerequisites

- **C++20 Compiler**: GCC 13+, Clang 16+, Apple Clang 15+, or MSVC 2022+
- **CMake**: 3.16+ (`3.28+` for experimental C++20 module builds)
- **Required kcenon Ecosystem Packages**:
  - `common_system` (`Result<T>`, `IExecutor`, `ILogger` + `GlobalLoggerRegistry`)
  - `thread_system` (`thread_pool`, `thread_base`)
  - `container_system` (`value_container`)
- **Optional Integrations**:
  - `network_system` (`KCENON_WITH_NETWORK_SYSTEM=ON` by default)
  - `monitoring_system` (`MESSAGING_ENABLE_MONITORING=ON` by default)
  - `database_system` (optional persistence support)

> **Logging Note**: `logger_system` is not a required CMake or vcpkg dependency (removed in Issue `#94`). Register any concrete `ILogger` implementation at runtime via `GlobalLoggerRegistry` if structured logging output is desired.

---

## Building from Source

```bash
git clone https://github.com/kcenon/messaging_system.git
cd messaging_system

# Option 1: Using local sibling ecosystem checkouts (recommended for development)
cmake --preset dev-local
cmake --build --preset dev-local
ctest --test-dir build-local --output-on-failure

# Option 2: Using FetchContent
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DMESSAGING_USE_FETCHCONTENT=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure

# Option 3: Isolated build (disables optional network_system & monitoring_system)
cmake --preset isolated
cmake --build --preset isolated
ctest --preset isolated
```

---

## Consuming via CMake

`install()` exports `messaging_system-targets.cmake` without a `messaging_system-config.cmake` yet. Use `FetchContent` or `add_subdirectory` in downstream CMake projects:

```cmake
cmake_minimum_required(VERSION 3.16)
project(my_messaging_app LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(
    messaging_system
    GIT_REPOSITORY https://github.com/kcenon/messaging_system.git
    GIT_TAG main
)
FetchContent_MakeAvailable(messaging_system)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE MessagingSystem::messaging_system_core)
```

---

## First Pub/Sub Application

Based on [`examples/patterns/pub_sub/example_pub_sub.cpp`](../../examples/patterns/pub_sub/example_pub_sub.cpp):

```cpp
#include <kcenon/messaging/backends/standalone_backend.h>
#include <kcenon/messaging/patterns/pub_sub.h>

#include <atomic>
#include <chrono>
#include <iostream>
#include <memory>
#include <thread>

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
        std::cerr << "Failed to start message bus\n";
        return 1;
    }

    subscriber sub(bus);
    std::atomic<int> received{0};
    auto sub_res = sub.subscribe("events.user.*", [&received](const message& msg) {
        ++received;
        std::cout << "Received topic: " << msg.metadata().topic << "\n";
        return common::ok();
    });

    if (sub_res.is_ok()) {
        auto built = message_builder()
            .topic("events.user.created")
            .type(message_type::event)
            .source("quick_start")
            .build();
        if (built.is_ok()) {
            (void)bus->publish(built.value());
        }
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    (void)bus->stop();
    return 0;
}
```

---

## Request/Reply and Task Queue

### Request/Reply

```cpp
#include <kcenon/messaging/patterns/request_reply.h>

// Server side
request_server server(bus, "math.add");
(void)server.register_handler([](const message& req) -> common::Result<message> {
    message reply(req.metadata().topic + ".reply", message_type::reply);
    reply.metadata().correlation_id = req.metadata().correlation_id;
    return common::ok(std::move(reply));
});

// Client side
request_client client(bus, "math.add");
auto reply = client.request(message("math.add", message_type::query));
```

### Distributed Task Queue (`task_system`)

See [Task Module Quick Start](../task/QUICK_START.md) for a 5-minute walkthrough of `task_system`, `task_client`, and `worker_pool`.

---

## Next Steps

- **Examples**: Browse [`examples/`](../../examples/) (`examples/patterns/`, `examples/network/`, `examples/integration/`, `examples/task/`)
- **Architecture**: Read [Architecture](../ARCHITECTURE.md) and [Ecosystem Integration](../ECOSYSTEM.md)
- **API Reference**: Explore [API Reference](../API_REFERENCE.md) and [Message Broker Guide](../core/MESSAGE_BROKER.md)
- **Performance**: Review [Performance Baseline](../performance/BASELINE.md) and [Benchmarks](../BENCHMARKS.md)
- **Development**: See [Developer Guide](DEVELOPER_GUIDE.md) and [Deployment Guide](DEPLOYMENT_GUIDE.md)
