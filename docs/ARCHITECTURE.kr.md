---
doc_id: "MSG-ARCH-002"
doc_title: "Messaging System 아키텍처"
doc_version: "1.0.0"
doc_date: "2026-12-21"
doc_status: "Released"
project: "messaging_system"
category: "ARCH"
---

# Messaging System 아키텍처

> **Language:** [English](ARCHITECTURE.md) | **한국어**

`kcenon::messaging` C++20 메시징 인프라 라이브러리의 기술 아키텍처 및 계층별 모듈 설계 문서입니다 (`Status: experimental`, 소스 버전 `1.0.0`, `MESSAGING_ABI_VERSION=2`).

## 개요

`messaging_system`은 비동기 Pub/Sub(`message_bus`), 와일드카드 토픽 라우팅(`topic_router`), 우선순위 라우팅 및 DLQ(Dead Letter Queue) 재생(`message_broker`), 메시징 패턴(`pub_sub`, `request_reply`, `event_streaming`, `message_pipeline`), 분산 작업 큐(`task_system`), Zero-Asio HTTP/WebSocket 전송 어댑터를 제공합니다.

### 에코시스템 내 위치

`messaging_system`은 14개 저장소 kcenon 에코시스템의 **Tier 5**(`experimental`)에 위치합니다:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/diagrams/ecosystem-self-dark.svg">
  <img src="assets/diagrams/ecosystem-self.svg" alt="messaging_system이 강조된 kcenon 14개 저장소 에코시스템 토폴로지">
</picture>

- **필수 의존성**: `common_system` (Tier 0: `Result<T>`, `IExecutor`, `ILogger` + `GlobalLoggerRegistry`, `IMonitor`, resilience), `thread_system` (Tier 1: `thread_pool`, `thread_base`), `container_system` (Tier 1: `value_container`).
- **로깅 아키텍처**: `logger_system`은 CMake 및 vcpkg 의존성이 **아닙니다** (Issue `#94`에서 제거, [ADR-001](adr/001-logging-architecture.kr.md) 참조). 로깅은 `common_system::ILogger`와 `GlobalLoggerRegistry`를 통해 런타임에 선택적으로 바인딩됩니다.
- **선택적 통합**: `network_system` (`KCENON_WITH_NETWORK_SYSTEM=ON`, 기본 `KCENON_NETWORK_ENABLE_TLS=OFF`로 프라이빗 링크), `monitoring_system` (`MESSAGING_ENABLE_MONITORING=ON`), `database_system`.

## 계층 아키텍처

모든 공개 헤더는 `include/kcenon/messaging/` (`49`개 헤더) 아래에 위치하며 `messaging_system_core` (`MessagingSystem::messaging_system_core`) 정적 라이브러리로 빌드됩니다. 선택적으로 C++20 모듈 타깃(`kcenon::messaging_modules`)을 제공합니다.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/diagrams/messaging-layered-architecture-dark.svg">
  <img src="assets/diagrams/messaging-layered-architecture.svg" alt="messaging_system 계층 아키텍처">
</picture>

### 계층 구성

| 계층 | 헤더 위치 (`include/kcenon/messaging/`) | 주요 역할 |
|------|------------------------------------------|-----------|
| **패턴 및 작업 큐 파사드** | `patterns/*.h`, `task/*.h` | `publisher`/`subscriber`, `request_client`/`request_server`, `event_stream`/`event_batch_processor`, `message_pipeline`, `task_system` 분산 작업 큐 |
| **핵심 라우팅, 버스 및 큐** | `core/*.h`, `interfaces/*.h`, `serialization/*.h` | `message`/`message_builder`, `message_bus`, `message_broker` (PIMPL + DLQ + 콘텐츠 필터), `topic_router`, `message_queue`, `message_serializer` |
| **백엔드, 어댑터 및 DI** | `backends/*.h`, `adapters/*.h`, `di/*.h`, `collectors/*.h`, `integration/*.h`, `error/*.h` | `standalone_backend`, `integration_backend`, `http_transport`, `websocket_transport`, `resilient_transport`, `messaging_bootstrapper`, `message_bus_collector`, 에러 코드 (`-700` ~ `-799`) |
| **기반 계약** | `common_system`, `thread_system`, `container_system` | `Result<T>`/`VoidResult`, `IExecutor`, `ILogger`, `thread_pool`/`thread_base`, `value_container` |

## 핵심 서브시스템

### 1. 메시지 모델 및 직렬화 (`core/message.h`, `serialization/message_serializer.h`)

- `message`는 `message_metadata` (`id`, `topic`, `source`, `target`, `correlation_id`, `trace_id`, `message_type`, `message_priority`, `timestamp`, `ttl`, `headers`)와 `std::shared_ptr<container_module::value_container>` 페이로드를 캡슐화합니다.
- `message_builder`는 `common::Result<message>`를 반환하는 플루언트 빌더 API를 제공합니다.
- `message_serializer`는 `container_system` 기반의 `binary`, `json`, `xml` 포맷을 지원합니다.

