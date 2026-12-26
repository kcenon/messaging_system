# Messaging System

**Status: experimental** | **Source version:** 2.0.0-alpha.1 (no tagged release published yet)

[![CI](https://github.com/kcenon/messaging_system/actions/workflows/ci.yml/badge.svg)](https://github.com/kcenon/messaging_system/actions/workflows/ci.yml)
[![Coverage](https://github.com/kcenon/messaging_system/actions/workflows/coverage.yml/badge.svg)](https://github.com/kcenon/messaging_system/actions/workflows/coverage.yml)
[![Static Analysis](https://github.com/kcenon/messaging_system/actions/workflows/static-analysis.yml/badge.svg)](https://github.com/kcenon/messaging_system/actions/workflows/static-analysis.yml)

> **Language:** [English](README.md) | **한국어**

## 개요

`messaging_system`은 [kcenon](https://github.com/kcenon) 에코시스템의 **실험적(experimental)** C++20 메시징 인프라 라이브러리입니다. 토픽 기반 Pub/Sub(`message_bus`, `topic_router`), Request/Reply, 이벤트 스트리밍, 파이프라인, 분산 작업 큐 및 `network_system` / `container_system` 기반 Zero-Asio HTTP/WebSocket 전송을 제공합니다(`#253`).

> **실험적 상태 안내:** 아직 공식 릴리스 태그가 배포되지 않았으며 `v2.0.0` 이전까지 공개 API가 변경될 수 있습니다. 벤치마크 측정 방법론과 수치는 [docs/BENCHMARKS.kr.md](docs/BENCHMARKS.kr.md) 및 [docs/performance/BASELINE.kr.md](docs/performance/BASELINE.kr.md)에서 별도로 관리합니다.

## 주요 기능

- **핵심 메시징**: `message_bus`, 락프리 2-에포크 구독 해제 드레인을 지원하는 와일드카드 `topic_router`(`*`, `#`), 콘텐츠 필터 및 DLQ 재생을 갖춘 `message_broker`, 우선순위 `message_queue`, `message_serializer`.
- **메시징 패턴 및 작업 큐**: Pub/Sub(`publisher`, `subscriber`), Request/Reply, 이벤트 스트리밍, 메시지 파이프라인 및 `cron_parser` 기반 분산 작업 큐 `task_system`(`#255`).
- **백엔드 및 전송**: `standalone_backend`, `integration_backend`(`IExecutor`) 및 Zero-Asio HTTP/WebSocket 전송 어댑터(`KCENON_WITH_NETWORK_SYSTEM=ON`).
- **관측성 및 안정성**: 선택적 `monitoring_system` 컬렉터(`MESSAGING_ENABLE_MONITORING=ON`), `common_system::ILogger` 런타임 바인딩(`GlobalLoggerRegistry`), libFuzzer, A/B 성능 회귀 CI 및 진단 소크 CI(`#254`, `#255`, `#257`, `#259`).
- **C++20 모듈 (실험적)**: 선택적 `kcenon::messaging_modules` 타깃 (`MESSAGING_BUILD_MODULES=ON`, CMake 3.28+).

## 시작하기

### 요구사항

| 의존성 | 버전 | 필수 | 비고 |
|--------|------|------|------|
| C++20 컴파일러 | GCC 13+ / Clang 16+ / Apple Clang 15+ / MSVC 2022+ | 예 | Ubuntu 24.04, macOS 15, Windows 2022 검증 |
| CMake | 3.16+ (모듈 빌드 시 3.28+) | 예 | 빌드 시스템 |
| 필수 에코시스템 | `common_system`, `thread_system`, `container_system` | 예 | 로깅은 `common_system::ILogger` + `GlobalLoggerRegistry` 사용 (`logger_system` 직접 CMake/vcpkg 의존성 없음) |
| [network_system](https://github.com/kcenon/network_system) | main / v1.0.0 (Zero-Asio) | 선택 | 기본 `ON` (`KCENON_WITH_NETWORK_SYSTEM=ON`, 기본 TLS 비활성화로 프라이빗 링크) |
| [monitoring_system](https://github.com/kcenon/monitoring_system) | latest | 선택 | 기본 `ON` (`MESSAGING_ENABLE_MONITORING=ON`) |
| [database_system](https://github.com/kcenon/database_system) | latest | 선택 | 선택적 영속성 저장 지원 |
| OpenSSL | 3.x | 선택 | `MESSAGING_ENABLE_TLS=ON` 시 사용 (`vcpkg.json`은 `openssl` `3.4.1` 고정) |

### 소스 빌드

```bash
# 로컬 형제 디렉터리 사용 (common_system, thread_system, container_system 및 선택 의존성)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DMESSAGING_USE_LOCAL_SYSTEMS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure

# 또는 FetchContent 사용 (로컬 빌드/테스트용; FetchContent 모드에서는 install 규칙 비활성화)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DMESSAGING_USE_FETCHCONTENT=ON
cmake --build build --parallel
```

> **설치 및 CMake 연동 주의:** `install()`은 아직 `messaging_system-config.cmake` 없이 `messaging_system-targets.cmake`만 내보내며, `MESSAGING_USE_LOCAL_SYSTEMS=ON` 또는 `MESSAGING_USE_FETCHCONTENT=ON`일 때는 비활성화됩니다. 소비자 프로젝트에서는 `FetchContent` 또는 `add_subdirectory`로 포함해 `MessagingSystem::messaging_system_core`를 링크하는 방식을 권장합니다.

### CMake 연동 (`FetchContent`)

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

### 기본 Pub/Sub 예제 (`examples/patterns/pub_sub/example_pub_sub.cpp`)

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

## 빌드 옵션

| 옵션 | 기본값 | 설명 |
|------|--------|------|
| `MESSAGING_USE_EXTERNAL_SYSTEMS` | `ON` | 설치된 / vcpkg 에코시스템 패키지 탐색 |
| `MESSAGING_USE_LOCAL_SYSTEMS` | `OFF` | 형제 소스 디렉터리 사용 |
| `MESSAGING_USE_FETCHCONTENT` | `OFF` | FetchContent로 의존성 다운로드 |
| `KCENON_WITH_NETWORK_SYSTEM` | `ON` | `network_system` HTTP/WebSocket 전송 어댑터 활성화 |
| `MESSAGING_ENABLE_MONITORING` | `ON` | `monitoring_system` 메트릭 컬렉터 통합 활성화 |
| `MESSAGING_ENABLE_LOGGING` | `ON` | `common_system::ILogger` 기반 로깅 활성화 |
| `MESSAGING_ENABLE_TLS` | `OFF` | TLS/SSL 지원 활성화 |
| `MESSAGING_ENABLE_TRACING` | `ON` | 분산 추적 컨텍스트 활성화 |
| `MESSAGING_ENABLE_HEALTH_CHECKS` | `ON` | 헬스 체크 및 서킷 브레이커 활성화 |
| `MESSAGING_USE_LOCKFREE` | `OFF` | 락프리 큐 자료구조 활성화 |
| `MESSAGING_BUILD_TESTS` | `ON` | 유닛 테스트 빌드 |
| `MESSAGING_BUILD_INTEGRATION_TESTS` | `ON` | 통합 테스트 빌드 |
| `MESSAGING_BUILD_EXAMPLES` | `ON` | 예제 애플리케이션 빌드 |
| `MESSAGING_BUILD_BENCHMARKS` | `OFF` | 벤치마크 타깃 빌드 |
| `MESSAGING_BUILD_MODULES` | `OFF` | 실험적 C++20 모듈 타깃(`kcenon::messaging_modules`) 빌드 |

`isolated` CMake 프리셋(`cmake --preset isolated`)은 선택적 `network_system` 및 `monitoring_system` 의존성을 비활성화(`KCENON_WITH_NETWORK_SYSTEM=OFF`, `MESSAGING_ENABLE_MONITORING=OFF`)하여 폴백 경로를 검증합니다.

## 에코시스템 통합

`messaging_system`은 14개 저장소 kcenon C++20 에코시스템의 **Tier 5**(`experimental`)에 위치하며 `common_system`, `thread_system`, `container_system`을 필수로, `network_system`, `monitoring_system`, `database_system`을 선택적으로 사용합니다(로깅은 `logger_system` 직접 의존 없이 `common_system::ILogger`를 사용). `pacs_bridge`에서 선택적으로 통합됩니다.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/assets/diagrams/ecosystem-self-dark.svg">
  <img src="docs/assets/diagrams/ecosystem-self.svg" alt="messaging_system이 강조된 kcenon 14개 저장소 에코시스템 토폴로지">
</picture>

자세한 의존성 매트릭스는 [docs/ECOSYSTEM.md](docs/ECOSYSTEM.md), 전체 14개 저장소 카탈로그는 [kcenon Ecosystem Overview](https://github.com/kcenon/common_system/blob/main/docs/ECOSYSTEM_OVERVIEW.md)를 참조하세요.

## 문서

| 문서 | 설명 |
|------|------|
| [아키텍처](docs/ARCHITECTURE.kr.md) | 메시지 버스, 라우터, 백엔드 및 전송 설계 |
| [API 레퍼런스](docs/API_REFERENCE.kr.md) | 공개 클래스, 패턴 및 오류 코드 |
| [주요 기능](docs/FEATURES.kr.md) | 기능 개요 및 메시징 패턴 |
| [벤치마크](docs/BENCHMARKS.kr.md) | 재현 가능한 벤치마크 스위트 및 방법론 |
| [성능 기준선](docs/performance/BASELINE.kr.md) | 실측 5회 중앙값 기준선 및 검증 상태 |
| [프로젝트 구조](docs/PROJECT_STRUCTURE.kr.md) | 디렉터리 레이아웃 및 모듈 경계 |
| [에코시스템 통합](docs/ECOSYSTEM.md) | 14개 저장소 kcenon 에코시스템 내 위치 |
| [에이전트 가이드](CLAUDE.md) | 저장소 빌드, 아키텍처 및 불변 규칙 요약 |
| [변경 이력](CHANGELOG.md) | 최근 개발 이력 |
| [문서 색인](docs/README.kr.md) | 전체 문서 레지스트리 |

## 기여 및 라이선스

기여는 Pull Request로 환영하며, 가이드라인은 [docs/contributing/CONTRIBUTING.md](docs/contributing/CONTRIBUTING.md) 및 [GitHub Issues](https://github.com/kcenon/messaging_system/issues)를 참조하세요.

BSD 3-Clause License — 자세한 내용은 [LICENSE](LICENSE) 파일을 참조하세요.
