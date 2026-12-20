// BSD 3-Clause License
// Copyright (c) 2025, kcenon
// See the LICENSE file in the project root for full license information.

#include <kcenon/messaging/core/message_broker.h>

#include <kcenon/common/error/error_codes.h>
#include <kcenon/common/logging/log_functions.h>
#include <kcenon/messaging/error/messaging_error_category.h>

#include <algorithm>
#include <array>
#include <deque>
#include <mutex>
#include <regex>
#include <shared_mutex>
#include <unordered_map>

namespace kcenon::messaging {

// =============================================================================
// Internal Route Data
// =============================================================================

struct internal_route {
	std::string route_id;
	std::string topic_pattern;
	int priority = 5;
	std::atomic<bool> active{true};
	std::atomic<uint64_t> messages_processed{0};
	message_handler handler;
	uint64_t subscription_id = 0;

	route_info to_route_info() const {
		return route_info{
			route_id,
			topic_pattern,
			priority,
			active.load(std::memory_order_acquire),
			messages_processed.load(std::memory_order_relaxed)
		};
	}
};

// =============================================================================
// Internal Content Route Data
// =============================================================================

struct internal_content_route {
	std::string route_id;
	content_filter filter;
	message_handler handler;
	int priority = 0;
	std::atomic<bool> active{true};
	std::atomic<uint64_t> messages_processed{0};

	content_route to_content_route() const {
		return content_route{
			route_id,
			filter,
			handler,
			priority,
			active.load(std::memory_order_acquire),
			messages_processed.load(std::memory_order_relaxed)
		};
	}
};

using content_route_snapshot =
	std::shared_ptr<const std::vector<std::shared_ptr<internal_content_route>>>;

// =============================================================================
// Internal Transformer Data
// =============================================================================

struct internal_transformer {
	std::string transformer_id;
	transform_stage stage = transform_stage::pre_routing;
	transformer transform_fn;
	int order = 0;
	std::atomic<bool> active{true};
	std::atomic<uint64_t> messages_processed{0};
	std::atomic<uint64_t> failures{0};

	transformer_config to_config() const {
		return transformer_config{
			transformer_id,
			stage,
			transform_fn,
			order,
			active.load(std::memory_order_acquire),
			messages_processed.load(std::memory_order_relaxed),
			failures.load(std::memory_order_relaxed)
		};
	}
};

using transformer_snapshot =
	std::shared_ptr<const std::vector<std::shared_ptr<internal_transformer>>>;

// =============================================================================
// Message Broker Implementation (PIMPL)
// =============================================================================

class message_broker_impl {
public:
	explicit message_broker_impl(broker_config config)
		: config_(std::move(config))
		, router_(std::make_unique<topic_router>())
		, running_(false)
		, last_reset_ticks_(
			  std::chrono::steady_clock::now().time_since_epoch().count()) {
	}

	~message_broker_impl() {
		if (running_.load()) {
			stop();
		}
	}

	// =========================================================================
	// Lifecycle
	// =========================================================================

	common::VoidResult start() {
		if (running_.load()) {
			common::logging::log_warning("Message broker start called but already running");
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::already_running));
		}

