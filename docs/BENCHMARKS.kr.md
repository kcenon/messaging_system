---
doc_id: "MSG-PERF-003"
doc_title: "Messaging System 성능 벤치마크"
doc_version: "1.2.0"
doc_date: "2026-12-20"
doc_status: "Released"
project: "messaging_system"
category: "PERF"
---

# Messaging System 성능 벤치마크

> **Language:** [English](BENCHMARKS.md) | **한국어**

**기준선 버전**: 1.2.0 (`f8fc2cd`, `#267-#269`)
**최종 수정일**: 2026-12-20

---

## 요약

이 문서는 `messaging_system`의 재현 가능한 벤치마크 스위트와 5회 실행 중앙값 실측 결과를 요약합니다(전체 최적화 전/후 비교 및 Tier 0-4 재검증 상세 표는 [성능 기준선](performance/BASELINE.kr.md) 참조).

**기준 플랫폼**: Apple M1 (8코어, `arm64`), 8 GB RAM, macOS 27.2.1, Apple Clang 21.0.0 (`Release`, `-O3 -DNDEBUG`)

**주요 실측 수치 (5회 중앙값, `BASELINE.kr.md` v1.2.0)**:
- **메시지 생성**: `0.099 us` (처리량 `13.56M ops/sec`)
- **큐 Enqueue / Dequeue**: `0.076 us` / `0.064 us` (Enqueue 처리량 `17.31M ops/sec`)
- **토픽 라우팅**: 단일 구독자 `0.052 us`, 와일드카드 `0.092 us` (라우터 처리량 `25.97M ops/sec`)
- **핸들러 디스패치**: `7.343 us` (이전 기준선 대비 `3.14x` 개선)
- **작업 큐**: Enqueue/Dequeue `2.32M ops/sec`
- **단일 워커 (빈 태스크)**: `823K ops/sec` (`823,203 ops/sec`)
- **Executor 왕복 디스패치 (4w, 10k 작업)**: `3.869 us` (배치 처리량 `3.03M ops/sec`)

---

## 목차

