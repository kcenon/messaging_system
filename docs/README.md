# Messaging System Documentation

Welcome to the Messaging System documentation! This guide provides comprehensive information for using and understanding the high-performance C++20 distributed messaging framework.

## 📚 Documentation Overview

### User Documentation
| Document | Description |
|----------|-------------|
| [Getting Started](./GETTING_STARTED.md) | Installation guide and first steps with Messaging System |
| [Ecosystem Integration](./ECOSYSTEM.md) | Position in the 14-repository kcenon ecosystem and dependency map |
| [API Reference](./API_REFERENCE.md) | Complete API documentation for all components |
| [Patterns API](./PATTERNS_API.md) | High-level messaging patterns (Pub/Sub, Request-Reply, Event Streaming, Pipeline) |
| [Migration Guide](./MIGRATION_GUIDE.md) | Migration guide from legacy to new architecture |
| [Architecture](./architecture.md) | Technical architecture and system design |
| [System Architecture](./SYSTEM_ARCHITECTURE.md) | Overall system architecture and component interactions |
| [Design Patterns](./DESIGN_PATTERNS.md) | Best practices, patterns, and troubleshooting |

### Operations & Deployment
| Document | Description |
|----------|-------------|
| [Performance](./performance.md) | Benchmarks, metrics, and optimization guide |
| [Deployment Guide](./DEPLOYMENT_GUIDE.md) | Production deployment strategies |
| [Troubleshooting](./TROUBLESHOOTING.md) | Debugging and problem resolution |
| [Build Troubleshooting](./BUILD_TROUBLESHOOTING.md) | Build configuration and troubleshooting |
| [Windows Optimization](./WINDOWS_OPTIMIZATION.md) | Windows CI performance optimization guide |

### Development & Planning
| Document | Description |
|----------|-------------|
| [Developer Guide](./DEVELOPER_GUIDE.md) | Development setup and contribution guidelines |
| [Improvement Plan](./IMPROVEMENT_PLAN.md) | Phase 1-10 implementation plan with Success Criteria (COMPLETED)

## 🚀 Quick Navigation

### For New Users
1. Start with [Getting Started](./GETTING_STARTED.md) for installation and basic usage
2. Review [Architecture](./ARCHITECTURE.md) for system overview
3. Check the [Developer Guide](./DEVELOPER_GUIDE.md) for development setup

### For Developers
1. Study the [API Reference](./API_REFERENCE.md) for detailed component documentation
2. Read [Design Patterns](./DESIGN_PATTERNS.md) for best practices
3. Follow [Developer Guide](./DEVELOPER_GUIDE.md) for contribution guidelines

### For System Administrators
1. Review [Deployment Guide](./DEPLOYMENT_GUIDE.md) for production setup
2. Study [Performance](./PERFORMANCE.md) for optimization strategies
3. Check [Troubleshooting](./TROUBLESHOOTING.md) for operational issues

## 🧩 Component Documentation

The messaging system integrates with the kcenon C++20 ecosystem (see [Ecosystem Integration](./ECOSYSTEM.md) and [kcenon Ecosystem Overview](https://github.com/kcenon/common_system/blob/main/docs/ECOSYSTEM_OVERVIEW.md)):

### Core Infrastructure
- **[Common System](https://github.com/kcenon/common_system)** (Tier 0) - Foundation interfaces (`Result<T>`, `ILogger`, `IExecutor`), DI, resilience
- **[Thread System](https://github.com/kcenon/thread_system)** (Tier 1) - Thread pools, DAG scheduling, lock-free queues
- **[Logger System](https://github.com/kcenon/logger_system)** (Tier 2) - High-performance asynchronous logging
- **[Monitoring System](https://github.com/kcenon/monitoring_system)** (Tier 3) - Real-time metrics and health monitoring

### Data & Communication Modules
- **[Container System](https://github.com/kcenon/container_system)** (Tier 1) - Type-safe containers and serialization
- **[Database System](https://github.com/kcenon/database_system)** (Tier 3) - Multi-backend DAL with built-in connection pooling
- **[Network System](https://github.com/kcenon/network_system)** (Tier 4) - Zero-Asio C++20 networking (TCP/TLS, UDP/DTLS, QUIC, HTTP/1-3, WebSocket, gRPC)

### Application Layer
- **[Sample Applications](../application_layer/samples/SAMPLES_README.md)** - 8 working examples including chat server, IoT monitoring, and microservices orchestrator

### Task Queue System
- **[Task Module Quick Start](./task/QUICK_START.md)** - Get started with distributed task queue in 5 minutes
- **[Task Module Architecture](./task/ARCHITECTURE.md)** - System design and component overview
- **[Task Module API Reference](./task/API_REFERENCE.md)** - Complete API documentation
- **[Task Module Patterns](./task/PATTERNS.md)** - Chain, chord, retry, and scheduling patterns
- **[Task Module Configuration](./task/CONFIGURATION.md)** - Configuration guide and performance tuning
- **[Task Module Troubleshooting](./task/TROUBLESHOOTING.md)** - Common issues and debugging
- **[Task Module Migration](./task/MIGRATION.md)** - Migration from other systems

### Architecture Decision Records (ADR)
- **[ADR Index](./adr/README.md)** - Architecture Decision Records index
- **[ADR-001: Logging Architecture](./adr/001-logging-architecture.md)** - ILogger interface vs logger_system

## 📖 Documentation Standards

All documentation follows these principles:
- **Clear and Concise**: Direct explanations without unnecessary complexity
- **Example-Driven**: Code examples for every major concept
- **Performance-Focused**: Optimization tips throughout
- **Integration-Aware**: Shows how components work together
- **Practical**: Real-world deployment considerations

## 🔄 Documentation Updates

- Documentation is updated with each release
- API changes are reflected immediately
- Performance metrics are re-measured quarterly
- Examples are tested with each build
- Cross-references are validated automatically

## 💬 Feedback

Help us improve the documentation:
- Report issues on [GitHub Issues](https://github.com/kcenon/messaging_system/issues)
- Submit improvements via pull requests
- Ask questions in GitHub Discussions
- Contribute examples and use cases

---

*Last updated: January 2025*