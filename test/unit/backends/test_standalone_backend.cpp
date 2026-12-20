#include <kcenon/messaging/backends/standalone_backend.h>
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace kcenon::messaging;
using namespace kcenon::common;

// Test standalone_backend construction
TEST(StandaloneBackendTest, Construction) {
	standalone_backend backend;
	EXPECT_FALSE(backend.is_ready());
}

TEST(StandaloneBackendTest, ConstructionWithThreads) {
	standalone_backend backend(4);
	EXPECT_FALSE(backend.is_ready());
}

// Test initialization
TEST(StandaloneBackendTest, Initialize) {
	standalone_backend backend(2);
	auto result = backend.initialize();

	ASSERT_TRUE(result.is_ok());
	EXPECT_TRUE(backend.is_ready());

	backend.shutdown();
}

TEST(StandaloneBackendTest, DoubleInitialize) {
	standalone_backend backend(2);

	auto result1 = backend.initialize();
	ASSERT_TRUE(result1.is_ok());

	auto result2 = backend.initialize();
	EXPECT_FALSE(result2.is_ok());

	backend.shutdown();
}

// Test shutdown
TEST(StandaloneBackendTest, Shutdown) {
	standalone_backend backend(2);
	backend.initialize();

	auto result = backend.shutdown();
	EXPECT_TRUE(result.is_ok());
	EXPECT_FALSE(backend.is_ready());
}

TEST(StandaloneBackendTest, ShutdownWithoutInitialize) {
	standalone_backend backend(2);
	auto result = backend.shutdown();
	EXPECT_FALSE(result.is_ok());
}

// Test executor
TEST(StandaloneBackendTest, GetExecutor) {
	standalone_backend backend(2);
	backend.initialize();

	auto executor = backend.get_executor();
	ASSERT_NE(executor, nullptr);
	EXPECT_TRUE(executor->is_running());

	backend.shutdown();
}

TEST(StandaloneBackendTest, ExecutorBeforeInitialize) {
	standalone_backend backend(2);
	auto executor = backend.get_executor();
	EXPECT_EQ(executor, nullptr);
}

// Test logger and monitoring (should be nullptr for standalone)
TEST(StandaloneBackendTest, NoLogger) {
	standalone_backend backend(2);
	backend.initialize();

	auto logger = backend.get_logger();
	EXPECT_EQ(logger, nullptr);

	backend.shutdown();
}

TEST(StandaloneBackendTest, NoMonitoring) {
	standalone_backend backend(2);
	backend.initialize();

	auto monitoring = backend.get_monitoring();
	EXPECT_EQ(monitoring, nullptr);

	backend.shutdown();
}

// Test executor functionality
TEST(StandaloneBackendTest, ExecuteJob) {
	standalone_backend backend(2);
	backend.initialize();

	auto executor = backend.get_executor();
	ASSERT_NE(executor, nullptr);

	// Simple job that sets a flag
	std::atomic<bool> job_executed{false};

	class test_job : public kcenon::common::interfaces::IJob {
	public:
		test_job(std::atomic<bool>& flag) : flag_(flag) {}

		VoidResult execute() override {
			flag_.store(true);
			return ok();
		}

		std::string get_name() const override {
			return "test_job";
		}

	private:
		std::atomic<bool>& flag_;
	};

	auto job = std::make_unique<test_job>(job_executed);
	auto result = executor->execute(std::move(job));

	ASSERT_TRUE(result.is_ok());

	// Wait for job to complete
	auto future = std::move(result.unwrap());
	future.wait();

	EXPECT_TRUE(job_executed.load());

	backend.shutdown();
}

// Test destructor cleanup
TEST(StandaloneBackendTest, DestructorCleanup) {
	{
		standalone_backend backend(2);
		backend.initialize();
		EXPECT_TRUE(backend.is_ready());
		// Destructor should clean up
	}
	// No crash = success
	SUCCEED();
}

// Test with zero threads (should default to 1)
TEST(StandaloneBackendTest, ZeroThreads) {
	standalone_backend backend(0);
	auto result = backend.initialize();

	ASSERT_TRUE(result.is_ok());
	EXPECT_TRUE(backend.is_ready());

	auto executor = backend.get_executor();
	ASSERT_NE(executor, nullptr);
	EXPECT_GT(executor->worker_count(), 0);

	backend.shutdown();
}

