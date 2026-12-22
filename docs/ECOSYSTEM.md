---
doc_id: "MSG-INTR-001"
doc_title: "Ecosystem Integration"
doc_version: "1.0.0"
doc_date: "2026-12-22"
doc_status: "Released"
project: "messaging_system"
category: "INTR"
---

# Ecosystem Integration

## Position in kcenon Ecosystem

- **Tier:** 5 (Domain Services & Messaging)
- **Lifecycle Status:** `experimental`
- **Role:** C++20 messaging infrastructure providing pub/sub, request/reply, event streaming, message pipelines, and distributed task queues.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/diagrams/ecosystem-self-dark.svg">
  <img src="assets/diagrams/ecosystem-self.svg" alt="kcenon 14-repository ecosystem topology highlighting messaging_system">
</picture>

## Dependencies

| System | Requirement | Purpose |
|--------|-------------|---------|
| [common_system](https://github.com/kcenon/common_system) | Required | `Result<T>`, `ILogger` (`GlobalLoggerRegistry`), `IExecutor`, health & resilience patterns |
| [thread_system](https://github.com/kcenon/thread_system) | Required | Thread pools (`standalone_backend`) and `thread_base` workers (`task_queue`, `worker_pool`, `scheduler`) |
| [container_system](https://github.com/kcenon/container_system) | Required | Type-safe message payloads (`value_container`) and serialization |
| [network_system](https://github.com/kcenon/network_system) | Optional (default ON, `KCENON_WITH_NETWORK_SYSTEM`) | Zero-Asio `http_transport` and `websocket_transport` implementations (linked privately with `KCENON_NETWORK_ENABLE_TLS=OFF` by default) |
| [monitoring_system](https://github.com/kcenon/monitoring_system) | Optional (default ON, `MESSAGING_ENABLE_MONITORING`) | Real-time metrics and telemetry (`message_bus_collector`) |
| [database_system](https://github.com/kcenon/database_system) | Optional | Message persistence and audit storage support |
| [logger_system](https://github.com/kcenon/logger_system) | Runtime-only optional (not a CMake or vcpkg dependency) | Concrete `ILogger` backend registered at runtime via `GlobalLoggerRegistry` (direct dependency removed in Issue `#94`) |

## Dependent Systems

| System | Relationship | How It Uses `messaging_system` |
|--------|--------------|--------------------------------|
| [pacs_bridge](https://github.com/kcenon/pacs_bridge) | Optional / Integrated mode | Event routing and messaging in integrated PACS gateway deployments |

## All Ecosystem Systems

| Tier | System | Status | Description | Repository |
|------|--------|--------|-------------|------------|
| 0 | common_system | `active` | C++20: Result<T>, IExecutor, ILogger, IMonitor, DI, EventBus | [Repo](https://github.com/kcenon/common_system) |
| 1 | thread_system | `active` | C++20: Thread pools, DAG scheduler, MPMC lock-free queues | [Repo](https://github.com/kcenon/thread_system) |
| 1 | container_system | `active` | C++20: Value containers, Binary/JSON/XML/MsgPack codecs | [Repo](https://github.com/kcenon/container_system) |
| 2 | logger_system | `active` | C++20: Async logging, encrypted rotating sinks, OTLP | [Repo](https://github.com/kcenon/logger_system) |
| 3 | monitoring_system | `active` | C++20: metric_factory, TLS buffers, tracing, health alerts | [Repo](https://github.com/kcenon/monitoring_system) |
| 3 | database_system | `active` | C++20: Unified DAL (PostgreSQL/SQLite/Mongo/Redis), pool | [Repo](https://github.com/kcenon/database_system) |
| 4 | network_system | `active` | C++20: Zero-Asio I/O, OpenSSL 3.5+ TLS, HTTP1-3/QUIC/gRPC | [Repo](https://github.com/kcenon/network_system) |
| 5 | **messaging_system** *(Current)* | `experimental` | C++20: Pub/sub, task queues, topic routing (ILogger DI) | [Repo](https://github.com/kcenon/messaging_system) |
| 5 | file_trans_system | `active` | C++20: Chunked transfer, LZ4, AES-256-GCM, sliding window | [Repo](https://github.com/kcenon/file_trans_system) |
| 5 | pacs_system | `active` | C++20: DICOM DIMSE, DICOMweb, codecs, WAL storage, XDS | [Repo](https://github.com/kcenon/pacs_system) |
| 6 | pacs_bridge | `active` | C++23: HL7 v2 MLLP / FHIR R4 (Subscription) to MWL/MPPS | [Repo](https://github.com/kcenon/pacs_bridge) |
| 6 | dicom_viewer | `active` | C++23: Crow REST/WS + React 18 viewer, RenderSessionManager | [Repo](https://github.com/kcenon/dicom_viewer) |
| Infra | vcpkg-registry | `active` | C++20: Public custom registry for Core 8 kcenon ports | [Repo](https://github.com/kcenon/vcpkg-registry) |
| Infra | dcmtk-docker | `active` | C++17: Debian trixie + DCMTK 3.6.9 5-service PACS peer | [Repo](https://github.com/kcenon/dcmtk-docker) |

## Ecosystem Overview

See [ECOSYSTEM_OVERVIEW.md](https://github.com/kcenon/common_system/blob/main/docs/ECOSYSTEM_OVERVIEW.md) in `common_system` for the complete dependency graph, version compatibility matrix, and vcpkg baseline guide.