		common::logging::log_info("Starting message broker");
		running_.store(true);
		common::logging::log_info("Message broker started successfully");
		return common::ok();
	}

	common::VoidResult stop() {
		if (!running_.load()) {
			common::logging::log_debug("Message broker stop called but not running");
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::not_running));
		}

		common::logging::log_info("Stopping message broker");
		running_.store(false);
		common::logging::log_info("Message broker stopped successfully");
		return common::ok();
	}

	bool is_running() const {
		return running_.load();
	}

	// =========================================================================
	// Route Management
	// =========================================================================

	common::VoidResult add_route(const std::string& route_id,
								 const std::string& topic_pattern,
								 message_handler handler,
								 int priority) {
		if (route_id.empty()) {
			common::logging::log_error("Add route failed: route_id is empty");
			return common::error_info(
				common::error::codes::common_errors::invalid_argument,
				"Route ID cannot be empty"
			);
		}

		if (topic_pattern.empty()) {
			common::logging::log_error("Add route failed: topic_pattern is empty");
			return common::error_info(
				common::error::codes::common_errors::invalid_argument,
				"Topic pattern cannot be empty"
			);
		}

		if (!handler) {
			common::logging::log_error("Add route failed: handler is null");
			return common::error_info(
				common::error::codes::common_errors::invalid_argument,
				"Handler cannot be null"
			);
		}

		if (priority < 0 || priority > 10) {
			common::logging::log_error("Add route failed: invalid priority " +
				std::to_string(priority));
			return common::error_info(
				common::error::codes::common_errors::invalid_argument,
				"Priority must be between 0 and 10"
			);
		}

		std::unique_lock lock(mutex_);

		// Check for duplicate route
		if (routes_.find(route_id) != routes_.end()) {
			common::logging::log_error("Add route failed: duplicate route_id " + route_id);
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::duplicate_subscription));
		}

		// Check max routes limit
		if (routes_.size() >= config_.max_routes) {
			common::logging::log_error("Add route failed: max routes limit reached");
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::queue_full));
		}

		// Create internal route
		auto route = std::make_shared<internal_route>();
		route->route_id = route_id;
		route->topic_pattern = topic_pattern;
		route->priority = priority;
		route->active.store(true, std::memory_order_relaxed);
		route->messages_processed.store(0, std::memory_order_relaxed);
		route->handler = std::move(handler);

		// Subscribe to topic router with direct weak_ptr handle (avoids mutex + lookup per message)
		auto sub_result = router_->subscribe(
			topic_pattern,
			[weak_route = std::weak_ptr<internal_route>(route)](const message& msg) {
				return handle_route_message(weak_route, msg);
			},
			nullptr,
			priority
		);

		if (!sub_result.is_ok()) {
			common::logging::log_error("Add route failed: subscription error - " +
				sub_result.error().message);
			return common::Result<std::monostate>(sub_result.error());
		}

		route->subscription_id = sub_result.unwrap();
		routes_[route_id] = std::move(route);

		if (config_.enable_statistics) {
			update_active_routes_count();
		}

		common::logging::log_debug("Route added, id: " + route_id +
			", pattern: " + topic_pattern + ", priority: " + std::to_string(priority));

		return common::ok();
	}

	common::VoidResult remove_route(const std::string& route_id) {
		std::unique_lock lock(mutex_);

		auto it = routes_.find(route_id);
		if (it == routes_.end()) {
			common::logging::log_warning("Remove route failed: route not found " + route_id);
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::route_not_found));
		}

		it->second->active.store(false, std::memory_order_release);

		// Unsubscribe from topic router
		auto unsub_result = router_->unsubscribe(it->second->subscription_id);
		if (!unsub_result.is_ok()) {
			common::logging::log_warning("Failed to unsubscribe route " + route_id +
				": " + unsub_result.error().message);
		}

		routes_.erase(it);

		if (config_.enable_statistics) {
			update_active_routes_count();
		}

		common::logging::log_debug("Route removed, id: " + route_id);
		return common::ok();
	}

	common::VoidResult enable_route(const std::string& route_id) {
		std::unique_lock lock(mutex_);

		auto it = routes_.find(route_id);
		if (it == routes_.end()) {
			common::logging::log_warning("Enable route failed: route not found " + route_id);
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::route_not_found));
		}

		auto& route = it->second;
		if (route->active.load(std::memory_order_acquire)) {
			common::logging::log_debug("Route already active: " + route_id);
			return common::ok();
		}

		// Re-subscribe to topic router
		auto sub_result = router_->subscribe(
			route->topic_pattern,
			[weak_route = std::weak_ptr<internal_route>(route)](const message& msg) {
				return handle_route_message(weak_route, msg);
			},
			nullptr,
			route->priority
		);

		if (!sub_result.is_ok()) {
			common::logging::log_error("Enable route failed: subscription error - " +
				sub_result.error().message);
			return common::Result<std::monostate>(sub_result.error());
		}

		route->subscription_id = sub_result.unwrap();
		route->active.store(true, std::memory_order_release);

		if (config_.enable_statistics) {
			update_active_routes_count();
		}

		common::logging::log_debug("Route enabled, id: " + route_id);
		return common::ok();
	}

	common::VoidResult disable_route(const std::string& route_id) {
		std::unique_lock lock(mutex_);

		auto it = routes_.find(route_id);
		if (it == routes_.end()) {
			common::logging::log_warning("Disable route failed: route not found " + route_id);
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::route_not_found));
		}

		auto& route = it->second;
		if (!route->active.load(std::memory_order_acquire)) {
			common::logging::log_debug("Route already disabled: " + route_id);
			return common::ok();
		}

		route->active.store(false, std::memory_order_release);

		// Unsubscribe from topic router
		auto unsub_result = router_->unsubscribe(route->subscription_id);
		if (!unsub_result.is_ok()) {
			common::logging::log_warning("Failed to unsubscribe route " + route_id +
				": " + unsub_result.error().message);
		}

		route->subscription_id = 0;

		if (config_.enable_statistics) {
			update_active_routes_count();
		}

		common::logging::log_debug("Route disabled, id: " + route_id);
		return common::ok();
	}

	bool has_route(const std::string& route_id) const {
		std::shared_lock lock(mutex_);
		return routes_.find(route_id) != routes_.end();
	}

	common::Result<route_info> get_route(const std::string& route_id) const {
		std::shared_lock lock(mutex_);

		auto it = routes_.find(route_id);
		if (it == routes_.end()) {
			return common::Result<route_info>::err(make_typed_error_code(messaging_error_category::route_not_found));
		}

		return common::ok(it->second->to_route_info());
	}

	std::vector<route_info> get_routes() const {
		std::shared_lock lock(mutex_);

		std::vector<route_info> result;
		result.reserve(routes_.size());

		for (const auto& [id, route] : routes_) {
			result.push_back(route->to_route_info());
		}

		return result;
	}

	size_t route_count() const {
		std::shared_lock lock(mutex_);
		return routes_.size();
	}

	void clear_routes() {
		std::unique_lock lock(mutex_);

		for (const auto& [id, route] : routes_) {
			if (route->active.load(std::memory_order_acquire) && route->subscription_id != 0) {
				route->active.store(false, std::memory_order_release);
				router_->unsubscribe(route->subscription_id);
			}
		}

		routes_.clear();
		router_->clear();

		if (config_.enable_statistics) {
			active_routes_.store(0, std::memory_order_relaxed);
		}

		common::logging::log_debug("All routes cleared");
	}

	// =========================================================================
	// Message Routing
	// =========================================================================

	common::VoidResult route(const message& msg) {
		if (!running_.load()) {
			common::logging::log_debug("Route rejected: broker not running");
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::broker_not_started));
		}

		if (config_.enable_trace_logging &&
			common::logging::is_enabled(common::interfaces::log_level::trace)) {
			common::logging::log_trace("Routing message, topic: " + msg.metadata().topic +
				", id: " + msg.metadata().id);
		}

		if (config_.enable_statistics) {
			messages_routed_.fetch_add(1, std::memory_order_relaxed);
		}

		auto result = router_->route(msg);

		if (result.is_ok()) {
			if (config_.enable_statistics) {
				messages_delivered_.fetch_add(1, std::memory_order_relaxed);
			}
		} else {
			// Check if it was a "no subscribers" error vs actual failure
			if (result.error().code == common::error::codes::common_errors::not_found) {
				if (config_.enable_statistics) {
					messages_unrouted_.fetch_add(1, std::memory_order_relaxed);
				}
				if (config_.enable_trace_logging &&
					common::logging::is_enabled(common::interfaces::log_level::trace)) {
					common::logging::log_trace("No routes for topic: " + msg.metadata().topic);
				}
			} else {
				if (config_.enable_statistics) {
					messages_failed_.fetch_add(1, std::memory_order_relaxed);
				}
				common::logging::log_warning("Route failed for topic: " + msg.metadata().topic +
					", error: " + result.error().message);
			}
		}

		return result;
	}

	// =========================================================================
	// Statistics
	// =========================================================================

	broker_statistics get_statistics() const {
		broker_statistics stats;
		stats.messages_routed = messages_routed_.load(std::memory_order_relaxed);
		stats.messages_delivered = messages_delivered_.load(std::memory_order_relaxed);
		stats.messages_failed = messages_failed_.load(std::memory_order_relaxed);
		stats.messages_unrouted = messages_unrouted_.load(std::memory_order_relaxed);
		stats.active_routes = active_routes_.load(std::memory_order_relaxed);
		stats.last_reset = std::chrono::steady_clock::time_point(
			std::chrono::steady_clock::duration(
				last_reset_ticks_.load(std::memory_order_relaxed)));
		return stats;
	}

	void reset_statistics() {
		messages_routed_.store(0, std::memory_order_relaxed);
		messages_delivered_.store(0, std::memory_order_relaxed);
		messages_failed_.store(0, std::memory_order_relaxed);
		messages_unrouted_.store(0, std::memory_order_relaxed);
		last_reset_ticks_.store(
			std::chrono::steady_clock::now().time_since_epoch().count(),
			std::memory_order_relaxed);

		// Reset per-route statistics
		std::shared_lock lock(mutex_);
		for (auto& [id, route] : routes_) {
			route->messages_processed.store(0, std::memory_order_relaxed);
		}

		common::logging::log_debug("Statistics reset");
	}

	// =========================================================================
	// Dead Letter Queue Operations
	// =========================================================================

	common::VoidResult configure_dlq(dlq_config config) {
		std::unique_lock lock(dlq_mutex_);
		dlq_config_ = std::move(config);
		common::logging::log_info("DLQ configured, max_size: " +
			std::to_string(dlq_config_->max_size) +
			", retention: " + std::to_string(dlq_config_->retention_period.count()) + "s");
		return common::ok();
	}

	common::VoidResult move_to_dlq(const message& msg, const std::string& reason) {
		std::unique_lock lock(dlq_mutex_);

		if (!dlq_config_) {
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::dlq_not_configured));
		}

		// Check if DLQ is full
		if (dlq_entries_.size() >= dlq_config_->max_size) {
			// Notify callback if registered
			if (dlq_full_callback_) {
				lock.unlock();
				dlq_full_callback_(dlq_config_->max_size);
				lock.lock();
			}

			switch (dlq_config_->on_full) {
				case dlq_policy::drop_oldest:
					if (!dlq_entries_.empty()) {
						dlq_entries_.pop_front();
						dlq_total_purged_.fetch_add(1);
						common::logging::log_debug("DLQ full, dropped oldest message");
					}
					break;
				case dlq_policy::drop_newest:
					common::logging::log_warning("DLQ full, rejecting new message: " +
						msg.metadata().id);
					return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::dlq_full));
				case dlq_policy::block:
					common::logging::log_warning("DLQ full, blocking not implemented yet");
					return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::dlq_full));
			}
		}

		// Create DLQ entry
		dlq_entry entry;
		entry.original_message = msg;
		entry.failure_reason = reason;
		entry.failed_at = std::chrono::system_clock::now();
		entry.retry_count = 0;

		dlq_entries_.push_back(entry);
		dlq_total_received_.fetch_add(1);

		common::logging::log_debug("Message moved to DLQ, id: " + msg.metadata().id +
			", reason: " + reason);

		// Notify callback if registered
		if (dlq_message_callback_) {
			lock.unlock();
			dlq_message_callback_(entry);
		}

		return common::ok();
	}

	std::vector<dlq_entry> get_dlq_messages(std::size_t limit) const {
		std::shared_lock lock(dlq_mutex_);

		std::vector<dlq_entry> result;
		std::size_t count = (limit == 0) ? dlq_entries_.size()
			: std::min(limit, dlq_entries_.size());
		result.reserve(count);

		for (std::size_t i = 0; i < count; ++i) {
			result.push_back(dlq_entries_[i]);
		}

		return result;
	}

	std::size_t get_dlq_size() const {
		std::shared_lock lock(dlq_mutex_);
		return dlq_entries_.size();
	}

	common::VoidResult replay_dlq_message(const std::string& message_id) {
		if (!running_.load()) {
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::broker_not_started));
		}

		dlq_entry entry_to_replay;
		bool found = false;

		{
			std::unique_lock lock(dlq_mutex_);

			for (auto it = dlq_entries_.begin(); it != dlq_entries_.end(); ++it) {
				if (it->original_message.metadata().id == message_id) {
					entry_to_replay = *it;
					dlq_entries_.erase(it);
					found = true;
					break;
				}
			}
		}

		if (!found) {
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::dlq_message_not_found));
		}

		// Try to route the message again
		auto result = route(entry_to_replay.original_message);

		if (result.is_ok()) {
			dlq_total_replayed_.fetch_add(1);
			common::logging::log_debug("DLQ message replayed successfully, id: " + message_id);
			return common::ok();
		}

		// If replay failed, put back in DLQ with updated retry count
		{
			std::unique_lock lock(dlq_mutex_);
			entry_to_replay.retry_count++;
			entry_to_replay.last_error = result.error().message;
			dlq_entries_.push_back(entry_to_replay);
		}

		return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::dlq_replay_failed));
	}

	std::size_t replay_all_dlq_messages() {
		if (!running_.load()) {
			return 0;
		}

		std::vector<dlq_entry> entries_to_replay;

		{
			std::unique_lock lock(dlq_mutex_);
			entries_to_replay.reserve(dlq_entries_.size());
			while (!dlq_entries_.empty()) {
				entries_to_replay.push_back(std::move(dlq_entries_.front()));
				dlq_entries_.pop_front();
			}
		}

		std::size_t success_count = 0;
		std::vector<dlq_entry> failed_entries;

		for (auto& entry : entries_to_replay) {
			auto result = route(entry.original_message);

			if (result.is_ok()) {
				success_count++;
				dlq_total_replayed_.fetch_add(1);
			} else {
				entry.retry_count++;
				entry.last_error = result.error().message;
				failed_entries.push_back(std::move(entry));
			}
		}

		// Put failed entries back
		if (!failed_entries.empty()) {
			std::unique_lock lock(dlq_mutex_);
			for (auto& entry : failed_entries) {
				dlq_entries_.push_back(std::move(entry));
			}
		}

		common::logging::log_info("DLQ replay complete, success: " +
			std::to_string(success_count) +
			", failed: " + std::to_string(failed_entries.size()));

		return success_count;
	}

	std::size_t purge_dlq() {
		std::unique_lock lock(dlq_mutex_);
		std::size_t purged = dlq_entries_.size();
		dlq_entries_.clear();
		dlq_total_purged_.fetch_add(purged);
		common::logging::log_info("DLQ purged, count: " + std::to_string(purged));
		return purged;
	}

	std::size_t purge_dlq_older_than(std::chrono::seconds age) {
		std::unique_lock lock(dlq_mutex_);
		auto threshold = std::chrono::system_clock::now() - age;
		std::size_t purged = 0;

		auto it = dlq_entries_.begin();
		while (it != dlq_entries_.end()) {
			if (it->failed_at <= threshold) {
				it = dlq_entries_.erase(it);
				purged++;
			} else {
				++it;
			}
		}

		dlq_total_purged_.fetch_add(purged);
		common::logging::log_debug("DLQ purged old entries, count: " + std::to_string(purged));
		return purged;
	}

	dlq_statistics get_dlq_statistics() const {
		std::shared_lock lock(dlq_mutex_);

		dlq_statistics stats;
		stats.current_size = dlq_entries_.size();
		stats.total_received = dlq_total_received_.load();
		stats.total_replayed = dlq_total_replayed_.load();
		stats.total_purged = dlq_total_purged_.load();

		if (!dlq_entries_.empty()) {
			stats.oldest_entry = dlq_entries_.front().failed_at;
		}

		// Count failure reasons
		for (const auto& entry : dlq_entries_) {
			stats.failure_reasons[entry.failure_reason]++;
		}

		return stats;
	}

	void on_dlq_message(dlq_message_callback callback) {
		std::unique_lock lock(dlq_mutex_);
		dlq_message_callback_ = std::move(callback);
	}

	void on_dlq_full(dlq_full_callback callback) {
		std::unique_lock lock(dlq_mutex_);
		dlq_full_callback_ = std::move(callback);
	}

	bool is_dlq_configured() const {
		std::shared_lock lock(dlq_mutex_);
		return dlq_config_.has_value();
	}

	// =========================================================================
	// Content-Based Routing Operations
	// =========================================================================

	common::VoidResult add_content_route(const std::string& route_id,
										 content_filter filter,
										 message_handler handler,
										 int priority) {
		if (route_id.empty()) {
			common::logging::log_error("Add content route failed: route_id is empty");
			return common::error_info(
				common::error::codes::common_errors::invalid_argument,
				"Content route ID cannot be empty"
			);
		}

		if (!filter) {
			common::logging::log_error("Add content route failed: filter is null");
			return common::error_info(
				common::error::codes::common_errors::invalid_argument,
				"Content filter cannot be null"
			);
		}

		if (!handler) {
			common::logging::log_error("Add content route failed: handler is null");
			return common::error_info(
				common::error::codes::common_errors::invalid_argument,
				"Handler cannot be null"
			);
		}

		std::unique_lock lock(content_routes_mutex_);

		// Check for duplicate route
		if (content_routes_.find(route_id) != content_routes_.end()) {
			common::logging::log_error("Add content route failed: duplicate route_id " + route_id);
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::duplicate_subscription));
		}

		// Check max routes limit
		if (content_routes_.size() >= config_.max_routes) {
			common::logging::log_error("Add content route failed: max routes limit reached");
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::queue_full));
		}

		// Create internal content route
		auto route = std::make_shared<internal_content_route>();
		route->route_id = route_id;
		route->filter = std::move(filter);
		route->handler = std::move(handler);
		route->priority = priority;
		route->active.store(true, std::memory_order_relaxed);
		route->messages_processed.store(0, std::memory_order_relaxed);

		content_routes_[route_id] = std::move(route);
		rebuild_content_route_snapshot_locked();

		common::logging::log_debug("Content route added, id: " + route_id +
			", priority: " + std::to_string(priority));

		return common::ok();
	}

	common::VoidResult remove_content_route(const std::string& route_id) {
		std::unique_lock lock(content_routes_mutex_);

		auto it = content_routes_.find(route_id);
		if (it == content_routes_.end()) {
			common::logging::log_warning("Remove content route failed: route not found " + route_id);
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::route_not_found));
		}

		it->second->active.store(false, std::memory_order_release);
		content_routes_.erase(it);
		rebuild_content_route_snapshot_locked();
		common::logging::log_debug("Content route removed, id: " + route_id);
		return common::ok();
	}

	common::VoidResult enable_content_route(const std::string& route_id) {
		std::unique_lock lock(content_routes_mutex_);

		auto it = content_routes_.find(route_id);
		if (it == content_routes_.end()) {
			common::logging::log_warning("Enable content route failed: route not found " + route_id);
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::route_not_found));
		}

		if (it->second->active.load(std::memory_order_acquire)) {
			common::logging::log_debug("Content route already active: " + route_id);
			return common::ok();
		}

		it->second->active.store(true, std::memory_order_release);
		rebuild_content_route_snapshot_locked();
		common::logging::log_debug("Content route enabled, id: " + route_id);
		return common::ok();
	}

	common::VoidResult disable_content_route(const std::string& route_id) {
		std::unique_lock lock(content_routes_mutex_);

		auto it = content_routes_.find(route_id);
		if (it == content_routes_.end()) {
			common::logging::log_warning("Disable content route failed: route not found " + route_id);
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::route_not_found));
		}

		if (!it->second->active.load(std::memory_order_acquire)) {
			common::logging::log_debug("Content route already disabled: " + route_id);
			return common::ok();
		}

		it->second->active.store(false, std::memory_order_release);
		rebuild_content_route_snapshot_locked();
		common::logging::log_debug("Content route disabled, id: " + route_id);
		return common::ok();
	}

	bool has_content_route(const std::string& route_id) const {
		std::shared_lock lock(content_routes_mutex_);
		return content_routes_.find(route_id) != content_routes_.end();
	}

	common::Result<content_route> get_content_route(const std::string& route_id) const {
		std::shared_lock lock(content_routes_mutex_);

		auto it = content_routes_.find(route_id);
		if (it == content_routes_.end()) {
			return common::Result<content_route>::err(make_typed_error_code(messaging_error_category::route_not_found));
		}

		return common::ok(it->second->to_content_route());
	}

	std::vector<content_route> get_content_routes() const {
		std::shared_lock lock(content_routes_mutex_);

		std::vector<content_route> result;
		result.reserve(content_routes_.size());

		for (const auto& [id, route] : content_routes_) {
			result.push_back(route->to_content_route());
		}

		return result;
	}

	size_t content_route_count() const {
		std::shared_lock lock(content_routes_mutex_);
		return content_routes_.size();
	}

	void clear_content_routes() {
		std::unique_lock lock(content_routes_mutex_);
		content_routes_.clear();
		content_route_snapshot_.reset();
		common::logging::log_debug("All content routes cleared");
	}

	common::VoidResult route_by_content(const message& msg) {
		if (!running_.load()) {
			common::logging::log_debug("Content route rejected: broker not running");
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::broker_not_started));
		}

		if (config_.enable_trace_logging &&
			common::logging::is_enabled(common::interfaces::log_level::trace)) {
			common::logging::log_trace("Content routing message, topic: " + msg.metadata().topic +
				", id: " + msg.metadata().id);
		}

		// Grab immutable pre-sorted snapshot under shared lock
		content_route_snapshot snapshot;
		{
			std::shared_lock lock(content_routes_mutex_);
			snapshot = content_route_snapshot_;
		}

		// Evaluate filters and call handlers outside lock
		bool any_matched = false;
		bool any_failed = false;
		std::string last_error;

		if (snapshot) {
			for (const auto& route : *snapshot) {
				try {
					if (route->filter(msg)) {
						any_matched = true;

						auto result = route->handler(msg);

						if (result.is_ok()) {
							route->messages_processed.fetch_add(1, std::memory_order_relaxed);
						} else {
							any_failed = true;
							last_error = result.error().message;
							common::logging::log_warning("Content route handler failed, route: " +
								route->route_id + ", error: " + last_error);
						}
					}
				} catch (const std::exception& e) {
					any_failed = true;
					last_error = e.what();
					common::logging::log_error("Content route filter/handler threw exception, route: " +
						route->route_id + ", error: " + last_error);
				}
			}
		}

		if (!any_matched) {
			if (config_.enable_trace_logging &&
				common::logging::is_enabled(common::interfaces::log_level::trace)) {
				common::logging::log_trace("No content routes matched message, id: " +
					msg.metadata().id);
			}
			return common::make_error<std::monostate>(
				common::error::codes::common_errors::not_found,
				"No content routes matched the message"
			);
		}

		if (any_failed) {
			return common::make_error<std::monostate>(
				common::error::codes::common_errors::internal_error,
				"One or more content route handlers failed: " + last_error
			);
		}

		return common::ok();
	}

	// =========================================================================
	// Transformation Pipeline Operations
	// =========================================================================

	common::VoidResult add_transformer(transformer_config config) {
		if (config.transformer_id.empty()) {
			common::logging::log_error("Add transformer failed: transformer_id is empty");
			return common::error_info(
				common::error::codes::common_errors::invalid_argument,
				"Transformer ID cannot be empty"
			);
		}

		if (!config.transform_fn) {
			common::logging::log_error("Add transformer failed: transform_fn is null");
			return common::error_info(
				common::error::codes::common_errors::invalid_argument,
				"Transform function cannot be null"
			);
		}

		std::unique_lock lock(transformers_mutex_);

		// Check for duplicate transformer
		if (transformers_.find(config.transformer_id) != transformers_.end()) {
			common::logging::log_error("Add transformer failed: duplicate transformer_id " +
				config.transformer_id);
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::duplicate_subscription));
		}

		// Create internal transformer
		auto t = std::make_shared<internal_transformer>();
		t->transformer_id = config.transformer_id;
		t->stage = config.stage;
		t->transform_fn = std::move(config.transform_fn);
		t->order = config.order;
		t->active.store(true, std::memory_order_relaxed);
		t->messages_processed.store(0, std::memory_order_relaxed);
		t->failures.store(0, std::memory_order_relaxed);

		std::string transformer_id = t->transformer_id;
		const transform_stage stage = t->stage;
		int stage_int = static_cast<int>(stage);
		int order = t->order;

		transformers_[transformer_id] = std::move(t);
		rebuild_transformer_snapshot_locked(stage);

		common::logging::log_debug("Transformer added, id: " + transformer_id +
			", stage: " + std::to_string(stage_int) +
			", order: " + std::to_string(order));

		return common::ok();
	}

	common::VoidResult remove_transformer(const std::string& transformer_id) {
		std::unique_lock lock(transformers_mutex_);

		auto it = transformers_.find(transformer_id);
		if (it == transformers_.end()) {
			common::logging::log_warning("Remove transformer failed: transformer not found " +
				transformer_id);
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::route_not_found));
		}

		const transform_stage stage = it->second->stage;
		it->second->active.store(false, std::memory_order_release);
		transformers_.erase(it);
		rebuild_transformer_snapshot_locked(stage);
		common::logging::log_debug("Transformer removed, id: " + transformer_id);
		return common::ok();
	}

	common::VoidResult enable_transformer(const std::string& transformer_id) {
		std::unique_lock lock(transformers_mutex_);

		auto it = transformers_.find(transformer_id);
		if (it == transformers_.end()) {
			common::logging::log_warning("Enable transformer failed: transformer not found " +
				transformer_id);
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::route_not_found));
		}

		if (it->second->active.load(std::memory_order_acquire)) {
			common::logging::log_debug("Transformer already active: " + transformer_id);
			return common::ok();
		}

		it->second->active.store(true, std::memory_order_release);
		rebuild_transformer_snapshot_locked(it->second->stage);
		common::logging::log_debug("Transformer enabled, id: " + transformer_id);
		return common::ok();
	}

	common::VoidResult disable_transformer(const std::string& transformer_id) {
		std::unique_lock lock(transformers_mutex_);

		auto it = transformers_.find(transformer_id);
		if (it == transformers_.end()) {
			common::logging::log_warning("Disable transformer failed: transformer not found " +
				transformer_id);
			return common::Result<std::monostate>::err(make_typed_error_code(messaging_error_category::route_not_found));
		}

		if (!it->second->active.load(std::memory_order_acquire)) {
			common::logging::log_debug("Transformer already disabled: " + transformer_id);
			return common::ok();
		}

		it->second->active.store(false, std::memory_order_release);
		rebuild_transformer_snapshot_locked(it->second->stage);
		common::logging::log_debug("Transformer disabled, id: " + transformer_id);
		return common::ok();
	}

	bool has_transformer(const std::string& transformer_id) const {
		std::shared_lock lock(transformers_mutex_);
		return transformers_.find(transformer_id) != transformers_.end();
	}

	common::Result<transformer_config> get_transformer(const std::string& transformer_id) const {
		std::shared_lock lock(transformers_mutex_);

		auto it = transformers_.find(transformer_id);
		if (it == transformers_.end()) {
			return common::Result<transformer_config>::err(make_typed_error_code(messaging_error_category::route_not_found));
		}

		return common::ok(it->second->to_config());
	}

	std::vector<transformer_config> get_transformers(transform_stage stage) const {
		std::shared_lock lock(transformers_mutex_);

		std::vector<transformer_config> result;
		for (const auto& [id, t] : transformers_) {
			if (t->stage == stage) {
				result.push_back(t->to_config());
			}
		}

		// Sort by order (ascending)
		std::sort(result.begin(), result.end(),
			[](const auto& a, const auto& b) {
				return a.order < b.order;
			});

		return result;
	}

	std::vector<transformer_config> get_all_transformers() const {
		std::shared_lock lock(transformers_mutex_);

		std::vector<transformer_config> result;
		result.reserve(transformers_.size());

		for (const auto& [id, t] : transformers_) {
			result.push_back(t->to_config());
		}

		return result;
	}

	size_t transformer_count() const {
		std::shared_lock lock(transformers_mutex_);
		return transformers_.size();
	}

	size_t transformer_count(transform_stage stage) const {
		std::shared_lock lock(transformers_mutex_);

		size_t count = 0;
		for (const auto& [id, t] : transformers_) {
			if (t->stage == stage) {
				count++;
			}
		}
		return count;
	}

	void clear_transformers(transform_stage stage) {
		std::unique_lock lock(transformers_mutex_);

		for (auto it = transformers_.begin(); it != transformers_.end();) {
			if (it->second->stage == stage) {
				it->second->active.store(false, std::memory_order_release);
				it = transformers_.erase(it);
			} else {
				++it;
			}
		}

		const size_t idx = stage_index(stage);
		if (idx < transformer_snapshots_.size()) {
			transformer_snapshots_[idx].reset();
		}

		common::logging::log_debug("Transformers cleared for stage: " +
			std::to_string(static_cast<int>(stage)));
	}

	void clear_all_transformers() {
		std::unique_lock lock(transformers_mutex_);
		for (auto& [id, t] : transformers_) {
			t->active.store(false, std::memory_order_release);
		}
		transformers_.clear();
		for (auto& snap : transformer_snapshots_) {
			snap.reset();
		}
		common::logging::log_debug("All transformers cleared");
	}

	// Helper method to apply transformers for a stage
	common::Result<message> apply_transformers(
		transform_stage stage,
		message msg) {

		transformer_snapshot snapshot;
		const size_t idx = stage_index(stage);
		{
			std::shared_lock lock(transformers_mutex_);
			if (idx < transformer_snapshots_.size()) {
				snapshot = transformer_snapshots_[idx];
			}
		}

		if (!snapshot || snapshot->empty()) {
			return common::ok(std::move(msg));
		}

		// Apply transformers using immutable sorted snapshot
		for (const auto& t : *snapshot) {
			try {
				auto result = t->transform_fn(std::move(msg));

				if (result.is_ok()) {
					msg = std::move(result.unwrap());
					t->messages_processed.fetch_add(1, std::memory_order_relaxed);
				} else {
					t->failures.fetch_add(1, std::memory_order_relaxed);

					common::logging::log_warning("Transformer failed, id: " + t->transformer_id +
						", error: " + result.error().message);
					return common::Result<message>(result.error());
				}
			} catch (const std::exception& e) {
				t->failures.fetch_add(1, std::memory_order_relaxed);

				common::logging::log_error("Transformer threw exception, id: " + t->transformer_id +
					", error: " + std::string(e.what()));
				return common::make_error<message>(
					common::error::codes::common_errors::internal_error,
					"Transformer '" + t->transformer_id + "' threw exception: " + e.what(),
					"messaging_system"
				);
			}
		}

		return common::ok(std::move(msg));
	}

