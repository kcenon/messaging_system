# messaging_system

## Overview

Experimental C++20 messaging infrastructure library providing topic-based pub/sub,
request/reply, event streaming, message pipelines, distributed task queues, and
Zero-Asio HTTP/WebSocket transport adapters. Tier 5 service layer in the 14-repository
kcenon ecosystem (`Status: experimental`, version `1.0.0`, `MESSAGING_ABI_VERSION=2`,
untagged; license `BSD-3-Clause`).

## Architecture

```
include/kcenon/messaging/   # 49 public headers (namespace kcenon::messaging)
  adapters/       - transport_interface, http_transport, websocket_transport, resilient_transport
  backends/       - backend_interface, standalone_backend, integration_backend
  collectors/     - message_bus_collector, message_bus_health_monitor (monitoring_system)
  compat/         - container_aliases
  config/         - feature_flags (KCENON_WITH_NETWORK_SYSTEM, KCENON_WITH_MONITORING_SYSTEM)
  core/           - message, message_builder, message_bus, message_broker, message_queue,
                    topic_router, priority
  di/             - messaging_bootstrapper, service_registration
  error/          - error_codes (-700 to -799), messaging_error_category
  integration/    - event_bridge, executor_adapter, messaging_container_builder,
                    messaging_health_checks, task_event_bridge, task_events
  interfaces/     - message_handler_interface, publisher_interface, queue_interface,
                    subscriber_interface
  patterns/       - pub_sub, request_reply, event_streaming, message_pipeline
  serialization/  - message_serializer (Binary / JSON / XML via container_system)
  task/           - task_system, task_client, task_queue, worker_pool, task_handler,
                    task_context, async_result, result_backend, memory_result_backend,
                    scheduler, cron_parser, monitor, task
  utils/          - integration_detector

src/impl/         - Library implementation compiled into messaging_system_core
src/modules/      - Experimental C++20 module partitions (messaging, core, patterns, task, integration)
test/             - Unit tests, benchmarks (bench_*), and libFuzzer targets (test/fuzz/)
integration_tests/- Multi-component and task queue E2E tests
examples/         - Pattern, integration, network, and task examples
```

Key abstractions:
- `message` / `message_builder` — Typed message metadata, TTL, headers, and `container_module::value_container` payload
- `message_bus` — Central pub/sub coordinator with bounded/priority queue, DLQ, and `transport_mode` (`local`, `remote`, `hybrid`)
- `message_broker` — PIMPL route manager with priority ordering, content-based filters, transformation hooks, and replayable DLQ
- `topic_router` — Wildcard matching (`*` single-level, `#` multi-level) with two-epoch lock-free reader-slot drain on `unsubscribe()`/`clear()`
- `standalone_backend` / `integration_backend` — Execution backends (`thread_system` `thread_pool` vs external `IExecutor`/`ILogger`/`IMonitor`)
- `patterns::{pub_sub, request_reply, event_streaming, message_pipeline}` — High-level messaging patterns with C++20 concepts
- `task::task_system` — Distributed task queue facade (`task_client`, `task_queue`, `worker_pool`, `scheduler`, `monitor`, `memory_result_backend`)

## Build & Test

```bash
# Local sibling checkouts (recommended for multi-repo development)
cmake --preset dev-local && cmake --build --preset dev-local
ctest --test-dir build-local --output-on-failure

# Out-of-tree Release build with benchmarks
cmake -S . -B build_release -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DMESSAGING_BUILD_BENCHMARKS=ON -DMESSAGING_BUILD_TESTS=ON \
  -DMESSAGING_USE_LOCAL_SYSTEMS=ON -DKCENON_NETWORK_ENABLE_TLS=OFF
cmake --build build_release --parallel
ctest --test-dir build_release --output-on-failure

# Isolated build (disables optional network_system & monitoring_system)
cmake --preset isolated && cmake --build --preset isolated
ctest --preset isolated
```