1. [핵심 성능 요약](#핵심-성능-요약)
2. [메시지 생성 벤치마크](#메시지-생성-벤치마크)
3. [큐 성능](#큐-성능)
4. [토픽 라우터 성능](#토픽-라우터-성능)
5. [Task 모듈 및 백엔드 Executor 성능](#task-모듈-및-백엔드-executor-성능)
6. [벤치마크 실행 방법](#벤치마크-실행-방법)
7. [지속적 성능 모니터링](#지속적-성능-모니터링)
8. [기능 비교](#기능-비교)

---

## 핵심 성능 요약

최신 Tier 0-4 `main` 체크아웃(`thread_system` P0-P3 `1e025c97`, `container_system` `6d315e3e`, `network_system` `6cfb13a4`)과 `-DMESSAGING_BUILD_BENCHMARKS=ON -DMESSAGING_USE_LOCAL_SYSTEMS=ON` 옵션으로 측정했습니다.

| 컴포넌트 | 작업 | 5회 중앙값 | 대상 바이너리 |
|----------|------|------------|---------------|
| **Message** | 기본 생성 | `0.099 us` (`13,561,621 ops/sec`) | `bench_message_creation` |
| **Message Queue** | Enqueue | `0.076 us` (`17,305,155 ops/sec`) | `bench_message_queue` |
| **Message Queue** | Dequeue | `0.064 us` | `bench_message_queue` |
| **Topic Router** | 단일 구독자 라우팅 | `0.052 us` (`25,973,183 ops/sec`) | `bench_topic_router` |
| **Topic Router** | 와일드카드 라우팅 (`*`, `#`) | `0.092 us` | `bench_topic_router` |
| **Task Worker** | 핸들러 디스패치 | `7.343 us` (1w 빈 태스크 `823,203 ops/sec`) | `bench_worker_throughput` |
| **Task Queue** | Enqueue / Dequeue | `2,323,173` / `2,319,652 ops/sec` | `bench_task_queue` |
| **Standalone Backend** | Executor 왕복 (4w) | `3.869 us` (배치 `3,029,576 ops/sec`) | `standalone_backend` |

---

## 메시지 생성 벤치마크

`bench_message_creation` (5회 중앙값):

| 메트릭 | 이전 (`e8422dd`) | 현재 (`1e025c97` Tier 0-4) | 변화 |
|--------|------------------|----------------------------|------|
| 기본 메시지 생성 | `0.105 us` | `0.099 us` (`0.000099 ms`) | -5.7% |
| 메타데이터 포함 메시지 | `0.101 us` | `0.094 us` (`0.000094 ms`) | -6.9% |
| 전체 메타데이터 포함 메시지 | `0.169 us` | `0.161 us` (`0.000161 ms`) | -4.7% |
| 메시지 복사 | `0.026 us` | `0.041 us` (`0.000041 ms`) | +57.7% |
| 메시지 생성 처리량 | `12,652,089 ops/sec` | `13,561,621 ops/sec` | +7.2% |

---

## 큐 성능

`bench_message_queue` (5회 중앙값):

| 메트릭 | 이전 (`e8422dd`) | 현재 (`1e025c97` Tier 0-4) | 변화 |
|--------|------------------|----------------------------|------|
| 큐 Enqueue | `0.081 us` | `0.076 us` (`0.000076 ms`) | -6.2% |
| 큐 Dequeue | `0.069 us` | `0.064 us` (`0.000064 ms`) | -7.2% |
| 우선순위 큐 Enqueue | `0.122 us` | `0.113 us` (`0.000113 ms`) | -7.4% |
| 큐 Enqueue 처리량 | `11,762,457 ops/sec` | `17,305,155 ops/sec` | +47.1% |
| 동시 Enqueue/Dequeue | -- | `12,837,382 ops/sec` | -- |

---

## 토픽 라우터 성능

`bench_topic_router` (5회 중앙값):

| 메트릭 | 이전 (`e8422dd`) | 현재 (`1e025c97` Tier 0-4) | 변화 |
|--------|------------------|----------------------------|------|
| 라우터 구독 | `0.159 us` | `0.142 us` (`0.000142 ms`) | -10.7% |
| 단일 구독자 라우팅 | `0.054 us` | `0.052 us` (`0.000052 ms`) | -3.7% |
| 와일드카드 라우팅 | `0.094 us` | `0.092 us` (`0.000092 ms`) | -2.1% |
| 10명 구독자 라우팅 | `0.061 us` | `0.059 us` (`0.000059 ms`) | -3.3% |
| 복합 라우팅 | `0.178 us` | `0.170 us` (`0.000170 ms`) | -4.5% |
| 라우터 처리량 | `28,161,740 ops/sec` | `25,973,183 ops/sec` | -7.8% |

---

## Task 모듈 및 백엔드 Executor 성능

`bench_worker_throughput`, `bench_task_queue`, `bench_result_backend` (5회 중앙값):

| 메트릭 | 이전 (`e8422dd`) | 현재 (`1e025c97` Tier 0-4) | 변화 |
|--------|------------------|----------------------------|------|
| 핸들러 디스패치 | `23.022 us` | `7.343 us` (`0.007343 ms`) | -68.1% (`3.14x`) |
| 결과 대기 (`Wait For Result`) | `170.645 us` | `145.699 us` (`0.145699 ms`) | -14.6% (`1.17x`) |
| 단일 워커 (빈 태스크) | `883,887 ops/sec` | `823,203 ops/sec` | -6.9% |
| 워커 확장성 (1w) | `665,282 tasks/sec` | `799,592 tasks/sec` | +20.2% |
| 워커 확장성 (2w) | `367,685 tasks/sec` | `799,171 tasks/sec` | +117.4% (`2.17x`) |
| 워커 확장성 (4w) | `396,180 tasks/sec` | `399,597 tasks/sec` | +0.9% |
| 워커 확장성 (8w) | `183,939 tasks/sec` | `209,168 tasks/sec` | +13.7% |
| 혼합 워크로드 전체 | `102,628 tasks/sec` | `136,306 tasks/sec` | +32.8% |
| 작업 큐 Enqueue 처리량 | `1,766,475 ops/sec` | `2,323,173 ops/sec` | +31.5% |
| 작업 큐 Dequeue 처리량 | `1,653,526 ops/sec` | `2,319,652 ops/sec` | +40.3% |

### Standalone 백엔드 Executor (`thread_pool_executor`, 4 워커)

| 메트릭 | 최적화 전 (`shared_ptr<promise>`) | 현재 (내장 `promise` + P0-P3) | 속도 향상 |
|--------|-----------------------------------|-------------------------------|-----------|
| Executor 왕복 디스패치 (평균, 10k 작업) | `14.435 us` | `3.869 us` (`0.003869 ms`) | `3.73x` |
| Executor 배치 디스패치 (4w, 50k 작업) | `1,311,308 ops/sec` | `3,029,576 ops/sec` | `2.31x` |

### 검증 상태

활성 CTest `171/171` 케이스가 Release (`-O3 -DNDEBUG`), Debug ASan+UBSan, Debug TSan에서 모두 통과했습니다 (기존 `DISABLED_` 4건 제외, 실패 0건).

---

## 벤치마크 실행 방법

```bash
cmake -S . -B build_release -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DMESSAGING_BUILD_BENCHMARKS=ON \
  -DMESSAGING_BUILD_TESTS=ON \
  -DMESSAGING_USE_LOCAL_SYSTEMS=ON \
  -DKCENON_NETWORK_ENABLE_TLS=OFF
cmake --build build_release --parallel

# 핵심 메시징 벤치마크
./build_release/test/benchmarks/bench_message_creation
./build_release/test/benchmarks/bench_message_queue
./build_release/test/benchmarks/bench_topic_router
./build_release/test/benchmarks/bench_pub_sub_throughput
./build_release/test/benchmarks/bench_request_reply_latency

# Task 모듈 벤치마크
./build_release/test/benchmarks/bench_task_queue
./build_release/test/benchmarks/bench_worker_throughput
./build_release/test/benchmarks/bench_result_backend
./build_release/test/benchmarks/bench_scheduler
```

---

## 지속적 성능 모니터링

[Performance Regression 워크플로](../.github/workflows/performance-regression.yml)는 `bench_message_creation`, `bench_message_queue`, `bench_topic_router`를 `main`과 5회 반복 교차(A/B) 비교하여 10% 회귀 임계값을 검사합니다.

전체 최적화 이력과 원시 변화량은 [성능 기준선](performance/BASELINE.kr.md)을 참조하세요.

---

## 기능 비교

| 기능 | `messaging_system` | RabbitMQ | Kafka | Redis |
|------|--------------------|----------|-------|-------|
| **인프로세스(In-Process)** | 예 | 아니오 | 아니오 | 아니오 |
| **영속성(Persistence)** | 선택 | 예 | 예 | 선택 |
| **클러스터링(Clustering)** | 아니오 | 예 | 예 | 예 |

> 참고: 외부 메시지 브로커와의 직접 벤치마크 비교는 이 저장소에서 수행하지 않으므로 지연 시간/처리량 비교 행은 포함하지 않습니다. `messaging_system`은 단일 프로세스 내 C++20 메시징과 작업 실행에 초점을 맞춥니다.

---

## 관련 문서

- [성능 기준선](performance/BASELINE.kr.md)
- [아키텍처](ARCHITECTURE.kr.md)
- [프로덕션 품질](PRODUCTION_QUALITY.kr.md)