private:
	static common::VoidResult handle_route_message(
		const std::weak_ptr<internal_route>& weak_route,
		const message& msg) {
		auto route = weak_route.lock();
		if (!route || !route->active.load(std::memory_order_acquire)) {
			return common::Result<std::monostate>::err(
				make_typed_error_code(messaging_error_category::route_not_found));
		}

		auto result = route->handler(msg);

		if (result.is_ok()) {
			route->messages_processed.fetch_add(1, std::memory_order_relaxed);
		}

		return result;
	}

	void update_active_routes_count() {
		uint64_t active_count = 0;
		for (const auto& [id, route] : routes_) {
			if (route->active.load(std::memory_order_relaxed)) {
				active_count++;
			}
		}
		active_routes_.store(active_count, std::memory_order_relaxed);
	}

	void rebuild_content_route_snapshot_locked() {
		auto next = std::make_shared<std::vector<std::shared_ptr<internal_content_route>>>();
		next->reserve(content_routes_.size());
		for (const auto& [id, route] : content_routes_) {
			if (route->active.load(std::memory_order_relaxed)) {
				next->push_back(route);
			}
		}
		std::sort(next->begin(), next->end(),
			[](const auto& a, const auto& b) {
				return a->priority > b->priority;
			});
		content_route_snapshot_ = std::move(next);
	}

	static constexpr size_t stage_index(transform_stage stage) noexcept {
		return static_cast<size_t>(stage);
	}

	void rebuild_transformer_snapshot_locked(transform_stage stage) {
		const size_t idx = stage_index(stage);
		if (idx >= transformer_snapshots_.size()) {
			return;
		}
		auto next = std::make_shared<std::vector<std::shared_ptr<internal_transformer>>>();
		for (const auto& [id, t] : transformers_) {
			if (t->stage == stage && t->active.load(std::memory_order_relaxed)) {
				next->push_back(t);
			}
		}
		std::sort(next->begin(), next->end(),
			[](const auto& a, const auto& b) {
				return a->order < b->order;
			});
		transformer_snapshots_[idx] = std::move(next);
	}

	broker_config config_;
	std::unique_ptr<topic_router> router_;
	std::atomic<bool> running_;

	mutable std::shared_mutex mutex_;
	std::unordered_map<std::string, std::shared_ptr<internal_route>> routes_;

	// Statistics (atomic for thread safety)
	std::atomic<uint64_t> messages_routed_{0};
	std::atomic<uint64_t> messages_delivered_{0};
	std::atomic<uint64_t> messages_failed_{0};
	std::atomic<uint64_t> messages_unrouted_{0};
	std::atomic<uint64_t> active_routes_{0};
	std::atomic<std::chrono::steady_clock::rep> last_reset_ticks_{0};

	// Dead Letter Queue
	mutable std::shared_mutex dlq_mutex_;
	std::optional<dlq_config> dlq_config_;
	std::deque<dlq_entry> dlq_entries_;
	dlq_message_callback dlq_message_callback_;
	dlq_full_callback dlq_full_callback_;

	// DLQ statistics (atomic for thread safety)
	std::atomic<std::size_t> dlq_total_received_{0};
	std::atomic<std::size_t> dlq_total_replayed_{0};
	std::atomic<std::size_t> dlq_total_purged_{0};

	// Content-based routing
	mutable std::shared_mutex content_routes_mutex_;
	std::unordered_map<std::string, std::shared_ptr<internal_content_route>> content_routes_;
	content_route_snapshot content_route_snapshot_;

	// Transformation pipeline
	mutable std::shared_mutex transformers_mutex_;
	std::unordered_map<std::string, std::shared_ptr<internal_transformer>> transformers_;
	std::array<transformer_snapshot, 4> transformer_snapshots_;
};

