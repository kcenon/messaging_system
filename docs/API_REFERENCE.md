---
doc_id: "MSG-API-001"
doc_title: "Messaging System API Reference"
doc_version: "1.0.0"
doc_date: "2026-12-21"
doc_status: "Released"
project: "messaging_system"
category: "API"
---

# API Reference

> **Language:** **English** | [한국어](API_REFERENCE.kr.md)

Complete public C++20 API reference for `kcenon::messaging` (`include/kcenon/messaging/`, 49 public headers, library target `MessagingSystem::messaging_system_core`).

## Table of Contents

1. [Core Types (`message`, `message_builder`, `message_priority`)](#core-types)
2. [Message Bus API](#message-bus-api)
3. [Message Broker API](#message-broker-api)
4. [Topic Routing](#topic-routing)
5. [Message Queue API](#message-queue-api)
6. [Messaging Patterns API](#messaging-patterns-api)
7. [Task Queue Subsystem](#task-queue-subsystem)
8. [Backends and Transport Adapters](#backends-and-transport-adapters)
9. [Serialization, DI, Collectors, and Integration](#serialization-di-collectors-and-integration)
10. [Error Codes](#error-codes)

---

## Core Types

**Headers**: `<kcenon/messaging/core/message.h>`, `<kcenon/messaging/core/priority.h>`

### `message_type` and `message_priority`

```cpp
namespace kcenon::messaging {

enum class message_type {
    command,      // Execute an action
    event,        // Domain event notification
    query,        // Request information
    reply,        // Response to query/command
    notification  // Informational message
};

enum class message_priority : uint8_t {
    lowest = 0,
    low = 1,
    normal = 2,
    high = 3,
    highest = 4,
    critical = 5
};

} // namespace kcenon::messaging
```

### `message_metadata`, `message`, and `message_builder`

```cpp
struct message_metadata {
    std::string id;
    std::string topic;
    std::string source;
    std::string target;
    std::string correlation_id;
    std::string trace_id;
    message_type type;
    message_priority priority;
    std::chrono::system_clock::time_point timestamp;
    std::optional<std::chrono::milliseconds> ttl;
    std::unordered_map<std::string, std::string> headers;
};

class message {
public:
    message();
    explicit message(const std::string& topic);
    message(const std::string& topic, message_type type);

    const message_metadata& metadata() const;
    message_metadata& metadata();

    const container_module::value_container& payload() const;
    container_module::value_container& payload();

    bool is_expired() const;
    std::chrono::milliseconds age() const;

    common::Result<std::vector<uint8_t>> serialize() const;
    static common::Result<message> deserialize(const std::vector<uint8_t>& data);
};

class message_builder {
public:
    message_builder& topic(std::string topic);
    message_builder& source(std::string source);
    message_builder& target(std::string target);
    message_builder& type(message_type type);
    message_builder& priority(message_priority priority);
    message_builder& ttl(std::chrono::milliseconds ttl);
    message_builder& correlation_id(std::string id);
    message_builder& trace_id(std::string id);
    message_builder& header(std::string key, std::string value);
    message_builder& payload(std::shared_ptr<container_module::value_container> payload);

    common::Result<message> build();
};
```

---

## Message Bus API

**Header**: `<kcenon/messaging/core/message_bus.h>`

### Configuration & Transport Mode

```cpp
namespace kcenon::messaging {

enum class transport_mode {
    local,   // Route only to local subscribers
    remote,  // Send only via transport adapter
    hybrid   // Route locally and remotely
};

struct message_bus_config {
    size_t queue_capacity = 10000;
    size_t worker_threads = 4;
    bool enable_priority_queue = true;
    bool enable_dead_letter_queue = true;
    bool enable_metrics = true;
    std::chrono::milliseconds processing_timeout{5000};
    transport_mode mode = transport_mode::local;
    std::shared_ptr<adapters::transport_interface> transport = nullptr;
    std::string local_node_id;
};

} // namespace kcenon::messaging
```

### `message_bus`

```cpp
class message_bus {
public:
    explicit message_bus(
        std::shared_ptr<backend_interface> backend,
        message_bus_config config = {}
    );
    ~message_bus();

    common::VoidResult start();
    common::VoidResult stop();
    bool is_running() const;
    size_t worker_count() const;

    common::VoidResult publish(const message& msg);
    common::VoidResult publish(message&& msg);
    common::VoidResult publish(const std::string& topic, message msg);

    common::Result<uint64_t> subscribe(
        const std::string& topic_pattern,
        subscription_callback callback,
        message_filter filter = nullptr,
        int priority = 5
    );
    common::VoidResult unsubscribe(uint64_t subscription_id);

    common::Result<message> request(
        const message& request,
        std::chrono::milliseconds timeout = std::chrono::milliseconds{5000}
    );

    statistics_snapshot get_statistics() const;
    void reset_statistics();

    transport_mode get_transport_mode() const;
    bool has_transport() const;
    bool is_transport_connected() const;
};
```

---

## Message Broker API

**Header**: `<kcenon/messaging/core/message_broker.h>`

Provides PIMPL-isolated route management, priority routing, content-based filtering (`content_filters`), message transformation stages (`transform_stage`), and Dead Letter Queue (`dlq_config`, `dlq_policy`: `drop_oldest`, `drop_newest`, `block`) with replay. See [docs/core/MESSAGE_BROKER.md](core/MESSAGE_BROKER.md) for the complete guide.

```cpp
namespace kcenon::messaging {

struct broker_config {
    size_t max_routes = 1000;
    bool enable_statistics = true;
    bool enable_trace_logging = false;
    std::chrono::milliseconds default_timeout{0};
};

class message_broker {
public:
    explicit message_broker(broker_config config = {});

    common::VoidResult start();
    common::VoidResult stop();
    bool is_running() const;

    common::VoidResult add_route(
        const std::string& route_id,
        const std::string& topic_pattern,
        message_handler handler,
        int priority = 5
    );
    common::VoidResult remove_route(const std::string& route_id);
    common::VoidResult enable_route(const std::string& route_id);
    common::VoidResult disable_route(const std::string& route_id);
    bool has_route(const std::string& route_id) const;
    common::Result<route_info> get_route(const std::string& route_id) const;
    std::vector<route_info> get_routes() const;
    size_t route_count() const;
    void clear_routes();

    common::VoidResult route(const message& msg);

    broker_statistics get_statistics() const;
    void reset_statistics();

    common::VoidResult configure_dlq(dlq_config config);
    common::VoidResult move_to_dlq(const message& msg, const std::string& reason);
    std::vector<dlq_entry> get_dlq_messages(std::size_t limit = 0) const;
    std::size_t get_dlq_size() const;
    common::VoidResult replay_dlq_message(const std::string& message_id);
    std::size_t replay_all_dlq_messages();
    std::size_t purge_dlq();
};

} // namespace kcenon::messaging
```

---

## Topic Routing

**Header**: `<kcenon/messaging/core/topic_router.h>`

### Wildcard Rules

| Pattern | Meaning | Example Match | Non-Match |
|---------|---------|---------------|-----------|
| `*` | Exactly one topic level | `user.*` -> `user.created` | `user.profile.updated` |
| `#` | Zero or more topic levels | `user.#` -> `user.profile.updated` | `order.created` |

### `topic_router` & C++20 Concepts

```cpp
namespace kcenon::messaging {

template<typename F>
concept SubscriptionCallable = std::invocable<F, const message&> &&
    std::same_as<std::invoke_result_t<F, const message&>, common::VoidResult>;

template<typename F>
concept MessageFilterCallable = std::invocable<F, const message&> &&
    std::convertible_to<std::invoke_result_t<F, const message&>, bool>;

using subscription_callback = std::function<common::VoidResult(const message&)>;
using message_filter = std::function<bool(const message&)>;

class topic_router {
public:
    void set_callbacks(topic_router_callbacks callbacks);

    common::Result<uint64_t> subscribe(
        const std::string& pattern,
        subscription_callback callback,
        message_filter filter = nullptr,
        int priority = 5
    );

    common::VoidResult unsubscribe(uint64_t subscription_id);
    common::VoidResult route(const message& msg);
    void clear();
};

} // namespace kcenon::messaging
```

---

## Message Queue API

**Header**: `<kcenon/messaging/core/message_queue.h>`, `<kcenon/messaging/interfaces/queue_interface.h>`

```cpp
namespace kcenon::messaging {

struct queue_config {
    size_t max_size = 10000;
    bool enable_priority = false;
    bool enable_persistence = false;
    bool drop_on_full = false;
};

class message_queue : public queue_interface {
public:
    explicit message_queue(queue_config config = {});

    common::VoidResult enqueue(message msg) override;
    common::Result<message> dequeue(std::chrono::milliseconds timeout) override;
    common::Result<message> try_dequeue() override;

    size_t size() const override;
    bool empty() const override;
    void clear() override;

    void stop();
    bool is_stopped() const;
};

} // namespace kcenon::messaging
```

---

## Messaging Patterns API

**Namespace**: `kcenon::messaging::patterns` (see also [Patterns API Reference](advanced/PATTERNS_API.md))

| Pattern | Header | Primary Classes |
|---------|--------|-----------------|
| **Pub/Sub** | `<kcenon/messaging/patterns/pub_sub.h>` | `publisher`, `subscriber` (RAII auto-unsubscribe on destruction) |
| **Request/Reply** | `<kcenon/messaging/patterns/request_reply.h>` | `request_reply_handler`, `request_client`, `request_server` |
| **Event Streaming** | `<kcenon/messaging/patterns/event_streaming.h>` | `event_stream` (replay buffer), `event_batch_processor` |
| **Message Pipeline** | `<kcenon/messaging/patterns/message_pipeline.h>` | `message_pipeline` (`add_stage`, `remove_stage`, `start`, `stop`), C++20 concepts `MessageProcessorCallable`, `MessageTransformerCallable`, `MessageEnricherCallable` |

---

## Task Queue Subsystem

**Namespace**: `kcenon::messaging::task`

Full reference in [docs/task/API_REFERENCE.md](task/API_REFERENCE.md). Primary headers under `<kcenon/messaging/task/>`:

- `task_system.h` -- Unified facade (`task_system`, `task_system_config`)
- `task.h` -- `task`, `task_builder`, `task_config`, `task_state`
- `task_client.h` -- `task_client` (`send`, `submit`, `chain`, `chord`, optional `IExecutor`)
- `task_queue.h` -- Named priority queues and delayed ETA scheduling (`delayed_task_worker`)
- `worker_pool.h` -- `task_pool_worker` pool inheriting `kcenon::thread::thread_base`
- `task_handler.h` / `task_context.h` -- `task_handler_interface`, CRTP `task_handler_base<Derived>`, `task_context`
- `result_backend.h` / `memory_result_backend.h` / `async_result.h` -- State/result persistence and `async_result` futures/callbacks
- `scheduler.h` / `cron_parser.h` / `monitor.h` -- Periodic/cron scheduling and monitoring

---

## Backends and Transport Adapters

### Execution Backends (`kcenon::messaging`)

- `standalone_backend` (`<kcenon/messaging/backends/standalone_backend.h>`): Owns a `kcenon::thread::thread_pool` and exposes `common::interfaces::IExecutor`.
- `integration_backend` (`<kcenon/messaging/backends/integration_backend.h>`): Wraps caller-supplied `IExecutor`, optional `ILogger`, and optional `IMonitor`.

### Network Transport Adapters (`kcenon::messaging::adapters`)

- `transport_interface` (`<kcenon/messaging/adapters/transport_interface.h>`): `connect()`, `disconnect()`, `send()`, `send_binary()`, callback setters, `get_statistics()`.
- `http_transport` (`<kcenon/messaging/adapters/http_transport.h>`): `post()`, `get()`, custom headers (`http_transport_config`).
- `websocket_transport` (`<kcenon/messaging/adapters/websocket_transport.h>`): `subscribe()`, `unsubscribe()`, `send_text()`, `ping()`, automatic reconnect (`websocket_transport_config` with optional `IExecutor`).
- `resilient_transport` (`<kcenon/messaging/adapters/resilient_transport.h>`): Exponential-backoff `retry_config`, `common::resilience::circuit_breaker_config`, and fallback transport (`set_fallback()`).

> Note: When `KCENON_WITH_NETWORK_SYSTEM=OFF`, `http_transport` and `websocket_transport` provide stub implementations with `is_available == false` returning `error::not_supported`.

---

## Serialization, DI, Collectors, and Integration

- **Serialization** (`<kcenon/messaging/serialization/message_serializer.h>`): `message_serializer` (`serialization_format::binary`, `json`, `xml`).
- **Dependency Injection** (`<kcenon/messaging/di/messaging_bootstrapper.h>`, `<kcenon/messaging/di/service_registration.h>`): `messaging_bootstrapper::integrate()`, `messaging_bootstrapper::builder`, `IMessageBus`.
- **Monitoring Collector** (`<kcenon/messaging/collectors/message_bus_collector.h>`): `message_bus_collector` and `message_bus_health_monitor` (`MESSAGING_ENABLE_MONITORING=ON`).
- **Event & Executor Integration** (`<kcenon/messaging/integration/>`): `messaging_event_bridge`, `task_event_bridge`, `message_processor_job`, `message_reply_job`, `executor_message_handler`, `messaging_container_builder`, `messaging_health_checks`.

---

## Error Codes

**Header**: `<kcenon/messaging/error/error_codes.h>` (`kcenon::messaging::error`, range `-700` to `-799`)

| Range | Category | Representative Codes |
|-------|----------|----------------------|
| `-700` to `-719` | Message & Task | `invalid_message` (`-700`), `message_too_large` (`-701`), `message_expired` (`-702`), `message_serialization_failed` (`-704`), `task_not_found` (`-706`), `task_timeout` (`-709`), `task_failed` (`-710`) |
| `-720` to `-739` | Routing | `routing_failed` (`-720`), `unknown_topic` (`-721`), `no_subscribers` (`-722`), `invalid_topic_pattern` (`-723`), `route_not_found` (`-724`) |
| `-740` to `-759` | Queue & DLQ | `queue_full` (`-740`), `queue_empty` (`-741`), `queue_stopped` (`-742`), `queue_timeout` (`-745`), `dlq_full` (`-746`), `dlq_message_not_found` (`-748`), `dlq_not_configured` (`-750`) |
| `-760` to `-779` | Subscription | `subscription_failed` (`-760`), `subscription_not_found` (`-761`), `duplicate_subscription` (`-762`), `unsubscribe_failed` (`-763`) |
| `-780` to `-799` | Publishing & Transport | `publication_failed` (`-780`), `no_route_found` (`-781`), `broker_not_started` (`-784`), `request_timeout` (`-788`), `not_supported` (`-789`), `connection_failed` (`-790`), `send_timeout` (`-791`), `receive_timeout` (`-792`), `authentication_failed` (`-793`), `not_connected` (`-794`) |

Use `kcenon::messaging::error::get_error_message(int code)` to obtain human-readable diagnostic strings.
