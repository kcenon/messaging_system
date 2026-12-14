# Messaging System

**Status: experimental** | **Source version:** 1.0.0 (no tagged release published yet)

[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](https://isocpp.org/std/the-standard)
[![CI](https://github.com/kcenon/messaging_system/actions/workflows/ci.yml/badge.svg)](https://github.com/kcenon/messaging_system/actions/workflows/ci.yml)
[![Coverage](https://github.com/kcenon/messaging_system/actions/workflows/coverage.yml/badge.svg)](https://github.com/kcenon/messaging_system/actions/workflows/coverage.yml)
[![Static Analysis](https://github.com/kcenon/messaging_system/actions/workflows/static-analysis.yml/badge.svg)](https://github.com/kcenon/messaging_system/actions/workflows/static-analysis.yml)
[![License](https://img.shields.io/github/license/kcenon/messaging_system)](LICENSE)

> **Language:** [English](README.md) | **한국어**

## 개요

`messaging_system`은 [kcenon](https://github.com/kcenon) 에코시스템의 **실험적(experimental)** C++20 메시징 인프라 라이브러리입니다. 토픽 기반 Pub/Sub(`message_bus`, `topic_router`), Request/Reply, 이벤트 스트리밍, 파이프라인, 작업 스케줄링 및 `network_system` v1.0.0 / `container_system` v1.0.0 기반 Zero-Asio HTTP/WebSocket 전송을 제공합니다(`#253`).

> **실험적 상태 안내:** 아직 공식 릴리스 태그가 배포되지 않았으며 `v1.0.0` 이전까지 공개 API가 변경될 수 있습니다. 벤치마크 측정 방법론과 수치는 [docs/BENCHMARKS_KO.md](docs/BENCHMARKS_KO.md)에서 별도로 관리합니다.

## 주요 기능

- **핵심 메시징**: `message_bus`, 와일드카드 `topic_router`(`*`, `#`), 스레드 안전 우선순위 `message_queue`, 데드레터 큐 및 컨테이너 기반 `message_serializer`.
- **메시징 패턴**: Pub/Sub(`publisher`, `subscriber`), Request/Reply, 이벤트 스트리밍, 메시지 파이프라인 및 예약 작업 큐(`cron_parser`, `#255`에서 퍼징 추가).
- **백엔드 및 전송**: `standalone_backend`, `integration_backend`(`IExecutor`) 및 Zero-Asio HTTP/WebSocket 전송 어댑터(`KCENON_WITH_NETWORK_SYSTEM=ON`).
- **관측성 및 안정성**: 선택적 `monitoring_system` 컬렉터(`MESSAGING_ENABLE_MONITORING=ON`), `logger_system` 통합(`MESSAGING_ENABLE_LOGGING=ON`), libFuzzer, A/B 성능 회귀 CI 및 진단 소크 CI(`#254`, `#255`, `#257`, `#259`).
- **C++20 모듈 (실험적)**: 선택적 `kcenon::messaging_modules` 타깃 (`MESSAGING_BUILD_MODULES=ON`, CMake 3.28+).

## 빠른 시작

### 요구사항

| 의존성 | 버전 | 필수 | 비고 |
|--------|------|------|------|
| C++20 컴파일러 | GCC 13+ / Clang 16+ / Apple Clang 15+ / MSVC 2022+ | 예 | Ubuntu 24.04, macOS 15, Windows 2022 검증 |
| CMake | 3.20+ (선언 최소 3.16, 모듈 3.28+) | 예 | 빌드 시스템 |
| kcenon 에코시스템 | `common_system`, `thread_system`, `container_system`, `logger_system` | 예 | 필수 의존성 |
| [network_system](https://github.com/kcenon/network_system) | v1.0.0 (Zero-Asio) | 선택 | 기본 활성화 (`KCENON_WITH_NETWORK_SYSTEM=ON`) |
| [monitoring_system](https://github.com/kcenon/monitoring_system) | latest | 선택 | 기본 활성화 (`MESSAGING_ENABLE_MONITORING=ON`) |
| OpenSSL | 3.x | 선택 | 참고: `vcpkg.json`은 현재 `openssl` `3.4.1`을 고정하며, TLS 활성화(`MESSAGING_ENABLE_TLS=ON`) 시 `network_system` v1.0.0은 OpenSSL 3.5+를 권장 |

### 소스 빌드

```bash
# 로컬 형제 디렉터리 사용 (common_system, thread_system, container_system, logger_system, network_system, monitoring_system)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DMESSAGING_USE_LOCAL_SYSTEMS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure

# 또는 FetchContent 사용 (로컬 빌드/테스트용; FetchContent 모드에서는 install 규칙 비활성화)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DMESSAGING_USE_FETCHCONTENT=ON
cmake --build build --parallel
```

> **설치 주의:** `CMakeLists.txt`는 `MESSAGING_USE_FETCHCONTENT=ON`일 때 FetchContent 타깃을 내보낼 수 없어 `cmake --install`을 비활성화합니다. CMake 패키지로 설치하려면 설치된/vcpkg 의존성에 대해 `MESSAGING_USE_FETCHCONTENT=OFF`로 구성한 뒤 `cmake --install build`를 실행하세요.

### CMake 연동

```cmake
find_package(messaging_system CONFIG REQUIRED)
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
| `MESSAGING_USE_FETCHCONTENT` | `OFF` | FetchContent로 의존성 다운로드 (`install()` 비활성화) |
| `KCENON_WITH_NETWORK_SYSTEM` | `ON` | `network_system` HTTP/WebSocket 전송 어댑터 활성화 |
| `MESSAGING_ENABLE_MONITORING` | `ON` | `monitoring_system` 메트릭 컬렉터 통합 활성화 |
| `MESSAGING_ENABLE_LOGGING` | `ON` | `logger_system` 통합 활성화 |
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

`messaging_system`은 14개 저장소 kcenon C++20 에코시스템의 **Tier 5**(`experimental`)에 위치하며 `common_system`, `thread_system`, `container_system`, `logger_system`을 필수로, `monitoring_system`과 `network_system`을 선택적으로 의존합니다. `pacs_bridge`에서 선택적으로 통합됩니다.

자세한 의존성 매트릭스는 [docs/ECOSYSTEM.md](docs/ECOSYSTEM.md), 전체 14개 저장소 카탈로그는 [kcenon Ecosystem Overview](https://github.com/kcenon/common_system/blob/main/docs/ECOSYSTEM_OVERVIEW.md)를 참조하세요.

## 문서

| 문서 | 설명 |
|------|------|
| [아키텍처](docs/ARCHITECTURE_KO.md) | 메시지 버스, 라우터, 백엔드 및 전송 설계 |
| [API 레퍼런스](docs/API_REFERENCE_KO.md) | 공개 클래스, 패턴 및 오류 코드 |
| [주요 기능](docs/FEATURES_KO.md) | 기능 개요 및 메시징 패턴 |
| [벤치마크](docs/BENCHMARKS_KO.md) | 재현 가능한 벤치마크 스위트 및 방법론 |
| [프로젝트 구조](docs/PROJECT_STRUCTURE_KO.md) | 디렉터리 레이아웃 및 모듈 경계 |
| [에코시스템 통합](docs/ECOSYSTEM.md) | 14개 저장소 kcenon 에코시스템 내 위치 |
| [변경 이력](CHANGELOG.md) | 최근 개발 이력 |
| [문서 색인](docs/README_KO.md) | 전체 문서 레지스트리 |

## 기여 및 라이선스

기여는 Pull Request로 환영하며, 가이드라인은 [docs/contributing/](docs/contributing/) 및 [GitHub Issues](https://github.com/kcenon/messaging_system/issues)를 참조하세요.

BSD 3-Clause License — 자세한 내용은 [LICENSE](LICENSE) 파일을 참조하세요.