// =============================================================================
// Message Broker Public Interface Implementation
// =============================================================================

message_broker::message_broker(broker_config config)
	: impl_(std::make_unique<message_broker_impl>(std::move(config))) {
}

message_broker::~message_broker() = default;

message_broker::message_broker(message_broker&&) noexcept = default;
message_broker& message_broker::operator=(message_broker&&) noexcept = default;

common::VoidResult message_broker::start() {
	return impl_->start();
}

common::VoidResult message_broker::stop() {
	return impl_->stop();
}

bool message_broker::is_running() const {
	return impl_->is_running();
}

common::VoidResult message_broker::add_route(const std::string& route_id,
											 const std::string& topic_pattern,
											 message_handler handler,
											 int priority) {
	return impl_->add_route(route_id, topic_pattern, std::move(handler), priority);
}

common::VoidResult message_broker::remove_route(const std::string& route_id) {
	return impl_->remove_route(route_id);
}

common::VoidResult message_broker::enable_route(const std::string& route_id) {
	return impl_->enable_route(route_id);
}

common::VoidResult message_broker::disable_route(const std::string& route_id) {
	return impl_->disable_route(route_id);
}

bool message_broker::has_route(const std::string& route_id) const {
	return impl_->has_route(route_id);
}

common::Result<route_info> message_broker::get_route(const std::string& route_id) const {
	return impl_->get_route(route_id);
}

