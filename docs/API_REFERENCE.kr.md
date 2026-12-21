---
doc_id: "MSG-API-002"
doc_title: "Messaging System API 레퍼런스"
doc_version: "1.0.0"
doc_date: "2026-12-21"
doc_status: "Released"
project: "messaging_system"
category: "API"
---

# API 레퍼런스

> **Language:** [English](API_REFERENCE.md) | **한국어**

`kcenon::messaging`의 전체 공개 C++20 API 레퍼런스입니다 (`include/kcenon/messaging/`, 49개 공개 헤더, 라이브러리 타깃 `MessagingSystem::messaging_system_core`).

## 목차

1. [핵심 타입 (`message`, `message_builder`, `message_priority`)](#핵심-타입)
2. [메시지 버스 API](#메시지-버스-api)
3. [메시지 브로커 API](#메시지-브로커-api)
4. [토픽 라우팅](#토픽-라우팅)
5. [메시지 큐 API](#메시지-큐-api)
6. [메시징 패턴 API](#메시징-패턴-api)
7. [Task 큐 서브시스템](#task-큐-서브시스템)
8. [백엔드 및 전송 어댑터](#백엔드-및-전송-어댑터)
9. [직렬화, DI, 컬렉터 및 통합](#직렬화-di-컬렉터-및-통합)
10. [에러 코드](#에러-코드)

---

## 핵심 타입

**헤더**: `<kcenon/messaging/core/message.h>`, `<kcenon/messaging/core/priority.h>`

### `message_type` 및 `message_priority`

```cpp
namespace kcenon::messaging {

enum class message_type {
    command,      // 작업 실행 요청
    event,        // 도메인 이벤트 알림
    query,        // 정보 조회 요청
    reply,        // query/command 응답
    notification  // 단방향 알림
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

### `message_metadata`, `message`, `message_builder`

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

## 메시지 버스 API

**헤더**: `<kcenon/messaging/core/message_bus.h>`

### 설정 및 전송 모드

```cpp
namespace kcenon::messaging {

enum class transport_mode {
    local,   // 로컬 구독자에게만 라우팅
    remote,  // 전송 어댑터를 통해서만 전송
    hybrid   // 로컬 및 원격 동시 라우팅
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

## 메시지 브로커 API

**헤더**: `<kcenon/messaging/core/message_broker.h>`

PIMPL 경계 뒤에서 라우트 관리, 우선순위 라우팅, 콘텐츠 기반 필터링(`content_filters`), 메시지 변환 스테이지(`transform_stage`), 재생 가능한 Dead Letter Queue(`dlq_config`, `dlq_policy`: `drop_oldest`, `drop_newest`, `block`)를 제공합니다. 자세한 사용법은 [docs/core/MESSAGE_BROKER.md](core/MESSAGE_BROKER.md)를 참조하세요.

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

## 토픽 라우팅

**헤더**: `<kcenon/messaging/core/topic_router.h>`

### 와일드카드 규칙

| 패턴 | 의미 | 일치 예시 | 불일치 예시 |
|------|------|-----------|-------------|
| `*` | 단일 토픽 레벨 일치 | `user.*` -> `user.created` | `user.profile.updated` |
| `#` | 0개 이상의 토픽 레벨 일치 | `user.#` -> `user.profile.updated` | `order.created` |

### `topic_router` 및 C++20 Concepts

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

## 메시지 큐 API

**헤더**: `<kcenon/messaging/core/message_queue.h>`, `<kcenon/messaging/interfaces/queue_interface.h>`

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

## 메시징 패턴 API

**네임스페이스**: `kcenon::messaging::patterns` (상세 내용: [패턴 API 레퍼런스](advanced/PATTERNS_API.md))

| 패턴 | 헤더 | 주요 클래스 |
|------|------|-------------|
| **Pub/Sub** | `<kcenon/messaging/patterns/pub_sub.h>` | `publisher`, `subscriber` (소멸 시 자동 구독 해제) |
| **Request/Reply** | `<kcenon/messaging/patterns/request_reply.h>` | `request_reply_handler`, `request_client`, `request_server` |
| **Event Streaming** | `<kcenon/messaging/patterns/event_streaming.h>` | `event_stream` (재생 버퍼), `event_batch_processor` |
| **Message Pipeline** | `<kcenon/messaging/patterns/message_pipeline.h>` | `message_pipeline` (`add_stage`, `remove_stage`, `start`, `stop`), C++20 concepts `MessageProcessorCallable`, `MessageTransformerCallable`, `MessageEnricherCallable` |

---

## Task 큐 서브시스템

**네임스페이스**: `kcenon::messaging::task`

전체 레퍼런스는 [docs/task/API_REFERENCE.kr.md](task/API_REFERENCE.kr.md)에 있습니다. `<kcenon/messaging/task/>` 아래 주요 헤더:

- `task_system.h` -- 통합 파사드 (`task_system`, `task_system_config`)
- `task.h` -- `task`, `task_builder`, `task_config`, `task_state`
- `task_client.h` -- `task_client` (`send`, `submit`, `chain`, `chord`, 선택적 `IExecutor`)
- `task_queue.h` -- 명명 우선순위 큐 및 지연 ETA 스케줄링 (`delayed_task_worker`)
- `worker_pool.h` -- `kcenon::thread::thread_base` 기반 `task_pool_worker` 워커 풀
- `task_handler.h` / `task_context.h` -- `task_handler_interface`, CRTP `task_handler_base<Derived>`, `task_context`
- `result_backend.h` / `memory_result_backend.h` / `async_result.h` -- 상태/결과 저장 및 `async_result` 콜백
- `scheduler.h` / `cron_parser.h` / `monitor.h` -- 주기적/크론 스케줄링 및 모니터링

---

## 백엔드 및 전송 어댑터

### 실행 백엔드 (`kcenon::messaging`)

- `standalone_backend` (`<kcenon/messaging/backends/standalone_backend.h>`): `kcenon::thread::thread_pool`을 소유하고 `common::interfaces::IExecutor`를 제공합니다.
- `integration_backend` (`<kcenon/messaging/backends/integration_backend.h>`): 호출자가 제공한 `IExecutor`, 선택적 `ILogger`, 선택적 `IMonitor`를 래핑합니다.

### 네트워크 전송 어댑터 (`kcenon::messaging::adapters`)

- `transport_interface` (`<kcenon/messaging/adapters/transport_interface.h>`): `connect()`, `disconnect()`, `send()`, `send_binary()`, 콜백 등록, `get_statistics()`.
- `http_transport` (`<kcenon/messaging/adapters/http_transport.h>`): `post()`, `get()`, 커스텀 헤더 (`http_transport_config`).
- `websocket_transport` (`<kcenon/messaging/adapters/websocket_transport.h>`): `subscribe()`, `unsubscribe()`, `send_text()`, `ping()`, 자동 재연결 (`websocket_transport_config`에 선택적 `IExecutor` 지원).
- `resilient_transport` (`<kcenon/messaging/adapters/resilient_transport.h>`): 지수 백오프 `retry_config`, `common::resilience::circuit_breaker_config`, 폴백 전송 (`set_fallback()`).

> 참고: `KCENON_WITH_NETWORK_SYSTEM=OFF`로 빌드되면 `http_transport`와 `websocket_transport`는 `is_available == false`인 스텁으로 동작하며 `error::not_supported`를 반환합니다.

---

## 직렬화, DI, 컬렉터 및 통합

- **직렬화** (`<kcenon/messaging/serialization/message_serializer.h>`): `message_serializer` (`serialization_format::binary`, `json`, `xml`).
- **의존성 주입** (`<kcenon/messaging/di/messaging_bootstrapper.h>`, `<kcenon/messaging/di/service_registration.h>`): `messaging_bootstrapper::integrate()`, `messaging_bootstrapper::builder`, `IMessageBus`.
- **모니터링 컬렉터** (`<kcenon/messaging/collectors/message_bus_collector.h>`): `message_bus_collector` 및 `message_bus_health_monitor` (`MESSAGING_ENABLE_MONITORING=ON`).
- **이벤트 및 실행자 통합** (`<kcenon/messaging/integration/>`): `messaging_event_bridge`, `task_event_bridge`, `message_processor_job`, `message_reply_job`, `executor_message_handler`, `messaging_container_builder`, `messaging_health_checks`.

---

## 에러 코드

**헤더**: `<kcenon/messaging/error/error_codes.h>` (`kcenon::messaging::error`, 범위 `-700` ~ `-799`)

| 범위 | 분류 | 주요 코드 |
|------|------|-----------|
| `-700` ~ `-719` | 메시지 및 태스크 | `invalid_message` (`-700`), `message_too_large` (`-701`), `message_expired` (`-702`), `message_serialization_failed` (`-704`), `task_not_found` (`-706`), `task_timeout` (`-709`), `task_failed` (`-710`) |
| `-720` ~ `-739` | 라우팅 | `routing_failed` (`-720`), `unknown_topic` (`-721`), `no_subscribers` (`-722`), `invalid_topic_pattern` (`-723`), `route_not_found` (`-724`) |
| `-740` ~ `-759` | 큐 및 DLQ | `queue_full` (`-740`), `queue_empty` (`-741`), `queue_stopped` (`-742`), `queue_timeout` (`-745`), `dlq_full` (`-746`), `dlq_message_not_found` (`-748`), `dlq_not_configured` (`-750`) |
| `-760` ~ `-779` | 구독 | `subscription_failed` (`-760`), `subscription_not_found` (`-761`), `duplicate_subscription` (`-762`), `unsubscribe_failed` (`-763`) |
| `-780` ~ `-799` | 발행 및 전송 | `publication_failed` (`-780`), `no_route_found` (`-781`), `broker_not_started` (`-784`), `request_timeout` (`-788`), `not_supported` (`-789`), `connection_failed` (`-790`), `send_timeout` (`-791`), `receive_timeout` (`-792`), `authentication_failed` (`-793`), `not_connected` (`-794`) |

`kcenon::messaging::error::get_error_message(int code)`를 사용하여 사람이 읽을 수 있는 오류 메시지를 조회할 수 있습니다.