Key CMake options:
- `MESSAGING_USE_EXTERNAL_SYSTEMS` (`ON`) / `MESSAGING_USE_LOCAL_SYSTEMS` (`OFF`) / `MESSAGING_USE_FETCHCONTENT` (`OFF`)
- `KCENON_WITH_NETWORK_SYSTEM` (`ON`) — Zero-Asio HTTP/WebSocket transport adapters (built privately with `KCENON_NETWORK_ENABLE_TLS=OFF`)
- `MESSAGING_ENABLE_MONITORING` (`ON`) — Optional `monitoring_system` metrics collector (`WITH_MONITORING_SYSTEM`)
- `MESSAGING_ENABLE_LOGGING` (`ON`) — Logging support via `common_system::ILogger`
- `MESSAGING_ENABLE_TLS` (`OFF`), `MESSAGING_ENABLE_TRACING` (`ON`), `MESSAGING_ENABLE_HEALTH_CHECKS` (`ON`), `MESSAGING_USE_LOCKFREE` (`OFF`)
- `MESSAGING_BUILD_TESTS` (`ON`), `MESSAGING_BUILD_INTEGRATION_TESTS` (`ON`), `MESSAGING_BUILD_BENCHMARKS` (`OFF`), `MESSAGING_BUILD_EXAMPLES` (`ON`), `MESSAGING_BUILD_MODULES` (`OFF`, requires CMake 3.28+)

Presets: `vcpkg`, `default`, `debug`, `release`, `release-local`, `asan`, `tsan`, `ubsan`, `dev-local`, `dev-fetchcontent`, `ci`, `lockfree`, `minimal`, `isolated`.

Target & install notes:
- Library target: static `messaging_system_core` (alias `MessagingSystem::messaging_system_core`); C++20 module target `messaging_system_modules` (`kcenon::messaging_modules`).
- `install()` exports `messaging_system-targets.cmake` without a `messaging_system-config.cmake` yet (`FetchContent` or `add_subdirectory` is recommended for downstream consumption; `install()` is skipped when `MESSAGING_USE_LOCAL_SYSTEMS=ON` or `MESSAGING_USE_FETCHCONTENT=ON`).

## Ecosystem Position

**Tier 5** (`experimental`) — Domain Services & Messaging.

| Relationship | System | Details |
|--------------|--------|---------|
| Required | `common_system` | `Result<T>`, `IExecutor`, `ILogger` + `GlobalLoggerRegistry`, `IMonitor` |
| Required | `thread_system` | `thread_pool` (`standalone_backend`) and `thread_base` task workers |
| Required | `container_system` | `value_container` payloads and Binary/JSON/XML serialization |
| Optional | `network_system` | Private link (`KCENON_WITH_NETWORK_SYSTEM=ON`) for `http_transport` / `websocket_transport` |
| Optional | `monitoring_system` | Metrics collector (`MESSAGING_ENABLE_MONITORING=ON`) |
| Optional | `database_system` | Optional persistence support |
| Runtime-only | `logger_system` | **NOT a CMake or vcpkg dependency** (removed in Issue `#94`); concrete `ILogger` bound at runtime |
| Downstream | `pacs_bridge` | Optional integrated event routing |

## Known Constraints & Invariants

- **C++20 required**: Verified with GCC 13+, Clang 16+, AppleClang 15+, MSVC 2022+; CMake `>= 3.16` (`>= 3.28` for `MESSAGING_BUILD_MODULES`).
- **`container_system` dependency ordering**: In `CMakeLists.txt`, `unified_find_dependency(container_system REQUIRED)` MUST stay last because `container_system` redefines `unified_find_dependency`.
- **Error code range**: `-700` to `-799` in `include/kcenon/messaging/error/error_codes.h`.
- **No direct `logger_system` dependency**: Do not re-add `logger_system` to required CMake or `vcpkg.json` dependencies.
- **Documentation & README checks**: Keep `docs/README.md` SSOT registry synchronized, avoid Mermaid blocks (use light/dark SVGs in `docs/assets/diagrams/`), keep `*.kr.md` naming, and pass `python3 scripts/readme_lint.py` plus `doc_audit` with `0` critical findings.

## Documentation & Branching Conventions

- **Diagrams**: Active Markdown docs use declarative Light/Dark SVG pairs under `docs/assets/diagrams/`. Do not embed Mermaid blocks in active docs.
- **Doc checks**: Run `python3 scripts/readme_lint.py README.md README.kr.md` and `common_system` `diagram-gen lint` / `doc_audit`.
- **Branching**: Feature PRs squash-merge into `develop`; `develop` promotes to `main` via merge commit (`gh pr merge --merge`). Never direct-push to `main` or `develop`.
- **Local macOS verification**: Ready same-repository PRs into `develop` and `develop -> main` promotions verify `scripts/ci/macos-arm64.yml` locally via `kcenon-ci run --repo messaging_system --pr <number> --merge-sha <sha> --publish` and the read-only `.github/workflows/local-macos.yml` gate. Hosted macOS is reserved for `v*` release tags.