std::vector<route_info> message_broker::get_routes() const {
	return impl_->get_routes();
}

size_t message_broker::route_count() const {
	return impl_->route_count();
}

void message_broker::clear_routes() {
	impl_->clear_routes();
}

common::VoidResult message_broker::route(const message& msg) {
	return impl_->route(msg);
}

broker_statistics message_broker::get_statistics() const {
	return impl_->get_statistics();
}

void message_broker::reset_statistics() {
	impl_->reset_statistics();
}

common::VoidResult message_broker::configure_dlq(dlq_config config) {
	return impl_->configure_dlq(std::move(config));
}

common::VoidResult message_broker::move_to_dlq(const message& msg,
											   const std::string& reason) {
	return impl_->move_to_dlq(msg, reason);
}

std::vector<dlq_entry> message_broker::get_dlq_messages(std::size_t limit) const {
	return impl_->get_dlq_messages(limit);
}

std::size_t message_broker::get_dlq_size() const {
	return impl_->get_dlq_size();
}

common::VoidResult message_broker::replay_dlq_message(const std::string& message_id) {
	return impl_->replay_dlq_message(message_id);
}

std::size_t message_broker::replay_all_dlq_messages() {
	return impl_->replay_all_dlq_messages();
}

std::size_t message_broker::purge_dlq() {
	return impl_->purge_dlq();
}

