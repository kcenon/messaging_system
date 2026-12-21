---
doc_id: "MSG-GUID-032"
doc_title: "Messaging System 문서"
doc_version: "2.0.0"
doc_date: "2026-12-21"
doc_status: "Released"
project: "messaging_system"
category: "GUID"
---

# Messaging System 문서

> **Language:** [English](README.md) | **한국어**

`messaging_system`의 전체 활성 문서 인덱스입니다(영문 정본 SSOT 레지스트리는 [docs/README.md](README.md) 참조).

전체 활성 문서: **47**개

---

## 시작하기

| 문서 | 설명 |
|------|------|
| [빠른 시작](guides/QUICK_START.md) | 빌드, CMake 연동 및 첫 Pub/Sub 애플리케이션 |
| [개발자 가이드](guides/DEVELOPER_GUIDE.md) | 개발 환경 설정, 구조 및 코딩 표준 |
| [마이그레이션 가이드](guides/MIGRATION_GUIDE.md) | 네임스페이스, 에러 코드(`-700`~`-799`) 및 API 업그레이드 |
| [배포 가이드](guides/DEPLOYMENT_GUIDE.md) | 운영 환경 배포 및 구성 가이드 |
| [FAQ](guides/FAQ.md) | 자주 묻는 질문 |
| [빌드 문제 해결](guides/BUILD_TROUBLESHOOTING.md) | CMake 및 의존성 빌드 문제 해결 |
| [문제 해결](guides/TROUBLESHOOTING.md) | 디버깅 및 런타임 문제 해결 |

---

## 핵심 문서

| 문서 | 설명 |
|------|------|
| [아키텍처](ARCHITECTURE.kr.md) | 계층 아키텍처, 라우터, 백엔드 및 전송 설계 |
| [API 레퍼런스](API_REFERENCE.kr.md) | `kcenon::messaging::*` 공개 클래스, 패턴 및 에러 코드 |
| [메시지 브로커 가이드](core/MESSAGE_BROKER.md) | `message_broker`, 콘텐츠 필터, 변환 파이프라인 및 DLQ |
| [주요 기능](FEATURES.kr.md) | 기능 개요 및 메시징 패턴 |
| [패턴 API 레퍼런스](advanced/PATTERNS_API.md) | Pub/Sub, Request/Reply, Event Streaming, Pipeline 상세 API |
| [설계 패턴](advanced/DESIGN_PATTERNS.md) | 시스템에 적용된 설계 패턴 및 아키텍처 결정 |
| [에코시스템 통합](ECOSYSTEM.md) | 14개 저장소 kcenon 에코시스템 내 위치 및 의존성 매트릭스 |
| [통합 가이드](integration/README.md) | `UnifiedBootstrapper`, 이벤트 브리지 및 모니터링 통합 |

---

## 성능 및 품질

| 문서 | 설명 |
|------|------|
| [성능 기준선](performance/BASELINE.kr.md) | 실측 5회 중앙값 기준선(`v1.2.0`) 및 CTest 검증 현황 |
| [벤치마크](BENCHMARKS.kr.md) | 재현 가능한 벤치마크 스위트 및 측정 결과 |
| [성능 가이드](performance/PERFORMANCE.md) | 성능 튜닝 및 최적화 기법 |
| [프로덕션 품질](PRODUCTION_QUALITY.kr.md) | 품질 보증 및 테스트 기준 |
| [프로젝트 구조](PROJECT_STRUCTURE.kr.md) | 디렉터리 레이아웃 및 모듈 경계 |
| [기여 가이드](contributing/CONTRIBUTING.md) | Pull Request 및 기여 절차 |
| [README 정책](contributing/README_POLICY.md) | 루트 README 작성 및 린트 정책 |

---

## Task 큐 시스템

| 문서 | 설명 |
|------|------|
| [빠른 시작](task/QUICK_START.kr.md) | 5분 만에 Task 모듈 시작하기 |
| [아키텍처](task/ARCHITECTURE.kr.md) | 시스템 설계, 워커 풀 및 재시도 라이프사이클 |
| [API 레퍼런스](task/API_REFERENCE.kr.md) | Task 모듈 전체 API 문서 |
| [워크플로우 패턴](task/PATTERNS.kr.md) | Chain, Chord, 재시도, 스케줄링 패턴 |
| [설정 가이드](task/CONFIGURATION.kr.md) | 설정 및 성능 튜닝 |
| [문제 해결](task/TROUBLESHOOTING.kr.md) | 일반적인 문제와 디버깅 |
| [마이그레이션](task/MIGRATION.kr.md) | 다른 시스템에서 마이그레이션 |

---

## 아키텍처 결정 기록 (ADR) & 보관 문서

| 문서 | 설명 |
|------|------|
| [ADR 인덱스](adr/README.md) | ADR 목록 및 작성 템플릿 |
| [ADR-001: 로깅 아키텍처](adr/001-logging-architecture.kr.md) | `common_system::ILogger` 인터페이스 vs `logger_system` |
| [루트 변경 이력](../CHANGELOG.md) | 최신 변경 이력 (`[Unreleased]`) |
| [2026 이전 변경 이력 (보관)](archive/CHANGELOG.kr.md) | 과거 버전별 변경 사항 보관본 |

---

## 관련 링크

- [GitHub 저장소](https://github.com/kcenon/messaging_system)
- [이슈 트래커](https://github.com/kcenon/messaging_system/issues)
- [에이전트 가이드](../CLAUDE.md)
