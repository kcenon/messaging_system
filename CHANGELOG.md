# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

> Note: Historical pre-2026 notes are retained in [docs/CHANGELOG.md](docs/CHANGELOG.md).

## [Unreleased]

### Added

- Add `cron_parser` and `message_serializer` libFuzzer harnesses and diagnostic soak CI workflow with blocking scheduled mode ([#255](https://github.com/kcenon/messaging_system/pull/255), [#257](https://github.com/kcenon/messaging_system/pull/257)).
- Adopt shared interleaved A/B performance regression CI workflow ([#254](https://github.com/kcenon/messaging_system/pull/254)).
- Add standardized `docs/ECOSYSTEM.md` and root `README.kr.md` ([#258](https://github.com/kcenon/messaging_system/pull/258)).

### Changed

- Migrate transports to `network_system` v1.0.0 and `container_system` v1.0.0 and remove direct Asio usage ([#253](https://github.com/kcenon/messaging_system/pull/253)).
- Stop pushing generated Doxygen output to `gh-pages` ([#252](https://github.com/kcenon/messaging_system/pull/252)).
- Align vcpkg configuration with registry baseline and adopt `setup-vcpkg` composite action ([#244](https://github.com/kcenon/messaging_system/pull/244), [#246](https://github.com/kcenon/messaging_system/pull/246)).

### Fixed

- Stabilize `Diagnostic Soak Test` by fixing async worker statistics races in `test_message_bus.cpp`, `MessageTest.MessageAge` clock-skew headroom, `run_soak_loop.sh` error logging, and `soak-config.json` `schema_version: 1` limits ([#259](https://github.com/kcenon/messaging_system/pull/259)).
- Fix broken doc links, platform table, and test/CMake counts in README ([#250](https://github.com/kcenon/messaging_system/issues/250), [#256](https://github.com/kcenon/messaging_system/pull/256)).
