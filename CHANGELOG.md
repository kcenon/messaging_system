# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

> Note: Historical pre-2026 notes are retained in [docs/archive/CHANGELOG.md](docs/archive/CHANGELOG.md).

## [Unreleased]

## [2.0.0-alpha.1] - 2026-12-26

### Changed

- Align `messaging_system` with the unified ecosystem `2.0.0` baseline: add root `VERSION` (`2.0.0-alpha.1`) as SSOT read by `CMakeLists.txt`, update `vcpkg.json` to `version-semver` (`2.0.0-alpha.1`) and remove the stale `openssl` `3.4.1` override, update `Doxyfile` and documentation, and add `.github/workflows/release.yml` pinned to `common_system@ddd690782e53f5a30f47fb80aa7818c6630547cd`.

### Added

- Add `CLAUDE.md`, `docs/performance/BASELINE.kr.md`, and declarative light/dark SVG diagrams in `docs/assets/diagrams/` ([#274](https://github.com/kcenon/messaging_system/issues/274)).
- Add `cron_parser` and `message_serializer` libFuzzer harnesses and diagnostic soak CI workflow with blocking scheduled mode ([#255](https://github.com/kcenon/messaging_system/pull/255), [#257](https://github.com/kcenon/messaging_system/pull/257)).
- Adopt shared interleaved A/B performance regression CI workflow ([#254](https://github.com/kcenon/messaging_system/pull/254)).
- Add standardized `docs/ECOSYSTEM.md` and root `README.kr.md` ([#258](https://github.com/kcenon/messaging_system/pull/258)).

### Changed

- Modernize documentation (`docs/ARCHITECTURE.{md,kr.md}`, `docs/API_REFERENCE.{md,kr.md}`, `docs/BENCHMARKS.{md,kr.md}`, `docs/guides/DEVELOPER_GUIDE.md`, `docs/guides/QUICK_START.md`), fix `Doxyfile` inputs, standardize `*.kr.md` filenames, archive legacy reports into `docs/archive/`, and populate the `docs/README.md` SSOT registry ([#274](https://github.com/kcenon/messaging_system/issues/274)).
- Revalidate Release, ASan+UBSan, and TSan suites (`171/171` tests) against Tier 0-4 baselines and optimize `worker_pool`, `topic_router`, `standalone_backend`, and message hot paths ([#267](https://github.com/kcenon/messaging_system/issues/267), [#268](https://github.com/kcenon/messaging_system/issues/268), [#269](https://github.com/kcenon/messaging_system/issues/269), [#270](https://github.com/kcenon/messaging_system/pull/270)).
- Enforce `scripts/readme_lint.py` landing-page checks and remove static badges and unsourced comparison claims ([#265](https://github.com/kcenon/messaging_system/pull/265)).
- Migrate transports to `network_system` v1.0.0 and `container_system` v1.0.0 and remove direct Asio usage ([#253](https://github.com/kcenon/messaging_system/pull/253)).
- Stop pushing generated Doxygen output to `gh-pages` ([#252](https://github.com/kcenon/messaging_system/pull/252)).
- Align vcpkg configuration with registry baseline and adopt `setup-vcpkg` composite action ([#244](https://github.com/kcenon/messaging_system/pull/244), [#246](https://github.com/kcenon/messaging_system/pull/246)).

### Fixed

- Correct `README.{md,kr.md}` and `docs/ECOSYSTEM.md` dependency metadata (`common_system::ILogger` runtime logging rather than direct `logger_system` dependency; `MESSAGING_ENABLE_MONITORING`; `FetchContent` / `add_subdirectory` consumption) ([#274](https://github.com/kcenon/messaging_system/issues/274)).
- Stabilize `Diagnostic Soak Test` by fixing async worker statistics races in `test_message_bus.cpp`, `MessageTest.MessageAge` clock-skew headroom, `run_soak_loop.sh` error logging, and `soak-config.json` `schema_version: 1` limits ([#259](https://github.com/kcenon/messaging_system/pull/259)).
- Fix broken doc links, platform table, and test/CMake counts in README ([#250](https://github.com/kcenon/messaging_system/issues/250), [#256](https://github.com/kcenon/messaging_system/pull/256)).