// Test multiple jobs
TEST(StandaloneBackendTest, MultipleJobs) {
	standalone_backend backend(4);
	backend.initialize();

	auto executor = backend.get_executor();
	ASSERT_NE(executor, nullptr);

	std::atomic<int> counter{0};

	class counter_job : public kcenon::common::interfaces::IJob {
	public:
		counter_job(std::atomic<int>& counter) : counter_(counter) {}

		VoidResult execute() override {
			counter_.fetch_add(1);
			return ok();
		}

		std::string get_name() const override {
			return "counter_job";
		}

	private:
		std::atomic<int>& counter_;
	};

	constexpr int num_jobs = 10;
	std::vector<std::future<void>> futures;

	for (int i = 0; i < num_jobs; ++i) {
		auto job = std::make_unique<counter_job>(counter);
		auto result = executor->execute(std::move(job));
		ASSERT_TRUE(result.is_ok());
		futures.push_back(std::move(result.unwrap()));
	}

	// Wait for all jobs
	for (auto& future : futures) {
		future.wait();
	}

	EXPECT_EQ(counter.load(), num_jobs);

	backend.shutdown();
}

TEST(StandaloneBackendTest, ExecuteNullJobReturnsError) {
	standalone_backend backend(2);
	ASSERT_TRUE(backend.initialize().is_ok());

	auto executor = backend.get_executor();
	ASSERT_NE(executor, nullptr);

	std::unique_ptr<kcenon::common::interfaces::IJob> null_job;
	auto result = executor->execute(std::move(null_job));
	EXPECT_TRUE(result.is_err());

	backend.shutdown();
}

TEST(StandaloneBackendTest, ExecutePropagatesJobErrorAndException) {
	standalone_backend backend(2);
	ASSERT_TRUE(backend.initialize().is_ok());

	auto executor = backend.get_executor();
	ASSERT_NE(executor, nullptr);

	class failing_job final : public kcenon::common::interfaces::IJob {
	public:
		VoidResult execute() override {
			return VoidResult::err(kcenon::common::error_info{-42, "boom error"});
		}
		std::string get_name() const override { return "failing_job"; }
	};

	class throwing_job final : public kcenon::common::interfaces::IJob {
	public:
		VoidResult execute() override {
			throw std::runtime_error("thrown boom");
		}
		std::string get_name() const override { return "throwing_job"; }
	};

	auto fail_res = executor->execute(std::make_unique<failing_job>());
	ASSERT_TRUE(fail_res.is_ok());
	EXPECT_THROW(fail_res.unwrap().get(), std::runtime_error);

	auto throw_res = executor->execute(std::make_unique<throwing_job>());
	ASSERT_TRUE(throw_res.is_ok());
	EXPECT_THROW(throw_res.unwrap().get(), std::runtime_error);

	backend.shutdown();
}

TEST(StandaloneBackendTest, ConcurrentDispatchStress) {
	standalone_backend backend(4);
	ASSERT_TRUE(backend.initialize().is_ok());

	auto executor = backend.get_executor();
	ASSERT_NE(executor, nullptr);

	class add_job final : public kcenon::common::interfaces::IJob {
	public:
		explicit add_job(std::atomic<int>& counter) : counter_(counter) {}
		VoidResult execute() override {
			counter_.fetch_add(1, std::memory_order_relaxed);
			return ok();
		}
		std::string get_name() const override { return "add_job"; }
	private:
		std::atomic<int>& counter_;
	};

	constexpr int num_producers = 4;
	constexpr int jobs_per_producer = 250;
	std::atomic<int> counter{0};
	std::vector<std::thread> producers;
	producers.reserve(num_producers);

	for (int p = 0; p < num_producers; ++p) {
		producers.emplace_back([&executor, &counter]() {
			std::vector<std::future<void>> futs;
			futs.reserve(jobs_per_producer);
			for (int i = 0; i < jobs_per_producer; ++i) {
				auto res = executor->execute(std::make_unique<add_job>(counter));
				ASSERT_TRUE(res.is_ok());
				futs.push_back(std::move(res.unwrap()));
			}
			for (auto& f : futs) {
				f.get();
			}
		});
	}

	for (auto& t : producers) {
		t.join();
	}

	EXPECT_EQ(counter.load(std::memory_order_acquire),
			  num_producers * jobs_per_producer);

	backend.shutdown();
}
