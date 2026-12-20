// BSD 3-Clause License
// Copyright (c) 2025, kcenon
// See the LICENSE file in the project root for full license information.

#include "kcenon/messaging/task/task_queue.h"

#include <kcenon/messaging/error/messaging_error_category.h>
#include <kcenon/common/logging/log_functions.h>

#include <algorithm>

namespace kcenon::messaging::task {

// ============================================================================
// delayed_task_worker implementation
// ============================================================================

delayed_task_worker::delayed_task_worker(task_queue& parent,
										 std::chrono::milliseconds poll_interval)
	: thread_base("delayed_task_worker"), parent_(parent) {
	set_wake_interval(poll_interval);
}

void delayed_task_worker::notify_new_task() {
	{
		std::lock_guard<std::mutex> lock(cv_mutex_);
		notified_.store(true);
	}
	cv_.notify_one();
}

bool delayed_task_worker::should_continue_work() const {
	// Return false when stopped to allow graceful shutdown
	if (parent_.stopped_.load()) {
		return false;
	}
	// Always return true otherwise to ensure thread_base's wait_for returns
	// immediately and delegates waiting to do_work()'s cv_.wait_for, which
	// can be properly notified by notify_new_task()
	return true;
}

common::VoidResult delayed_task_worker::do_work() {
	// Process any ready delayed tasks
	parent_.process_delayed_tasks();

	// Calculate wait time
	auto wait_time = parent_.get_next_delayed_wait_time();

	// Wait for notification or timeout
	{
		std::unique_lock<std::mutex> lock(cv_mutex_);
		if (!parent_.stopped_.load()) {
			cv_.wait_for(lock, wait_time, [this]() {
				return notified_.load() || parent_.stopped_.load();
			});
			notified_.store(false);
		}
	}

	return common::ok();
}

// ============================================================================
// Constructor / Destructor
// ============================================================================

task_queue::task_queue(task_queue_config config) : config_(std::move(config)) {
}

task_queue::~task_queue() {
	stop();
}

task_queue::task_queue(task_queue&& other) noexcept
	: config_(std::move(other.config_)),
	  queues_(std::move(other.queues_)),
	  delayed_queue_(std::move(other.delayed_queue_)),
	  cancelled_tasks_(std::move(other.cancelled_tasks_)),
	  tag_to_tasks_(std::move(other.tag_to_tasks_)),
	  running_(other.running_.load()),
	  stopped_(other.stopped_.load()),
	  delayed_worker_(std::move(other.delayed_worker_)),
	  enqueue_seq_(0) {
	// Note: task_registry_ removed in Issue #192
	other.running_.store(false);
	other.stopped_.store(true);
}

task_queue& task_queue::operator=(task_queue&& other) noexcept {
	if (this != &other) {
		stop();

		config_ = std::move(other.config_);
		queues_ = std::move(other.queues_);
		delayed_queue_ = std::move(other.delayed_queue_);
		cancelled_tasks_ = std::move(other.cancelled_tasks_);
		tag_to_tasks_ = std::move(other.tag_to_tasks_);
		running_.store(other.running_.load());
		stopped_.store(other.stopped_.load());
		delayed_worker_ = std::move(other.delayed_worker_);
		enqueue_seq_ = 0;
		// Note: task_registry_ removed in Issue #192

		other.running_.store(false);
		other.stopped_.store(true);
	}
	return *this;
}

// ============================================================================
// Lifecycle
// ============================================================================

common::VoidResult task_queue::start() {
	if (running_.load()) {
		return common::VoidResult::err(
			make_typed_error_code(messaging_error_category::already_running));
	}

	stopped_.store(false);
	running_.store(true);

	if (config_.enable_delayed_queue) {
		delayed_worker_ =
			std::make_unique<delayed_task_worker>(*this, config_.delayed_poll_interval);
		auto result = delayed_worker_->start();
		if (result.is_err()) {
			running_.store(false);
			stopped_.store(true);
			delayed_worker_.reset();
			return common::VoidResult::err(
				make_typed_error_code(messaging_error_category::task_operation_failed));
		}
	}

	common::logging::log_info("Task queue started");
	return common::ok();
}

void task_queue::stop() {
	if (!running_.load()) {
		return;
	}

	{
		std::lock_guard<std::mutex> lock(dequeue_mutex_);
		stopped_.store(true);
		running_.store(false);
	}

	// Wake up any waiting dequeue operations
	dequeue_cv_.notify_all();

	// Clear queues (task_priority_queue doesn't need explicit stop - Issue #192)
	{
		std::lock_guard<std::mutex> lock(queues_mutex_);
		queues_.clear();
	}

	// Stop delayed worker using thread_system's lifecycle management
	if (delayed_worker_) {
		delayed_worker_->notify_new_task();  // Wake up to check stopped_ flag
		delayed_worker_->stop();
		delayed_worker_.reset();
	}

	common::logging::log_info("Task queue stopped");
}

bool task_queue::is_running() const {
	return running_.load() && !stopped_.load();
}

// ============================================================================
// Enqueue operations
// ============================================================================

common::Result<std::string> task_queue::enqueue(task t) {
	if (!is_running()) {
		return common::Result<std::string>::err(
			make_typed_error_code(messaging_error_category::not_running));
	}

	const std::string task_id = t.task_id();
	const std::string queue_name = t.config().queue_name;

	// Check if task should be delayed
	if (t.config().eta.has_value()) {
		auto now = std::chrono::system_clock::now();
		auto eta = t.config().eta.value();
		if (eta > now) {
			// Add to delayed queue
			// Note: Capture eta before std::move to avoid undefined behavior
			{
				std::lock_guard<std::mutex> lock(delayed_mutex_);
				delayed_queue_.push({std::move(t), eta});
			}
			// Notify delayed worker about new task
			if (delayed_worker_) {
				delayed_worker_->notify_new_task();
			}

			if (common::logging::is_enabled(common::interfaces::log_level::trace)) {
				common::logging::log_trace("Task " + task_id + " added to delayed queue");
			}
			return common::ok(task_id);
		}
	}

	// Register task tags for tag-based cancellation
	register_task_tags(t);

	// Set task state to queued
	t.set_state(task_state::queued);

	// Ensure queue exists and enqueue task under a single lock acquisition
	bool stopped_while_enqueuing = false;
	{
		std::lock_guard<std::mutex> lock(queues_mutex_);
		if (!is_running()) {
			stopped_while_enqueuing = true;
		} else {
			auto& q = queues_[queue_name];
			if (!q) {
				q = std::make_unique<task_priority_queue>();
				if (common::logging::is_enabled(common::interfaces::log_level::trace)) {
					common::logging::log_trace("Created queue: " + queue_name);
				}
			}
			q->push(std::move(t));
		}
	}

	if (stopped_while_enqueuing) {
		unregister_task_tags(task_id, t.config().tags);
		return common::Result<std::string>::err(
			make_typed_error_code(messaging_error_category::not_running));
	}

	// Advance sequence counter and wake one waiting consumer immediately
	{
		std::lock_guard<std::mutex> lock(dequeue_mutex_);
		++enqueue_seq_;
	}
	dequeue_cv_.notify_one();

	if (common::logging::is_enabled(common::interfaces::log_level::trace)) {
		common::logging::log_trace("Task " + task_id + " enqueued to " + queue_name);
	}
	return common::ok(task_id);
}

common::Result<std::vector<std::string>> task_queue::enqueue_bulk(
	std::vector<task> tasks) {
	std::vector<std::string> task_ids;
	task_ids.reserve(tasks.size());

	for (auto& t : tasks) {
		auto result = enqueue(std::move(t));
		if (result.is_ok()) {
			task_ids.push_back(result.unwrap());
		}
	}

	return common::ok(std::move(task_ids));
}

// ============================================================================
// Dequeue operations
// ============================================================================

std::optional<task> task_queue::try_pop_from_queues(
	const std::vector<std::string>& queue_names) {
	std::optional<task> popped;
	std::vector<std::pair<std::string, std::vector<std::string>>> cancelled_items;

	{
		std::lock_guard<std::mutex> lock(queues_mutex_);
		for (const auto& queue_name : queue_names) {
			auto it = queues_.find(queue_name);
			if (it == queues_.end()) {
				continue;
			}
			while (auto maybe_task = it->second->try_pop()) {
				task t = std::move(*maybe_task);
				if (is_task_cancelled(t.task_id())) {
					cancelled_items.emplace_back(t.task_id(), std::move(t.config().tags));
					continue;
				}
				popped = std::move(t);
				break;
			}
			if (popped.has_value()) {
				break;
			}
		}
	}

	for (const auto& [tid, tags] : cancelled_items) {
		unregister_task_tags(tid, tags);
	}

	if (popped.has_value()) {
		popped->set_state(task_state::running);
		popped->set_started_at(std::chrono::system_clock::now());
		if (common::logging::is_enabled(common::interfaces::log_level::trace)) {
			common::logging::log_trace("Task " + popped->task_id() + " dequeued from " +
									   popped->config().queue_name);
		}
	}

	return popped;
}

common::Result<task> task_queue::dequeue(
	const std::vector<std::string>& queue_names,
	std::chrono::milliseconds timeout) {

	if (!is_running()) {
		return common::Result<task>::err(
			make_typed_error_code(messaging_error_category::not_running));
	}

	if (queue_names.empty()) {
		return common::Result<task>::err(
			make_typed_error_code(messaging_error_category::queue_empty));
	}

	if (timeout <= std::chrono::milliseconds::zero()) {
		return try_dequeue(queue_names);
	}

	bool infinite = (timeout == std::chrono::milliseconds::max());
	auto deadline = std::chrono::steady_clock::time_point::max();
	if (!infinite) {
		const auto now = std::chrono::steady_clock::now();
		const auto max_remaining = std::chrono::steady_clock::time_point::max() - now;
		const auto max_ms = std::chrono::duration_cast<std::chrono::milliseconds>(max_remaining);
		if (timeout >= max_ms) {
			infinite = true;
		} else {
			deadline = now + timeout;
		}
	}

	while (is_running()) {
		uint64_t observed_seq = 0;
		{
			std::lock_guard<std::mutex> lock(dequeue_mutex_);
			observed_seq = enqueue_seq_;
		}

		if (auto maybe_task = try_pop_from_queues(queue_names); maybe_task.has_value()) {
			return common::ok(std::move(*maybe_task));
		}

		std::unique_lock<std::mutex> lock(dequeue_mutex_);
		auto wake_pred = [this, observed_seq]() {
			return !is_running() || enqueue_seq_ != observed_seq;
		};

		if (infinite) {
			dequeue_cv_.wait(lock, wake_pred);
		} else {
			if (!dequeue_cv_.wait_until(lock, deadline, wake_pred)) {
				lock.unlock();
				if (auto maybe_task = try_pop_from_queues(queue_names); maybe_task.has_value()) {
					return common::ok(std::move(*maybe_task));
				}
				break;
			}
		}
	}

	return common::Result<task>::err(
		make_typed_error_code(messaging_error_category::queue_empty));
}

common::Result<task> task_queue::try_dequeue(
	const std::vector<std::string>& queue_names) {
	if (!is_running()) {
		return common::Result<task>::err(
			make_typed_error_code(messaging_error_category::not_running));
	}

	if (queue_names.empty()) {
		return common::Result<task>::err(
			make_typed_error_code(messaging_error_category::queue_empty));
	}

	if (auto maybe_task = try_pop_from_queues(queue_names); maybe_task.has_value()) {
		return common::ok(std::move(*maybe_task));
	}

	return common::Result<task>::err(
		make_typed_error_code(messaging_error_category::queue_empty));
}

// ============================================================================
// Cancellation
// ============================================================================

common::VoidResult task_queue::cancel(const std::string& task_id) {
	{
		std::lock_guard<std::mutex> lock(cancelled_mutex_);
		cancelled_tasks_.insert(task_id);
	}

	// Note: Task state will be checked during dequeue (Issue #192)
	// No need for task_registry_ lookup since we store tasks directly

	if (common::logging::is_enabled(common::interfaces::log_level::trace)) {
		common::logging::log_trace("Task " + task_id + " cancelled");
	}
	return common::ok();
}

common::VoidResult task_queue::cancel_by_tag(const std::string& tag) {
	std::vector<std::string> task_ids;

	{
		std::lock_guard<std::mutex> lock(tags_mutex_);
		auto it = tag_to_tasks_.find(tag);
		if (it != tag_to_tasks_.end()) {
			task_ids.assign(it->second.begin(), it->second.end());
		}
	}

	for (const auto& task_id : task_ids) {
		cancel(task_id);
	}

	if (common::logging::is_enabled(common::interfaces::log_level::trace)) {
		common::logging::log_trace("Cancelled " + std::to_string(task_ids.size()) +
								   " tasks with tag: " + tag);
	}
	return common::ok();
}

// ============================================================================
// Query operations
// ============================================================================

common::Result<task> task_queue::get_task(const std::string& task_id) const {
	// Note (Issue #192): With the composition-based design, tasks are stored
	// directly in priority queues which don't support random access by ID.
	// This function now returns task_not_found for queued tasks.
	// Consider using dequeue() to retrieve tasks instead.

	// Check if task is in cancelled set (we know about it)
	{
		std::lock_guard<std::mutex> lock(cancelled_mutex_);
		if (cancelled_tasks_.find(task_id) != cancelled_tasks_.end()) {
			// Task was cancelled but we can't retrieve its full state
			return common::Result<task>::err(
				make_typed_error_code(messaging_error_category::task_cancelled));
		}
	}

	return common::Result<task>::err(
		make_typed_error_code(messaging_error_category::task_not_found));
}

size_t task_queue::queue_size(const std::string& queue_name) const {
	std::lock_guard<std::mutex> lock(queues_mutex_);
	auto it = queues_.find(queue_name);
	if (it == queues_.end()) {
		return 0;
	}
	return it->second->size();
}

size_t task_queue::total_size() const {
	std::lock_guard<std::mutex> lock(queues_mutex_);
	size_t total = 0;
	for (const auto& [name, queue] : queues_) {
		total += queue->size();
	}
	return total;
}

size_t task_queue::delayed_size() const {
	std::lock_guard<std::mutex> lock(delayed_mutex_);
	return delayed_queue_.size();
}

std::vector<std::string> task_queue::list_queues() const {
	std::lock_guard<std::mutex> lock(queues_mutex_);
	std::vector<std::string> names;
	names.reserve(queues_.size());
	for (const auto& [name, queue] : queues_) {
		names.push_back(name);
	}
	return names;
}

bool task_queue::has_queue(const std::string& queue_name) const {
	std::lock_guard<std::mutex> lock(queues_mutex_);
	return queues_.find(queue_name) != queues_.end();
}

// ============================================================================
// Internal helpers
// ============================================================================

void task_queue::ensure_queue_exists(const std::string& queue_name) {
	std::lock_guard<std::mutex> lock(queues_mutex_);
	if (queues_.find(queue_name) == queues_.end()) {
		// Create task priority queue directly (no message_queue - Issue #192)
		queues_[queue_name] = std::make_unique<task_priority_queue>();
		if (common::logging::is_enabled(common::interfaces::log_level::trace)) {
			common::logging::log_trace("Created queue: " + queue_name);
		}
	}
}

void task_queue::process_delayed_tasks() {
	auto now = std::chrono::system_clock::now();
	std::vector<task> ready_tasks;

	{
		std::lock_guard<std::mutex> lock(delayed_mutex_);
		while (!delayed_queue_.empty()) {
			const auto& top = delayed_queue_.top();
			if (top.eta <= now) {
				ready_tasks.push_back(std::move(const_cast<delayed_task&>(top).t));
				delayed_queue_.pop();
			} else {
				break;
			}
		}
	}

	// Enqueue ready tasks
	for (auto& t : ready_tasks) {
		// Clear ETA to prevent re-adding to delayed queue
		t.config().eta = std::nullopt;
		auto result = enqueue(std::move(t));
		if (!result.is_ok()) {
			common::logging::log_warning("Failed to enqueue delayed task: " +
										 std::string(result.error().message));
		}
	}
}

std::chrono::milliseconds task_queue::get_next_delayed_wait_time() const {
	std::lock_guard<std::mutex> lock(delayed_mutex_);

	if (delayed_queue_.empty()) {
		return config_.delayed_poll_interval;
	}

	auto now = std::chrono::system_clock::now();
	auto next_eta = delayed_queue_.top().eta;

	if (next_eta <= now) {
		return std::chrono::milliseconds::zero();
	}

	auto until_eta =
		std::chrono::duration_cast<std::chrono::milliseconds>(next_eta - now);
	return std::min(config_.delayed_poll_interval, until_eta);
}

bool task_queue::is_task_cancelled(const std::string& task_id) const {
	std::lock_guard<std::mutex> lock(cancelled_mutex_);
	return cancelled_tasks_.find(task_id) != cancelled_tasks_.end();
}

void task_queue::register_task_tags(const task& t) {
	// Register tags for tag-based cancellation (Issue #192)
	// No longer store full task in registry - tasks are in priority queues
	const auto& tags = t.config().tags;
	if (!tags.empty()) {
		const std::string& task_id = t.task_id();
		std::lock_guard<std::mutex> lock(tags_mutex_);
		for (const auto& tag : tags) {
			tag_to_tasks_[tag].insert(task_id);
		}
	}
}

void task_queue::unregister_task_tags(const std::string& task_id,
									  const std::vector<std::string>& tags) {
	// Remove from tag mappings
	if (!tags.empty()) {
		std::lock_guard<std::mutex> lock(tags_mutex_);
		for (const auto& tag : tags) {
			auto it = tag_to_tasks_.find(tag);
			if (it != tag_to_tasks_.end()) {
				it->second.erase(task_id);
				if (it->second.empty()) {
					tag_to_tasks_.erase(it);
				}
			}
		}
	}

	// Remove from cancelled set
	{
		std::lock_guard<std::mutex> lock(cancelled_mutex_);
		cancelled_tasks_.erase(task_id);
	}
}

}  // namespace kcenon::messaging::task