std::size_t message_broker::purge_dlq_older_than(std::chrono::seconds age) {
	return impl_->purge_dlq_older_than(age);
}

dlq_statistics message_broker::get_dlq_statistics() const {
	return impl_->get_dlq_statistics();
}

void message_broker::on_dlq_message(dlq_message_callback callback) {
	impl_->on_dlq_message(std::move(callback));
}

void message_broker::on_dlq_full(dlq_full_callback callback) {
	impl_->on_dlq_full(std::move(callback));
}

bool message_broker::is_dlq_configured() const {
	return impl_->is_dlq_configured();
}

// =============================================================================
// Content-Based Routing Public Interface
// =============================================================================

common::VoidResult message_broker::add_content_route(const std::string& route_id,
													 content_filter filter,
													 message_handler handler,
													 int priority) {
	return impl_->add_content_route(route_id, std::move(filter), std::move(handler), priority);
}

common::VoidResult message_broker::remove_content_route(const std::string& route_id) {
	return impl_->remove_content_route(route_id);
}

common::VoidResult message_broker::enable_content_route(const std::string& route_id) {
	return impl_->enable_content_route(route_id);
}

common::VoidResult message_broker::disable_content_route(const std::string& route_id) {
	return impl_->disable_content_route(route_id);
}

bool message_broker::has_content_route(const std::string& route_id) const {
	return impl_->has_content_route(route_id);
}

