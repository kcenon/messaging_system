---
doc_id: "MSG-PERF-004"
doc_title: "성능 기준선"
doc_version: "1.2.0"
doc_date: "2026-12-20"
doc_status: "Released"
project: "messaging_system"
category: "PERF"
---

# 성능 기준선

> **Language:** [English](BASELINE.md) | **한국어**

**버전**: 1.2.0
**최종 업데이트**: 2026-12-20

---

## 개요

이 문서는 CI 및 로컬 빌드에서 회귀를 탐지할 수 있도록 `messaging_system`의 성능 기준선과 최적화 전/후 벤치마크 실측 결과(이슈 #267, #268, #269)를 정리합니다.

---

## 기준선 메트릭 (5회 실행 중앙값)

### 메시지 생성 (`bench_message_creation`)

| 메트릭 | 최적화 전 (`origin/main`) | 최적화 후 (`e8422dd`) | 속도 향상 |
|--------|--------------------------|-----------------------|-----------|
| 기본 메시지 생성 | 0.724 us (0.000724 ms) | 0.105 us (0.000105 ms) | 6.90x |
| 메타데이터 포함 메시지 | 0.679 us (0.000679 ms) | 0.101 us (0.000101 ms) | 6.72x |
| 전체 메타데이터 포함 메시지 | 0.765 us (0.000765 ms) | 0.169 us (0.000169 ms) | 4.53x |
| 메시지 복사 | 0.039 us (0.000039 ms) | 0.026 us (0.000026 ms) | 1.50x |
| 메시지 생성 처리량 | 1,357,935 ops/sec | 12,652,089 ops/sec | 9.32x |

### 메시지 큐 (`bench_message_queue`)

| 메트릭 | 최적화 전 (`origin/main`) | 최적화 후 (`e8422dd`) | 속도 향상 |
|--------|--------------------------|-----------------------|-----------|
| 큐 Enqueue | 0.083 us (0.000083 ms) | 0.081 us (0.000081 ms) | 1.02x |
| 큐 Dequeue | 0.072 us (0.000072 ms) | 0.069 us (0.000069 ms) | 1.04x |
| 우선순위 큐 Enqueue | 0.126 us (0.000126 ms) | 0.122 us (0.000122 ms) | 1.03x |
| 큐 Enqueue 처리량 | 7,914,601 ops/sec | 11,762,457 ops/sec | 1.49x |

### 토픽 라우터 (`bench_topic_router`)

| 메트릭 | 최적화 전 (`origin/main`) | 최적화 후 (`e8422dd`) | 속도 향상 |
|--------|--------------------------|-----------------------|-----------|
| 라우터 구독 | 0.735 us (0.000735 ms) | 0.159 us (0.000159 ms) | 4.62x |
| 단일 구독자 라우팅 | 0.166 us (0.000166 ms) | 0.054 us (0.000054 ms) | 3.07x |
| 와일드카드 라우팅 | 0.863 us (0.000863 ms) | 0.094 us (0.000094 ms) | 9.18x |
| 10명 구독자 라우팅 | 0.598 us (0.000598 ms) | 0.061 us (0.000061 ms) | 9.80x |
| 복합 라우팅 | 1.766 us (0.001766 ms) | 0.178 us (0.000178 ms) | 9.92x |
| 라우터 처리량 | 6,983,708 ops/sec | 28,161,740 ops/sec | 4.03x |

### 워커 풀 및 작업 큐 (`bench_worker_throughput`, `bench_task_queue`)

| 메트릭 | 최적화 전 (`origin/main`) | 최적화 후 (`e8422dd`) | 속도 향상 |
|--------|--------------------------|-----------------------|-----------|
| 핸들러 디스패치 | 1,658.565 us (1.658565 ms) | 23.022 us (0.023022 ms) | 72.04x |
| 결과 대기 (`Wait For Result`) | 214.508 us (0.214508 ms) | 170.645 us (0.170645 ms) | 1.26x |
| 단일 워커 (빈 태스크) | 34,057 ops/sec | 883,887 ops/sec | 25.95x |
| 워커 확장성 (1w) | 40,768 tasks/sec | 665,282 tasks/sec | 16.32x |
| 워커 확장성 (2w) | 114,901 tasks/sec | 367,685 tasks/sec | 3.20x |
| 워커 확장성 (4w) | 245,820 tasks/sec | 396,180 tasks/sec | 1.61x |
| 혼합 워크로드 전체 | 64,555 tasks/sec | 102,628 tasks/sec | 1.59x |
| 작업 큐 Enqueue 처리량 | 시간 초과 (5/5회) | 1,766,475 ops/sec | 해소됨 |
| 작업 큐 Dequeue 처리량 | 시간 초과 (5/5회) | 1,653,526 ops/sec | 해소됨 |

---

## 테스트 환경

### 기준 플랫폼

- **CPU**: Apple M1 (8코어, arm64)
- **RAM**: 8 GB
- **OS**: macOS 27.2.1
- **컴파일러**: Apple clang version 21.0.0 (`Release`, `-O3`)
- **빌드 옵션**: `-DMESSAGING_BUILD_BENCHMARKS=ON -DMESSAGING_USE_LOCAL_SYSTEMS=ON -DKCENON_NETWORK_NO_TLS=ON`

---

## 벤치마크 실행 명령

```bash
# 벤치마크가 활성화된 out-of-tree Release 빌드 구성
cmake -S . -B build_release -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DMESSAGING_BUILD_BENCHMARKS=ON \
  -DMESSAGING_BUILD_TESTS=ON \
  -DMESSAGING_USE_LOCAL_SYSTEMS=ON \
  -DKCENON_NETWORK_NO_TLS=ON
cmake --build build_release -j

# CI performance-regression 대상 바이너리
./build_release/test/benchmarks/bench_message_creation
./build_release/test/benchmarks/bench_message_queue
./build_release/test/benchmarks/bench_topic_router

# Task 워커 및 큐 벤치마크
./build_release/test/benchmarks/bench_worker_throughput
./build_release/test/benchmarks/bench_task_queue
```

---

## 회귀 탐지

`.github/workflows/performance-regression.yml` 워크플로는 `bench_message_creation`, `bench_message_queue`, `bench_topic_router`를 `main`과 5회 반복 비교하여 10% 회귀 임계값을 검사합니다.

---

## 이력 데이터

성능 이력은 CI 아티팩트, 로컬 A/B 비교 스냅샷 및 아래 릴리스 항목에 기록됩니다.

---

## Tier 0-4 / `thread_system` P0-P3 (`1e025c97`) 통합 재측정

최신 Tier 0-4 `main` 체크아웃(`common_system` `31978e90`, `thread_system` P0-P3 `1e025c97`, `logger_system` `aa67751e`, `container_system` `6d315e3e`, `database_system` `720ddf57`, `monitoring_system` `d6a8a073`, `network_system` `6cfb13a4`)을 대상으로 Apple M1 (8코어 `arm64`, 8 GB RAM, macOS 27.2.1, Apple Clang 21.0.0, Release `-O3 -DNDEBUG`) 환경에서 out-of-tree로 재검증한 결과입니다.

### Tier 0-4 통합 요약

- `standalone_backend` (`src/impl/backends/standalone_backend.cpp`)는 `kcenon::thread::thread_pool` 위에서 `kcenon::thread::thread_worker` 인스턴스를 생성하며 `thread_system` P0-P3 (`1e025c97`: TLS 블록 job-ID 할당, 지연 `enqueue_time_` 진단 게이팅, 지연 `cancellation_token` 할당, 배치 드레인, 바운드 스피너, 비례 배치 웨이크업)를 자동 상속합니다. 또한 `executor_job_wrapper`가 `std::promise<void>`를 직접 내장해 디스패치당 `std::shared_ptr<std::promise<void>>` 힙 할당을 제거했습니다.
- `task_pool_worker`, `delayed_task_worker`, `scheduler_worker`는 `kcenon::thread::thread_base`를 상속하여 락프리 원자적 `wake_interval_rep_`와 빠른 연속 실행 경로를 자동으로 상속합니다.
- `topic_router::unsubscribe()` 및 `topic_router::clear()` (`src/impl/core/topic_router.cpp`)는 스레드별 리더 슬롯 2-에포크 드레인(`route()` 경로에서 원자적 RMW 제로, 콜백 재진입 안전)을 사용해 반환 전에 진행 중인 콜백 완료를 펜싱합니다.
- `http_transport`와 `websocket_transport`는 `network_system`이 `KCENON_NETWORK_ENABLE_TLS=OFF`로 빌드될 때 널 파사드 클라이언트를 가드하며, `memory_result_backend::wait_for_result()`는 저장된 실패 메시지를 `messaging_error_category::task_failed`와 함께 보존합니다.

### 메시지 생성 (`bench_message_creation`, 5회 중앙값)

| 메트릭 | 이전 `e8422dd` | Tier 0-4 / P0-P3 이후 (`1e025c97`) | 변화 |
|--------|----------------|-----------------------------------|------|
| 기본 메시지 생성 | 0.105 us (0.000105 ms) | 0.099 us (0.000099 ms) | -5.7% |
| 메타데이터 포함 메시지 | 0.101 us (0.000101 ms) | 0.094 us (0.000094 ms) | -6.9% |
| 전체 메타데이터 포함 메시지 | 0.169 us (0.000169 ms) | 0.161 us (0.000161 ms) | -4.7% |
| 메시지 복사 | 0.026 us (0.000026 ms) | 0.041 us (0.000041 ms) | +57.7% |
| 메시지 생성 처리량 | 12,652,089 ops/sec | 13,561,621 ops/sec | +7.2% |

### 메시지 큐 (`bench_message_queue`, 5회 중앙값)

| 메트릭 | 이전 `e8422dd` | Tier 0-4 / P0-P3 이후 (`1e025c97`) | 변화 |
|--------|----------------|-----------------------------------|------|
| 큐 Enqueue | 0.081 us (0.000081 ms) | 0.076 us (0.000076 ms) | -6.2% |
| 큐 Dequeue | 0.069 us (0.000069 ms) | 0.064 us (0.000064 ms) | -7.2% |
| 우선순위 큐 Enqueue | 0.122 us (0.000122 ms) | 0.113 us (0.000113 ms) | -7.4% |
| 큐 Enqueue 처리량 | 11,762,457 ops/sec | 17,305,155 ops/sec | +47.1% |
| 동시 Enqueue/Dequeue | -- | 12,837,382 ops/sec | -- |

### 토픽 라우터 (`bench_topic_router`, 5회 중앙값)

| 메트릭 | 이전 `e8422dd` | Tier 0-4 / P0-P3 이후 (`1e025c97`) | 변화 |
|--------|----------------|-----------------------------------|------|
| 라우터 구독 | 0.159 us (0.000159 ms) | 0.142 us (0.000142 ms) | -10.7% |
| 단일 구독자 라우팅 | 0.054 us (0.000054 ms) | 0.052 us (0.000052 ms) | -3.7% |
| 와일드카드 라우팅 | 0.094 us (0.000094 ms) | 0.092 us (0.000092 ms) | -2.1% |
| 10명 구독자 라우팅 | 0.061 us (0.000061 ms) | 0.059 us (0.000059 ms) | -3.3% |
| 복합 라우팅 | 0.178 us (0.000178 ms) | 0.170 us (0.000170 ms) | -4.5% |
| 라우터 처리량 | 28,161,740 ops/sec | 25,973,183 ops/sec | -7.8% |

### 워커 풀, 작업 큐 및 결과 백엔드 (`bench_worker_throughput`, `bench_task_queue`, `bench_result_backend`, 5회 중앙값)

| 메트릭 | 이전 `e8422dd` | Tier 0-4 / P0-P3 이후 (`1e025c97`) | 변화 |
|--------|----------------|-----------------------------------|------|
| 핸들러 디스패치 | 23.022 us (0.023022 ms) | 7.343 us (0.007343 ms) | -68.1% (3.14x) |
| 결과 대기 (`Wait For Result`) | 170.645 us (0.170645 ms) | 145.699 us (0.145699 ms) | -14.6% (1.17x) |
| 단일 워커 (빈 태스크) | 883,887 ops/sec | 823,203 ops/sec | -6.9% |
| 워커 확장성 (1w) | 665,282 tasks/sec | 799,592 tasks/sec | +20.2% |
| 워커 확장성 (2w) | 367,685 tasks/sec | 799,171 tasks/sec | +117.4% (2.17x) |
| 워커 확장성 (4w) | 396,180 tasks/sec | 399,597 tasks/sec | +0.9% |
| 워커 확장성 (8w) | 183,939 tasks/sec | 209,168 tasks/sec | +13.7% |
| 혼합 워크로드 전체 | 102,628 tasks/sec | 136,306 tasks/sec | +32.8% |
| 작업 큐 Enqueue 처리량 | 1,766,475 ops/sec | 2,323,173 ops/sec | +31.5% |
| 작업 큐 Dequeue 처리량 | 1,653,526 ops/sec | 2,319,652 ops/sec | +40.3% |

### Standalone 백엔드 Executor (`thread_pool_executor`, 4 워커)

`standalone_backend::get_executor()->execute(std::unique_ptr<IJob>&&)` 및 `thread_system` P0-P3 (`1e025c97`) 종단간 실측:

| 메트릭 | 최적화 전 (`shared_ptr<promise>`, 1회) | 최적화 후 (내장 `promise` + P0-P3, 5회 중앙값) | 속도 향상 |
|--------|----------------------------------------|----------------------------------------------|-----------|
| Executor 왕복 디스패치 (평균, 10k 작업) | 14.435 us (0.014435 ms) | 3.869 us (0.003869 ms) | 3.73x |
| Executor 배치 디스패치 (4w, 50k 작업) | 1,311,308 ops/sec | 3,029,576 ops/sec | 2.31x |

### 검증 상태

- Release (`-O3 -DNDEBUG`, `-DMESSAGING_USE_LOCAL_SYSTEMS=ON`): 활성 CTest `171/171` 통과 (기존 `DISABLED_` 4건 제외, 실패 0건).
- Debug ASan+UBSan (비계측 Homebrew `libgtest.a`용 `ASAN_OPTIONS=detect_container_overflow=0`): 활성 CTest `171/171` 통과 (실패 0건, 새니타이저 경고 0건).
- Debug TSan: 활성 CTest `171/171` 통과 (실패 0건, 데이터 레이스 0건).

---

## 변경 이력

| 날짜 | 버전 | 변경 내용 |
|------|------|-----------|
| 2026-12-20 | 1.1.0 | 이슈 #267, #268, #269 초기 성능 기준선 수립 (`e8422dd`) |
| 2026-12-20 | 1.2.0 | 최신 Tier 0-4 `main` (`thread_system` P0-P3 `1e025c97`) 기준 Release/ASan+UBSan/TSan 스위트 재검증 및 5회 중앙값 갱신, `standalone_backend` 내장 promise 최적화, `topic_router::unsubscribe()` 락프리 리더 슬롯 드레인 추가 |
