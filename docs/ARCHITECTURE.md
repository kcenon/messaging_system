---
doc_id: "MSG-ARCH-001"
doc_title: "Messaging System Architecture"
doc_version: "1.0.0"
doc_date: "2026-12-21"
doc_status: "Released"
project: "messaging_system"
category: "ARCH"
---

# Architecture

> **Language:** **English** | [한국어](ARCHITECTURE.kr.md)

Technical architecture and layered module design of `kcenon::messaging`, a C++20 messaging infrastructure library (`Status: experimental`, source version `1.0.0`, `MESSAGING_ABI_VERSION=2`).

## Overview

`messaging_system` provides asynchronous publish/subscribe (`message_bus`), wildcard topic routing (`topic_router`), priority-ordered routing with Dead Letter Queue (DLQ) replay (`message_broker`), messaging patterns (`pub_sub`, `request_reply`, `event_streaming`, `message_pipeline`), distributed task queues (`task_system`), and Zero-Asio HTTP/WebSocket transport adapters.

### Ecosystem Position

`messaging_system` sits at **Tier 5** (`experimental`) in the 14-repository kcenon ecosystem:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/diagrams/ecosystem-self-dark.svg">
  <img src="assets/diagrams/ecosystem-self.svg" alt="kcenon 14-repository ecosystem topology highlighting messaging_system">
</picture>

- **Required dependencies**: `common_system` (Tier 0: `Result<T>`, `IExecutor`, `ILogger` + `GlobalLoggerRegistry`, `IMonitor`, resilience), `thread_system` (Tier 1: `thread_pool`, `thread_base`), and `container_system` (Tier 1: `value_container`).
- **Logging architecture**: `logger_system` is **not** a CMake or vcpkg dependency (removed in Issue `#94`; see [ADR-001](adr/001-logging-architecture.md)). Logging routes through `common_system::ILogger` with optional runtime binding via `GlobalLoggerRegistry`.
- **Optional integrations**: `network_system` (`KCENON_WITH_NETWORK_SYSTEM=ON`, privately linked with `KCENON_NETWORK_ENABLE_TLS=OFF` by default), `monitoring_system` (`MESSAGING_ENABLE_MONITORING=ON`), and `database_system`.

## Layered Architecture

All public headers live under `include/kcenon/messaging/` (`49` headers) and compile into `messaging_system_core` (`MessagingSystem::messaging_system_core`), with optional C++20 module partitions (`kcenon::messaging_modules`).

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/diagrams/messaging-layered-architecture-dark.svg">
  <img src="assets/diagrams/messaging-layered-architecture.svg" alt="messaging_system layered architecture">
</picture>

### Layer Breakdown

| Layer | Headers (`include/kcenon/messaging/`) | Responsibilities |
|-------|---------------------------------------|------------------|
| **Patterns & Task Facade** | `patterns/*.h`, `task/*.h` | `publisher`/`subscriber`, `request_client`/`request_server`, `event_stream`/`event_batch_processor`, `message_pipeline`, and `task_system` distributed task queues |
| **Core Routing, Bus & Queue** | `core/*.h`, `interfaces/*.h`, `serialization/*.h` | `message`/`message_builder`, `message_bus`, `message_broker` (PIMPL + DLQ + content filters), `topic_router`, `message_queue`, `message_serializer` |
| **Backends, Adapters & DI** | `backends/*.h`, `adapters/*.h`, `di/*.h`, `collectors/*.h`, `integration/*.h`, `error/*.h` | `standalone_backend`, `integration_backend`, `http_transport`, `websocket_transport`, `resilient_transport`, `messaging_bootstrapper`, `message_bus_collector`, error codes (`-700` to `-799`) |
| **Foundation Contracts** | `common_system`, `thread_system`, `container_system` | `Result<T>`/`VoidResult`, `IExecutor`, `ILogger`, `thread_pool`/`thread_base`, `value_container` |

## Core Subsystems

### 1. Message Model & Serialization (`core/message.h`, `serialization/message_serializer.h`)

- `message` encapsulates `message_metadata` (`id`, `topic`, `source`, `target`, `correlation_id`, `trace_id`, `message_type`, `message_priority`, `timestamp`, `ttl`, `headers`) and a `std::shared_ptr<container_module::value_container>` payload.
- `message_builder` provides fluent construction returning `common::Result<message>`.
- `message_serializer` supports `binary`, `json`, and `xml` formats backed by `container_system`.