common::Result<content_route> message_broker::get_content_route(const std::string& route_id) const {
	return impl_->get_content_route(route_id);
}

std::vector<content_route> message_broker::get_content_routes() const {
	return impl_->get_content_routes();
}

size_t message_broker::content_route_count() const {
	return impl_->content_route_count();
}

void message_broker::clear_content_routes() {
	impl_->clear_content_routes();
}

common::VoidResult message_broker::route_by_content(const message& msg) {
	return impl_->route_by_content(msg);
}

// =============================================================================
// Transformation Pipeline Public Interface
// =============================================================================

common::VoidResult message_broker::add_transformer(transformer_config config) {
	return impl_->add_transformer(std::move(config));
}

common::VoidResult message_broker::remove_transformer(const std::string& transformer_id) {
	return impl_->remove_transformer(transformer_id);
}

common::VoidResult message_broker::enable_transformer(const std::string& transformer_id) {
	return impl_->enable_transformer(transformer_id);
}

common::VoidResult message_broker::disable_transformer(const std::string& transformer_id) {
	return impl_->disable_transformer(transformer_id);
}

bool message_broker::has_transformer(const std::string& transformer_id) const {
	return impl_->has_transformer(transformer_id);
}

common::Result<transformer_config> message_broker::get_transformer(
	const std::string& transformer_id) const {
	return impl_->get_transformer(transformer_id);
}

