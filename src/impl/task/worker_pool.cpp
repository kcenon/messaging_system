// BSD 3-Clause License
// Copyright (c) 2025, kcenon
// See the LICENSE file in the project root for full license information.

#include <kcenon/messaging/task/worker_pool.h>
#include <kcenon/messaging/task/task_context.h>

#include <kcenon/messaging/error/messaging_error_category.h>

#include <algorithm>
#include <chrono>
#include <format>

namespace kcenon::messaging::task {

// ============================================================================
// task_pool_worker implementation
// ============================================================================

task_pool_worker::task_pool_worker(size_t worker_id, worker_pool& pool)
	: thread_base(std::format("task_worker_{}", worker_id))
	, worker_id_(worker_id)
	, pool_(pool) {
	// Set wake interval to match pool's poll interval
	set_wake_interval(pool_.config_.poll_interval);
}

auto task_pool_worker::should_continue_work() const -> bool {
	// Continue as long as the pool is running and shutdown hasn't been requested
	return pool_.running_.load(std::memory_order_acquire) &&
		   !pool_.shutdown_requested_.load(std::memory_order_acquire);
}

auto task_pool_worker::do_work() -> common::VoidResult {
	// Process one task per do_work call
	pool_.process_one_task();
	return common::ok();
}

worker_pool::worker_pool(
	std::shared_ptr<task_queue> queue,
	std::shared_ptr<result_backend_interface> results,
	worker_config config)
	: config_(std::move(config))
	, queue_(std::move(queue))
	, results_(std::move(results))
	, started_at_ticks_(std::chrono::system_clock::now().time_since_epoch().count()) {
}

worker_pool::~worker_pool() {
	if (running_.load(std::memory_order_acquire)) {
		stop();
	} else {
		stop_deadline_monitor();
	}
}

// ============================================================================
// Handler registration
// ============================================================================

void worker_pool::register_handler(std::shared_ptr<task_handler_interface> handler) {
	if (!handler) {
		return;
	}
	std::lock_guard<std::mutex> lock(handlers_mutex_);
	handlers_[handler->name()] = std::move(handler);
}

void worker_pool::register_handler(const std::string& name, simple_task_handler handler) {
	register_handler(make_handler(name, std::move(handler)));
}

bool worker_pool::unregister_handler(const std::string& name) {
	std::lock_guard<std::mutex> lock(handlers_mutex_);
	return handlers_.erase(name) > 0;
}

bool worker_pool::has_handler(const std::string& name) const {
	std::lock_guard<std::mutex> lock(handlers_mutex_);
	return handlers_.find(name) != handlers_.end();
}

std::vector<std::string> worker_pool::list_handlers() const {
	std::lock_guard<std::mutex> lock(handlers_mutex_);
	std::vector<std::string> names;
	names.reserve(handlers_.size());
	for (const auto& [name, _] : handlers_) {
		names.push_back(name);
	}
	return names;
}

// ============================================================================
// Lifecycle
// ============================================================================

common::VoidResult worker_pool::start() {
	if (running_.load(std::memory_order_acquire)) {
		return common::VoidResult::err(
			make_typed_error_code(messaging_error_category::already_running));
	}

	if (!queue_) {
		return common::VoidResult::err(
			make_typed_error_code(messaging_error_category::queue_stopped));
	}

	if (!results_) {
		return common::VoidResult::err(
			make_typed_error_code(messaging_error_category::backend_not_ready));
	}

	running_.store(true, std::memory_order_seq_cst);
	shutdown_requested_.store(false, std::memory_order_seq_cst);

	// Update statistics
	started_at_ticks_.store(
		std::chrono::system_clock::now().time_since_epoch().count(),
		std::memory_order_relaxed);

	// Start shared deadline monitor before spawning worker threads
	start_deadline_monitor();

	// Create and start worker threads using thread_system
	workers_.reserve(config_.concurrency);
	for (size_t i = 0; i < config_.concurrency; ++i) {
		auto worker = std::make_unique<task_pool_worker>(i, *this);
		auto result = worker->start();
		if (result.is_err()) {
			// Stop already started workers
			for (auto& w : workers_) {
				w->stop();
			}
			workers_.clear();
			running_.store(false, std::memory_order_seq_cst);
			stop_deadline_monitor();
			return common::VoidResult::err(
				make_typed_error_code(messaging_error_category::task_operation_failed));
		}
		workers_.push_back(std::move(worker));
	}

	return common::ok();
}

common::VoidResult worker_pool::stop() {
	if (!running_.exchange(false, std::memory_order_seq_cst)) {
		return common::VoidResult::err(
			make_typed_error_code(messaging_error_category::not_running));
	}

	shutdown_requested_.store(true, std::memory_order_seq_cst);

	// Notify shutdown waiters under shutdown_mutex_
	{
		std::lock_guard<std::mutex> lock(shutdown_mutex_);
		shutdown_cv_.notify_all();
	}

	// Stop all worker threads (thread_system handles joining)
	for (auto& worker : workers_) {
		worker->stop();
	}
	workers_.clear();

	// Stop shared deadline monitor after all workers have exited
	stop_deadline_monitor();

	return common::ok();
}

common::VoidResult worker_pool::shutdown_graceful(std::chrono::milliseconds timeout) {
	if (!running_.load(std::memory_order_seq_cst)) {
		return common::VoidResult::err(
			make_typed_error_code(messaging_error_category::not_running));
	}

	shutdown_requested_.store(true, std::memory_order_seq_cst);

	// Wait for active workers to finish under shutdown_mutex_
	{
		std::unique_lock<std::mutex> lock(shutdown_mutex_);
		auto done_pred = [this]() {
			return active_count_.load(std::memory_order_seq_cst) == 0;
		};

		if (timeout == std::chrono::milliseconds::max()) {
			shutdown_cv_.wait(lock, done_pred);
		} else if (timeout > std::chrono::milliseconds::zero()) {
			const auto now = std::chrono::steady_clock::now();
			const auto max_rem = std::chrono::steady_clock::time_point::max() - now;
			const auto max_ms = std::chrono::duration_cast<std::chrono::milliseconds>(max_rem);
			if (timeout >= max_ms) {
				shutdown_cv_.wait(lock, done_pred);
			} else {
				shutdown_cv_.wait_until(lock, now + timeout, done_pred);
			}
		}
	}

	// Check if we timed out
	const bool timed_out = active_count_.load(std::memory_order_seq_cst) > 0;

	// Stop the pool
	running_.store(false, std::memory_order_seq_cst);
	{
		std::lock_guard<std::mutex> lock(shutdown_mutex_);
		shutdown_cv_.notify_all();
	}

	// Stop all worker threads (thread_system handles joining)
	for (auto& worker : workers_) {
		worker->stop();
	}
	workers_.clear();

	// Stop shared deadline monitor after all workers have exited
	stop_deadline_monitor();

	if (timed_out) {
		return common::VoidResult::err(
			make_typed_error_code(messaging_error_category::task_timeout));
	}

	return common::ok();
}

// ============================================================================
// Status
// ============================================================================

bool worker_pool::is_running() const {
	return running_.load(std::memory_order_acquire);
}

size_t worker_pool::active_workers() const {
	return active_count_.load(std::memory_order_acquire);
}

size_t worker_pool::idle_workers() const {
	size_t active = active_count_.load(std::memory_order_acquire);
	size_t total = workers_.size();
	return total > active ? total - active : 0;
}

size_t worker_pool::total_workers() const {
	return workers_.size();
}

// ============================================================================
// Statistics
// ============================================================================

worker_statistics worker_pool::get_statistics() const {
	worker_statistics stats;
	stats.total_tasks_processed = total_tasks_processed_.load(std::memory_order_relaxed);
	stats.total_tasks_succeeded = total_tasks_succeeded_.load(std::memory_order_relaxed);
	stats.total_tasks_failed = total_tasks_failed_.load(std::memory_order_relaxed);
	stats.total_tasks_retried = total_tasks_retried_.load(std::memory_order_relaxed);
	stats.total_tasks_timed_out = total_tasks_timed_out_.load(std::memory_order_relaxed);
	const auto total_ms = total_execution_time_ms_.load(std::memory_order_relaxed);
	stats.total_execution_time = std::chrono::milliseconds(total_ms);
	if (stats.total_tasks_processed > 0) {
		stats.avg_execution_time = std::chrono::milliseconds(
			total_ms / static_cast<int64_t>(stats.total_tasks_processed));
	}
	stats.started_at = std::chrono::system_clock::time_point(
		std::chrono::system_clock::duration(
			started_at_ticks_.load(std::memory_order_relaxed)));
	const auto last_ticks = last_task_at_ticks_.load(std::memory_order_relaxed);
	if (last_ticks != 0) {
		stats.last_task_at = std::chrono::system_clock::time_point(
			std::chrono::system_clock::duration(last_ticks));
	}
	return stats;
}

void worker_pool::reset_statistics() {
	total_tasks_processed_.store(0, std::memory_order_relaxed);
	total_tasks_succeeded_.store(0, std::memory_order_relaxed);
	total_tasks_failed_.store(0, std::memory_order_relaxed);
	total_tasks_retried_.store(0, std::memory_order_relaxed);
	total_tasks_timed_out_.store(0, std::memory_order_relaxed);
	total_execution_time_ms_.store(0, std::memory_order_relaxed);
	started_at_ticks_.store(
		std::chrono::system_clock::now().time_since_epoch().count(),
		std::memory_order_relaxed);
	last_task_at_ticks_.store(0, std::memory_order_relaxed);
}

// ============================================================================
// Private methods
// ============================================================================

void worker_pool::start_deadline_monitor() {
	std::lock_guard<std::mutex> lock(deadline_mutex_);
	if (deadline_monitor_thread_.joinable()) {
		return;
	}
	monitor_stop_ = false;
	next_monitor_wakeup_ = std::chrono::steady_clock::time_point::max();
	deadline_monitor_thread_ = std::thread(&worker_pool::deadline_monitor_loop, this);
}

void worker_pool::stop_deadline_monitor() {
	std::thread to_join;
	{
		std::lock_guard<std::mutex> lock(deadline_mutex_);
		if (!deadline_monitor_thread_.joinable()) {
			return;
		}
		monitor_stop_ = true;
		to_join = std::move(deadline_monitor_thread_);
	}
	deadline_cv_.notify_all();
	if (to_join.joinable()) {
		to_join.join();
	}
}

void worker_pool::deadline_monitor_loop() {
	std::unique_lock<std::mutex> lock(deadline_mutex_);
	while (!monitor_stop_) {
		const auto now = std::chrono::steady_clock::now();
		auto earliest = std::chrono::steady_clock::time_point::max();

		for (size_t i = 0; i < active_deadlines_.size();) {
			deadline_entry* entry = active_deadlines_[i];
			if (entry->deadline <= now) {
				entry->timed_out.store(true, std::memory_order_release);
				entry->ctx->request_cancellation();
				entry->active = false;
				active_deadlines_[i] = active_deadlines_.back();
				active_deadlines_.pop_back();
			} else {
				if (entry->deadline < earliest) {
					earliest = entry->deadline;
				}
				++i;
			}
		}

		next_monitor_wakeup_ = earliest;
		if (monitor_stop_) {
			break;
		}

		if (earliest == std::chrono::steady_clock::time_point::max()) {
			deadline_cv_.wait(lock);
		} else {
			deadline_cv_.wait_until(lock, earliest);
		}
	}
}

void worker_pool::register_deadline(deadline_entry* entry) {
	bool should_notify = false;
	{
		std::lock_guard<std::mutex> lock(deadline_mutex_);
		active_deadlines_.push_back(entry);
		if (entry->deadline < next_monitor_wakeup_) {
			next_monitor_wakeup_ = entry->deadline;
			should_notify = true;
		}
	}
	if (should_notify) {
		deadline_cv_.notify_one();
	}
}

void worker_pool::unregister_deadline(deadline_entry* entry) {
	std::lock_guard<std::mutex> lock(deadline_mutex_);
	if (!entry->active) {
		return;
	}
	entry->active = false;
	auto it = std::find(active_deadlines_.begin(), active_deadlines_.end(), entry);
	if (it != active_deadlines_.end()) {
		*it = active_deadlines_.back();
		active_deadlines_.pop_back();
	}
}

bool worker_pool::process_one_task() {
	// Try to dequeue a task
	auto result = queue_->dequeue(config_.queues, config_.poll_interval);

	if (result.is_err()) {
		// No task available or error
		return false;
	}

	auto t = result.unwrap();

	auto release_active = [this]() {
		if (active_count_.fetch_sub(1, std::memory_order_seq_cst) == 1 &&
			shutdown_requested_.load(std::memory_order_seq_cst)) {
			std::lock_guard<std::mutex> lock(shutdown_mutex_);
			shutdown_cv_.notify_all();
		}
	};

	// Increment active_count_ before checking shutdown_requested_ to prevent TOCTOU
	active_count_.fetch_add(1, std::memory_order_seq_cst);
	if (shutdown_requested_.load(std::memory_order_seq_cst)) {
		// Re-enqueue the task if shutting down
		queue_->enqueue(std::move(t));
		release_active();
		return false;
	}

	// Find handler once and pass resolved handler to execute_task
	auto handler = find_handler(t.task_name());
	if (!handler) {
		// No handler found, mark task as failed (store error before state)
		t.set_state(task_state::failed);
		t.set_error("No handler registered for task: " + t.task_name());
		results_->store_error(t.task_id(), t.error_message());
		results_->store_state(t.task_id(), task_state::failed);
		release_active();
		return true;  // Task was processed (even though it failed)
	}

	// Create task context
	task_context ctx(t, t.attempt_count() + 1);

	// Set subtask spawner
	ctx.set_subtask_spawner([this](task subtask) -> common::Result<std::string> {
		return queue_->enqueue(std::move(subtask));
	});

	// Execute the task directly on this worker thread
	const auto start_time = std::chrono::steady_clock::now();
	const auto started_sys = std::chrono::system_clock::now();
	t.set_state(task_state::running);
	t.set_started_at(started_sys);
	results_->store_state(t.task_id(), task_state::running);

	auto exec_result = execute_task(t, ctx, handler);
	const auto end_time = std::chrono::steady_clock::now();
	const auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(
		end_time - start_time);
	const auto completed_sys = std::chrono::system_clock::now();

	if (exec_result.is_ok()) {
		// Task succeeded
		t.set_state(task_state::succeeded);
		t.set_completed_at(completed_sys);

		// Store result BEFORE state to prevent race condition in wait_for_result
		// (wait_for_result checks state first, then result - if state is set first,
		// another thread may wake up and find no result yet)
		if (t.has_result()) {
			results_->store_result(t.task_id(), t.result());
		}
		results_->store_state(t.task_id(), task_state::succeeded);

		handler->on_success(t, t.has_result() ? t.result() : container_module::value_container{});
		record_task_completed(true, duration, completed_sys);
	} else {
		// Task failed - set state before checking retry eligibility
		auto error = exec_result.error();
		t.set_state(task_state::failed);

		if (t.should_retry()) {
			// Retry the task
			t.increment_attempt();
			t.set_state(task_state::retrying);
			handler->on_retry(t, t.attempt_count());
			results_->store_state(t.task_id(), task_state::retrying);

			// Calculate retry delay
			auto retry_delay = t.get_next_retry_delay();
			auto eta = completed_sys + retry_delay;
			t.config().eta = eta;

			queue_->enqueue(std::move(t));
			record_task_retried();
		} else {
			// Mark as failed permanently (store error before state)
			t.set_state(task_state::failed);
			t.set_error(error.message);
			t.set_completed_at(completed_sys);
			results_->store_error(t.task_id(), error.message);
			results_->store_state(t.task_id(), task_state::failed);

			handler->on_failure(t, error.message);
			record_task_completed(false, duration, completed_sys);
		}
	}

	// Mark as idle and notify shutdown waiter only when shutting down
	release_active();
	return true;
}

common::VoidResult worker_pool::execute_task(
	task& t,
	task_context& ctx,
	const std::shared_ptr<task_handler_interface>& handler) {
	if (!handler) {
		return common::VoidResult::err(
			make_typed_error_code(messaging_error_category::task_handler_not_found));
	}

	// Check for cancellation before execution
	if (ctx.is_cancelled()) {
		t.set_state(task_state::cancelled);
		results_->store_state(t.task_id(), task_state::cancelled);
		return common::VoidResult::err(
			make_typed_error_code(messaging_error_category::task_cancelled));
	}

	const auto timeout = t.config().timeout;
	if (timeout <= std::chrono::milliseconds::zero()) {
		ctx.request_cancellation();
		record_task_timed_out();
		return common::VoidResult::err(
			make_typed_error_code(messaging_error_category::task_timeout));
	}

	deadline_entry entry;
	const auto now = std::chrono::steady_clock::now();
	const auto max_rem = std::chrono::steady_clock::time_point::max() - now;
	const auto max_ms = std::chrono::duration_cast<std::chrono::milliseconds>(max_rem);
	const bool monitor_deadline = (timeout < max_ms);

	if (monitor_deadline) {
		entry.deadline = now + timeout;
		entry.ctx = &ctx;
		entry.timed_out.store(false, std::memory_order_relaxed);
		entry.active = true;
		register_deadline(&entry);
	}

	struct deadline_guard {
		worker_pool* pool;
		deadline_entry* entry;
		bool active;
		~deadline_guard() {
			if (active) {
				pool->unregister_deadline(entry);
			}
		}
	} guard{this, &entry, monitor_deadline};

	std::optional<common::Result<container_module::value_container>> result_opt;
	bool threw = false;
	try {
		result_opt.emplace(handler->execute(t, ctx));
	} catch (...) {
		threw = true;
	}

	if (monitor_deadline) {
		unregister_deadline(&entry);
		guard.active = false;
		if (entry.timed_out.load(std::memory_order_acquire)) {
			record_task_timed_out();
			return common::VoidResult::err(
				make_typed_error_code(messaging_error_category::task_timeout));
		}
	}

	if (threw || !result_opt.has_value()) {
		return common::VoidResult::err(
			make_typed_error_code(messaging_error_category::task_failed));
	}

	auto& result = *result_opt;
	if (result.is_err()) {
		return common::VoidResult(result.error());
	}

	// Store the result in the task
	auto result_value = result.unwrap();
	t.set_result(std::make_shared<container_module::value_container>(std::move(result_value)));

	// Update progress in result backend
	results_->store_progress(t.task_id(), ctx.progress(), "");

	return common::ok();
}

std::shared_ptr<task_handler_interface> worker_pool::find_handler(
	const std::string& task_name) const {
	std::lock_guard<std::mutex> lock(handlers_mutex_);
	auto it = handlers_.find(task_name);
	if (it != handlers_.end()) {
		return it->second;
	}
	return nullptr;
}

void worker_pool::record_task_completed(
	bool success,
	std::chrono::milliseconds duration,
	std::chrono::system_clock::time_point completed_at) {
	total_tasks_processed_.fetch_add(1, std::memory_order_relaxed);
	if (success) {
		total_tasks_succeeded_.fetch_add(1, std::memory_order_relaxed);
	} else {
		total_tasks_failed_.fetch_add(1, std::memory_order_relaxed);
	}
	total_execution_time_ms_.fetch_add(duration.count(), std::memory_order_relaxed);
	last_task_at_ticks_.store(
		completed_at.time_since_epoch().count(),
		std::memory_order_relaxed);
}

void worker_pool::record_task_retried() {
	total_tasks_retried_.fetch_add(1, std::memory_order_relaxed);
}

void worker_pool::record_task_timed_out() {
	total_tasks_timed_out_.fetch_add(1, std::memory_order_relaxed);
}

}  // namespace kcenon::messaging::task