### 2. 토픽 라우터 및 메시지 브로커 (`core/topic_router.h`, `core/message_broker.h`)

- `topic_router`는 MQTT 스타일 와일드카드(`*` 단일 레벨, `#` 다중 레벨), 우선순위 정렬(`0-10`), C++20 Concept(`SubscriptionCallable`, `MessageFilterCallable`)을 지원합니다. `unsubscribe()`와 `clear()`는 스레드별 리더 슬롯 기반 락프리 2-에포크 드레인을 사용하여 `route()` 경로의 원자적 RMW를 없애고 진행 중인 콜백 완료를 보장합니다.
- `message_broker`는 PIMPL 경계 뒤에서 라우트 관리(`add_route`, `enable_route`, `disable_route`), 콘텐츠 기반 필터(`content_filters::has_field`, `field_equals` 등), 변환 스테이지(`transform_stage`), DLQ(`dlq_config`, `dlq_policy`: `drop_oldest`, `drop_newest`, `block`), 재생 기능 및 `broker_statistics`를 제공합니다.

### 3. 메시지 버스 및 큐 (`core/message_bus.h`, `core/message_queue.h`)

- `message_bus`는 발행, 큐 버퍼링, `backend_interface`를 통한 워커 디스패치, 선택적 데드레터 큐, `transport_mode` (`local`, `remote`, `hybrid`)를 조정합니다.
- `message_queue`는 `queue_interface`를 구현하며 유한 용량(`max_size`), 선택적 우선순위 정렬(`enable_priority`), `drop_on_full` 오버플로 정책을 지원합니다.

### 4. 실행 백엔드 (`backends/`)

- `standalone_backend`는 `kcenon::thread::thread_pool`을 소유하고 `common::interfaces::IExecutor`로 어댑트합니다(`executor_job_wrapper`는 `std::promise<void>`를 직접 내장하여 디스패치당 힙 할당을 제거).
- `integration_backend`는 외부에서 관리되는 `IExecutor`, 선택적 `ILogger`, 선택적 `IMonitor`를 소유권 이전 없이 주입받아 사용합니다.

### 5. 전송 어댑터 및 복원력 (`adapters/`)

- `http_transport`와 `websocket_transport`는 `KCENON_WITH_NETWORK_SYSTEM=1`일 때 `network_system` 기반 `transport_interface`를 구현하고, 비활성화 시 `error::not_supported`를 반환하는 스텁으로 컴파일됩니다(`isolated` 프리셋으로 검증). 두 어댑터 모두 TLS 비활성화(`KCENON_NETWORK_ENABLE_TLS=OFF`) 시 널 파사드 클라이언트를 안전하게 가드합니다.
- `resilient_transport`는 임의의 `transport_interface`를 래핑해 지수 백오프 재시도(`retry_config`), `common::resilience` 서킷 브레이커(`CLOSED`/`OPEN`/`HALF_OPEN`), 폴백 전송을 제공합니다.

### 6. 분산 작업 큐 (`task/`)

- `task_system`은 `task_client`, `task_queue` (`thread_base` 기반 `delayed_task_worker` 포함), `worker_pool` (`thread_base` 기반 `task_pool_worker`), `memory_result_backend`, `task_scheduler` (`cron_parser` + `scheduler_worker`), `task_monitor`를 통합합니다. 자세한 내용은 [Task 모듈 아키텍처](task/ARCHITECTURE.kr.md)를 참조하세요.

## 관측성, DI 및 통합

- **의존성 주입**: `messaging_bootstrapper`는 `common::di::unified_bootstrapper`와 통합되어 라이프사이클 관리 및 자동 종료 훅을 등록합니다(`di/messaging_bootstrapper.h`, `di/service_registration.h`).
- **메트릭 및 헬스 체크**: `collectors/message_bus_collector.h`는 `MESSAGING_ENABLE_MONITORING=ON` (`WITH_MONITORING_SYSTEM`) 시 `monitoring_system`과 연동되며 `message_bus_health_monitor`를 포함합니다.
- **이벤트 브리지**: `integration/event_bridge.h`와 `integration/task_event_bridge.h`는 버스/작업 이벤트를 `common_system`의 `simple_event_bus`로 브리지합니다.

## 관련 문서

- [API 레퍼런스](API_REFERENCE.kr.md) -- 공개 클래스, 시그니처 및 에러 코드 (`-700` ~ `-799`)
- [메시지 브로커 가이드](core/MESSAGE_BROKER.md) -- 브로커, DLQ 및 콘텐츠 라우팅 상세 가이드
- [Task 모듈 아키텍처](task/ARCHITECTURE.kr.md) -- 분산 작업 큐 서브시스템 설계
- [에코시스템 통합](ECOSYSTEM.md) -- 14개 저장소 의존성 매트릭스
- [성능 기준선](performance/BASELINE.kr.md) -- 실측 5회 중앙값 기준선 및 검증 상태
- [예제](../examples/) -- 패턴, 네트워크, 통합 및 작업 큐 예제