std::vector<transformer_config> message_broker::get_transformers(transform_stage stage) const {
	return impl_->get_transformers(stage);
}

std::vector<transformer_config> message_broker::get_all_transformers() const {
	return impl_->get_all_transformers();
}

size_t message_broker::transformer_count() const {
	return impl_->transformer_count();
}

size_t message_broker::transformer_count(transform_stage stage) const {
	return impl_->transformer_count(stage);
}

void message_broker::clear_transformers(transform_stage stage) {
	impl_->clear_transformers(stage);
}

void message_broker::clear_all_transformers() {
	impl_->clear_all_transformers();
}

// =============================================================================
// Content Filter Utilities Implementation
// =============================================================================

namespace content_filters {

content_filter has_field(const std::string& field_name) {
	return [field_name](const message& msg) -> bool {
		try {
			auto value = msg.payload().get(field_name);
			return value.has_value() && value->type != container_module::value_types::null_value;
		} catch (...) {
			return false;
		}
	};
}

content_filter field_equals(const std::string& field_name, const std::string& value) {
	return [field_name, value](const message& msg) -> bool {
		try {
			auto field_value = msg.payload().get(field_name);
			if (!field_value.has_value()) {
				return false;
			}
			return container_module::variant_helpers::to_string(
				field_value->data, field_value->type) == value;
		} catch (...) {
			return false;
		}
	};
}

content_filter field_matches(const std::string& field_name, const std::string& pattern) {
	auto regex_ptr = std::make_shared<std::regex>(pattern);
	return [field_name, regex_ptr](const message& msg) -> bool {
		try {
			auto field_value = msg.payload().get(field_name);
			if (!field_value.has_value()) {
				return false;
			}
			std::string str_value = container_module::variant_helpers::to_string(
				field_value->data, field_value->type);
			return std::regex_search(str_value, *regex_ptr);
		} catch (...) {
			return false;
		}
	};
}

content_filter metadata_equals(const std::string& key, const std::string& value) {
	return [key, value](const message& msg) -> bool {
		const auto& headers = msg.metadata().headers;
		auto it = headers.find(key);
		if (it != headers.end()) {
			return it->second == value;
		}
		return false;
	};
}

content_filter message_type_is(message_type type) {
	return [type](const message& msg) -> bool {
		return msg.metadata().type == type;
	};
}

content_filter priority_at_least(message_priority min_priority) {
	return [min_priority](const message& msg) -> bool {
		return static_cast<uint8_t>(msg.metadata().priority) >=
			   static_cast<uint8_t>(min_priority);
	};
}

content_filter all_of(std::vector<content_filter> filters) {
	return [filters = std::move(filters)](const message& msg) -> bool {
		for (const auto& filter : filters) {
			if (!filter(msg)) {
				return false;
			}
		}
		return true;
	};
}

content_filter any_of(std::vector<content_filter> filters) {
	return [filters = std::move(filters)](const message& msg) -> bool {
		for (const auto& filter : filters) {
			if (filter(msg)) {
				return true;
			}
		}
		return false;
	};
}

content_filter not_filter(content_filter filter) {
	return [filter = std::move(filter)](const message& msg) -> bool {
		return !filter(msg);
	};
}

}  // namespace content_filters

}  // namespace kcenon::messaging