### 2. Topic Router & Message Broker (`core/topic_router.h`, `core/message_broker.h`)

- `topic_router` supports MQTT-style wildcards (`*` single-level, `#` multi-level), priority ordering (`0-10`), C++20 concepts (`SubscriptionCallable`, `MessageFilterCallable`), and lock-free per-thread reader-slot two-epoch draining in `unsubscribe()` and `clear()` so `route()` avoids atomic RMWs while fencing in-flight callbacks on removal.
- `message_broker` wraps routing behind a PIMPL boundary with route management (`add_route`, `enable_route`, `disable_route`), content-based filters (`content_filters::has_field`, `field_equals`, etc.), transformation stages (`transform_stage`), Dead Letter Queue (`dlq_config`, `dlq_policy`: `drop_oldest`, `drop_newest`, `block`), replay, and `broker_statistics`.

### 3. Message Bus & Queue (`core/message_bus.h`, `core/message_queue.h`)

- `message_bus` coordinates publishing, queue buffering, worker dispatch via `backend_interface`, optional dead-letter queueing, and `transport_mode` (`local`, `remote`, `hybrid`).
- `message_queue` implements `queue_interface` with bounded capacity (`max_size`), optional priority ordering (`enable_priority`), and `drop_on_full` overflow behavior.

### 4. Execution Backends (`backends/`)

- `standalone_backend` owns a `kcenon::thread::thread_pool` and adapts it to `common::interfaces::IExecutor` (`executor_job_wrapper` embeds `std::promise<void>` directly to avoid extra per-dispatch heap allocations).
- `integration_backend` accepts externally managed `IExecutor`, optional `ILogger`, and optional `IMonitor` instances without taking ownership.

### 5. Transport Adapters & Resilience (`adapters/`)

- `http_transport` and `websocket_transport` implement `transport_interface` using `network_system` when `KCENON_WITH_NETWORK_SYSTEM=1` (and compile cleanly as stubs returning `error::not_supported` when disabled, verified by the `isolated` preset). Both guard null facade clients when TLS is disabled (`KCENON_NETWORK_ENABLE_TLS=OFF`).
- `resilient_transport` wraps any `transport_interface` with configurable exponential-backoff retries (`retry_config`), `common::resilience` circuit breakers (`CLOSED`/`OPEN`/`HALF_OPEN`), and an optional fallback transport.

### 6. Distributed Task Queue (`task/`)

- `task_system` integrates `task_client`, `task_queue` (immediate named queues + `delayed_task_worker` on `thread_base`), `worker_pool` (`task_pool_worker` on `thread_base`), `memory_result_backend`, `task_scheduler` (`cron_parser` + `scheduler_worker`), and `task_monitor`. See [Task Module Architecture](task/ARCHITECTURE.md).

## Observability, DI & Integration

- **Dependency Injection**: `messaging_bootstrapper` integrates with `common::di::unified_bootstrapper` for lifecycle management and automatic shutdown hooks (`di/messaging_bootstrapper.h`, `di/service_registration.h`).
- **Metrics & Health**: `collectors/message_bus_collector.h` integrates with `monitoring_system` when `MESSAGING_ENABLE_MONITORING=ON` (`WITH_MONITORING_SYSTEM`) and includes `message_bus_health_monitor`.
- **Event Bridges**: `integration/event_bridge.h` and `integration/task_event_bridge.h` publish bus/task lifecycle events to `common_system`'s `simple_event_bus`.

## Related Documentation

- [API Reference](API_REFERENCE.md) -- Public classes, signatures, and error codes (`-700` to `-799`)
- [Message Broker Guide](core/MESSAGE_BROKER.md) -- Detailed broker, DLQ, and content-routing guide
- [Task Module Architecture](task/ARCHITECTURE.md) -- Distributed task queue subsystem design
- [Ecosystem Integration](ECOSYSTEM.md) -- 14-repository dependency matrix
- [Performance Baseline](performance/BASELINE.md) -- Latest measured 5-run median baselines and verification matrix
- [Examples](../examples/) -- Working pattern, network, integration, and task examples
