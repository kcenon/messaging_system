// BSD 3-Clause License
// Copyright (c) 2025, kcenon
// See the LICENSE file in the project root for full license information.

#include <kcenon/messaging/core/topic_router.h>

#include <kcenon/common/error/error_codes.h>
#include <kcenon/common/logging/log_functions.h>
#include <kcenon/messaging/error/messaging_error_category.h>

#include <algorithm>
#include <array>
#include <condition_variable>
#include <mutex>
#include <span>
#include <string_view>

namespace kcenon::messaging {

namespace {

constexpr size_t kStackSegmentsCap = 16;
constexpr size_t kStackBucketsCap = 8;

struct reader_slot {
	std::atomic<uint64_t> state{0};
	reader_slot* next{nullptr};
	char pad[48]{};
};

struct tls_fast_cache {
	uint64_t router_id{0};
	reader_slot* slot{nullptr};
};

inline thread_local tls_fast_cache tls_fast{};

std::vector<std::pair<uint64_t, reader_slot*>>& tls_extra_slots() {
	thread_local std::vector<std::pair<uint64_t, reader_slot*>> extra;
	return extra;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
reader_slot* find_tls_slot_slow(uint64_t router_id) noexcept {
	for (const auto& entry : tls_extra_slots()) {
		if (entry.first == router_id) {
			tls_fast.router_id = router_id;
			tls_fast.slot = entry.second;
			return entry.second;
		}
	}
	return nullptr;
}

reader_slot* find_tls_slot(uint64_t router_id) noexcept {
	if (tls_fast.router_id == router_id) {
		return tls_fast.slot;
	}
	return find_tls_slot_slow(router_id);
}

bool is_tls_in_router(uint64_t router_id) noexcept {
	const reader_slot* slot = find_tls_slot(router_id);
	return slot != nullptr && slot->state.load(std::memory_order_relaxed) != 0;
}

struct sv_hash {
	using is_transparent = void;
	size_t operator()(std::string_view sv) const noexcept {
		return std::hash<std::string_view>{}(sv);
	}
};

// Zero-allocation segment cursor matching std::getline(..., '.') semantics
class segment_cursor {
public:
	explicit segment_cursor(std::string_view sv) noexcept : sv_(sv) {}

	bool next(std::string_view& out) noexcept {
		if (pos_ >= sv_.size()) {
			return false;
		}
		const size_t dot = sv_.find('.', pos_);
		if (dot == std::string_view::npos) {
			out = sv_.substr(pos_);
			pos_ = sv_.size();
		} else {
			out = sv_.substr(pos_, dot - pos_);
			pos_ = dot + 1;
		}
		return true;
	}

private:
	std::string_view sv_;
	size_t pos_{0};
};

// Split a topic/pattern into string_view segments using stack buffer first
std::span<const std::string_view> split_segments_sv(
	std::string_view sv,
	std::array<std::string_view, kStackSegmentsCap>& stack_buf,
	std::vector<std::string_view>& heap_buf) {
	size_t count = 0;
	segment_cursor cursor(sv);
	std::string_view seg;

	while (cursor.next(seg)) {
		if (heap_buf.empty()) {
			if (count < kStackSegmentsCap) {
				stack_buf[count++] = seg;
			} else {
				heap_buf.reserve(kStackSegmentsCap * 2);
				heap_buf.assign(stack_buf.begin(), stack_buf.end());
				heap_buf.push_back(seg);
			}
		} else {
			heap_buf.push_back(seg);
		}
	}

	if (!heap_buf.empty()) {
		return std::span<const std::string_view>(heap_buf.data(), heap_buf.size());
	}
	return std::span<const std::string_view>(stack_buf.data(), count);
}

bool has_wildcard_segment(std::string_view pattern) noexcept {
	segment_cursor cursor(pattern);
	std::string_view seg;
	while (cursor.next(seg)) {
		if (seg == "*" || seg == "#") {
			return true;
		}
	}
	return false;
}

bool match_segments(std::span<const std::string_view> topic_segs,
					size_t topic_idx,
					std::span<const std::string_view> pattern_segs,
					size_t pattern_idx) noexcept {
	while (topic_idx < topic_segs.size() && pattern_idx < pattern_segs.size()) {
		const std::string_view pat = pattern_segs[pattern_idx];
		if (pat == "#") {
			if (pattern_idx == pattern_segs.size() - 1) {
				return true;
			}
			for (size_t i = topic_idx; i < topic_segs.size(); ++i) {
				if (match_segments(topic_segs, i, pattern_segs, pattern_idx + 1)) {
					return true;
				}
			}
			return false;
		} else if (pat == "*") {
			++topic_idx;
			++pattern_idx;
		} else {
			if (topic_segs[topic_idx] != pat) {
				return false;
			}
			++topic_idx;
			++pattern_idx;
		}
	}

	return topic_idx == topic_segs.size() && pattern_idx == pattern_segs.size();
}

bool match_topic_pattern_sv(std::string_view topic, std::string_view pattern) {
	if (topic == pattern) {
		return true;
	}

	std::array<std::string_view, kStackSegmentsCap> topic_stack;
	std::vector<std::string_view> topic_heap;
	auto topic_segs = split_segments_sv(topic, topic_stack, topic_heap);

	std::array<std::string_view, kStackSegmentsCap> pat_stack;
	std::vector<std::string_view> pat_heap;
	auto pat_segs = split_segments_sv(pattern, pat_stack, pat_heap);

	return match_segments(topic_segs, 0, pat_segs, 0);
}

using sub_ptr = std::shared_ptr<const subscription>;
using sub_list_ptr = std::shared_ptr<const std::vector<sub_ptr>>;

struct sub_bucket {
	std::vector<sub_ptr> entries;
	sub_list_ptr snapshot;

	void insert_sorted(sub_ptr added) {
		const int prio = added->priority;
		auto pos = std::upper_bound(
			entries.begin(), entries.end(), prio,
			[](int p, const sub_ptr& existing) {
				return p > existing->priority;
			});
		entries.insert(pos, std::move(added));
		snapshot.reset();
	}

	bool remove_by_id(uint64_t sub_id) {
		auto it = std::find_if(
			entries.begin(), entries.end(),
			[sub_id](const sub_ptr& s) {
				return s->id == sub_id;
			});
		if (it == entries.end()) {
			return false;
		}
		entries.erase(it);
		snapshot.reset();
		return true;
	}
};

struct trie_node {
	std::unordered_map<std::string, std::unique_ptr<trie_node>, sv_hash, std::equal_to<>> children;
	std::unique_ptr<trie_node> single_wildcard;
	std::unique_ptr<trie_node> multi_wildcard;
	std::string pattern;
	sub_bucket bucket;

	bool has_children() const noexcept {
		return !children.empty() || single_wildcard != nullptr || multi_wildcard != nullptr;
	}

	bool empty() const noexcept {
		return !has_children() && bucket.entries.empty();
	}
};

class bucket_collector {
public:
	void push(const sub_list_ptr& bucket) {
		if (!bucket || bucket->empty()) {
			return;
		}
		if (heap_.empty()) {
			for (size_t i = 0; i < count_; ++i) {
				if (stack_[i] == bucket) {
					return;
				}
			}
			if (count_ < kStackBucketsCap) {
				stack_[count_++] = bucket;
				return;
			}
			heap_.reserve(kStackBucketsCap * 2);
			for (size_t i = 0; i < count_; ++i) {
				heap_.push_back(std::move(stack_[i]));
			}
			heap_.push_back(bucket);
		} else {
			for (const auto& b : heap_) {
				if (b == bucket) {
					return;
				}
			}
			heap_.push_back(bucket);
		}
	}

	void clear() noexcept {
		for (size_t i = 0; i < count_; ++i) {
			stack_[i].reset();
		}
		count_ = 0;
		heap_.clear();
	}

	size_t size() const noexcept {
		return heap_.empty() ? count_ : heap_.size();
	}

	bool empty() const noexcept {
		return size() == 0;
	}

	const sub_list_ptr& operator[](size_t idx) const noexcept {
		return heap_.empty() ? stack_[idx] : heap_[idx];
	}

private:
	std::array<sub_list_ptr, kStackBucketsCap> stack_{};
	size_t count_{0};
	std::vector<sub_list_ptr> heap_;
};

void collect_trie_read(const trie_node* node,
					   std::span<const std::string_view> segs,
					   size_t idx,
					   bucket_collector& out,
					   bool& any_dirty) {
	if (!node || any_dirty) {
		return;
	}

	if (idx == segs.size()) {
		if (!node->bucket.entries.empty()) {
			if (!node->bucket.snapshot) {
				any_dirty = true;
				return;
			}
			out.push(node->bucket.snapshot);
		}
		return;
	}

	if (auto it = node->children.find(segs[idx]); it != node->children.end()) {
		collect_trie_read(it->second.get(), segs, idx + 1, out, any_dirty);
		if (any_dirty) return;
	}

	if (node->single_wildcard) {
		collect_trie_read(node->single_wildcard.get(), segs, idx + 1, out, any_dirty);
		if (any_dirty) return;
	}

	if (node->multi_wildcard) {
		if (!node->multi_wildcard->bucket.entries.empty()) {
			if (!node->multi_wildcard->bucket.snapshot) {
				any_dirty = true;
				return;
			}
			out.push(node->multi_wildcard->bucket.snapshot);
		}
		if (node->multi_wildcard->has_children()) {
			for (size_t i = idx; i < segs.size(); ++i) {
				collect_trie_read(node->multi_wildcard.get(), segs, i, out, any_dirty);
				if (any_dirty) return;
			}
		}
	}
}

void collect_trie_build(trie_node* node,
						std::span<const std::string_view> segs,
						size_t idx,
						bucket_collector& out) {
	if (!node) {
		return;
	}

	if (idx == segs.size()) {
		if (!node->bucket.entries.empty()) {
			if (!node->bucket.snapshot) {
				node->bucket.snapshot =
					std::make_shared<const std::vector<sub_ptr>>(node->bucket.entries);
			}
			out.push(node->bucket.snapshot);
		}
		return;
	}

	if (auto it = node->children.find(segs[idx]); it != node->children.end()) {
		collect_trie_build(it->second.get(), segs, idx + 1, out);
	}

	if (node->single_wildcard) {
		collect_trie_build(node->single_wildcard.get(), segs, idx + 1, out);
	}

	if (node->multi_wildcard) {
		if (!node->multi_wildcard->bucket.entries.empty()) {
			if (!node->multi_wildcard->bucket.snapshot) {
				node->multi_wildcard->bucket.snapshot =
					std::make_shared<const std::vector<sub_ptr>>(node->multi_wildcard->bucket.entries);
			}
			out.push(node->multi_wildcard->bucket.snapshot);
		}
		if (node->multi_wildcard->has_children()) {
			for (size_t i = idx; i < segs.size(); ++i) {
				collect_trie_build(node->multi_wildcard.get(), segs, i, out);
			}
		}
	}
}

void count_trie_matches(const trie_node* node,
						std::span<const std::string_view> segs,
						size_t idx,
						std::vector<const sub_bucket*>& visited,
						size_t& total) {
	if (!node) {
		return;
	}

	auto record = [&](const sub_bucket& b) {
		if (b.entries.empty()) {
			return;
		}
		for (const auto* seen : visited) {
			if (seen == &b) {
				return;
			}
		}
		visited.push_back(&b);
		total += b.entries.size();
	};

	if (idx == segs.size()) {
		record(node->bucket);
		return;
	}

	if (auto it = node->children.find(segs[idx]); it != node->children.end()) {
		count_trie_matches(it->second.get(), segs, idx + 1, visited, total);
	}

	if (node->single_wildcard) {
		count_trie_matches(node->single_wildcard.get(), segs, idx + 1, visited, total);
	}

	if (node->multi_wildcard) {
		record(node->multi_wildcard->bucket);
		if (node->multi_wildcard->has_children()) {
			for (size_t i = idx; i < segs.size(); ++i) {
				count_trie_matches(node->multi_wildcard.get(), segs, i, visited, total);
			}
		}
	}
}

void collect_trie_topics(const trie_node* node, std::vector<std::string>& topics) {
	if (!node) {
		return;
	}
	if (!node->bucket.entries.empty() && !node->pattern.empty()) {
		topics.push_back(node->pattern);
	}
	for (const auto& [_, child] : node->children) {
		collect_trie_topics(child.get(), topics);
	}
	if (node->single_wildcard) {
		collect_trie_topics(node->single_wildcard.get(), topics);
	}
	if (node->multi_wildcard) {
		collect_trie_topics(node->multi_wildcard.get(), topics);
	}
}

bool remove_from_trie(trie_node* node,
					  std::span<const std::string_view> segs,
					  size_t idx,
					  uint64_t sub_id,
					  bool& removed) {
	if (!node) {
		return false;
	}

	if (idx == segs.size()) {
		removed = node->bucket.remove_by_id(sub_id);
		if (node->bucket.entries.empty()) {
			node->pattern.clear();
		}
		return node->empty();
	}

	const std::string_view seg = segs[idx];
	if (seg == "*") {
		if (remove_from_trie(node->single_wildcard.get(), segs, idx + 1, sub_id, removed)) {
			node->single_wildcard.reset();
		}
	} else if (seg == "#") {
		if (remove_from_trie(node->multi_wildcard.get(), segs, idx + 1, sub_id, removed)) {
			node->multi_wildcard.reset();
		}
	} else {
		auto it = node->children.find(seg);
		if (it != node->children.end()) {
			if (remove_from_trie(it->second.get(), segs, idx + 1, sub_id, removed)) {
				node->children.erase(it);
			}
		}
	}

	return node->empty();
}

}  // namespace

struct topic_router::router_index {
	std::unordered_map<std::string, sub_bucket, sv_hash, std::equal_to<>> exact_subscriptions;
	trie_node wildcard_root;
	size_t wildcard_sub_count{0};
	std::unordered_map<uint64_t, std::pair<std::string, bool>> id_index;

	// Two-epoch reader drain using lock-free per-thread atomic stores (zero RMWs on route)
	// so unsubscribe() and clear() fence in-flight callbacks without holding mutex_.
	uint64_t router_id{next_router_id()};
	std::atomic<uint64_t> active_epoch{0};
	std::atomic<reader_slot*> slots_head{nullptr};
	std::mutex drain_mutex;
	std::mutex drain_cv_mutex;
	std::condition_variable drain_cv;
	std::atomic<uint32_t> drain_waiters{0};

	static uint64_t next_router_id() noexcept {
		static std::atomic<uint64_t> counter{1};
		return counter.fetch_add(1, std::memory_order_relaxed);
	}

	~router_index() {
		reader_slot* cur = slots_head.load(std::memory_order_acquire);
		while (cur != nullptr) {
			reader_slot* nxt = cur->next;
			delete cur;
			cur = nxt;
		}
	}

#if defined(__GNUC__) || defined(__clang__)
	__attribute__((noinline))
#endif
	reader_slot* get_or_register_slot_slow() {
		auto& extra = tls_extra_slots();
		for (const auto& entry : extra) {
			if (entry.first == router_id) {
				tls_fast.router_id = router_id;
				tls_fast.slot = entry.second;
				return entry.second;
			}
		}
		auto* s = new reader_slot();
		reader_slot* head = slots_head.load(std::memory_order_relaxed);
		do {
			s->next = head;
		} while (!slots_head.compare_exchange_weak(
			head, s, std::memory_order_release, std::memory_order_relaxed));

		extra.emplace_back(router_id, s);
		tls_fast.router_id = router_id;
		tls_fast.slot = s;
		return s;
	}

	reader_slot* get_or_register_slot() {
		if (tls_fast.router_id == router_id) {
			return tls_fast.slot;
		}
		return get_or_register_slot_slow();
	}

	class route_pin_guard {
	public:
		route_pin_guard() noexcept = default;
		~route_pin_guard() {
			release();
		}

		route_pin_guard(const route_pin_guard&) = delete;
		route_pin_guard& operator=(const route_pin_guard&) = delete;

		void pin(router_index* idx) {
			if (idx_ != nullptr) {
				return;
			}
			idx_ = idx;
			slot_ = idx_->get_or_register_slot();
			const uint64_t cur_state = slot_->state.load(std::memory_order_relaxed);
			if (cur_state == 0) {
				owns_pin_ = true;
				const uint64_t epoch =
					(idx_->active_epoch.load(std::memory_order_relaxed) & 1ULL) + 1ULL;
				slot_->state.store(epoch, std::memory_order_release);
			}
		}

		void release() noexcept {
			if (!owns_pin_) {
				idx_ = nullptr;
				return;
			}
			slot_->state.store(0, std::memory_order_seq_cst);
			if (idx_->drain_waiters.load(std::memory_order_seq_cst) > 0) {
				std::lock_guard<std::mutex> lk(idx_->drain_cv_mutex);
				idx_->drain_cv.notify_all();
			}
			owns_pin_ = false;
			idx_ = nullptr;
		}

	private:
		router_index* idx_{nullptr};
		reader_slot* slot_{nullptr};
		bool owns_pin_{false};
	};

	bool epoch_drained(uint64_t old_epoch) const noexcept {
		const uint64_t target_state = old_epoch + 1ULL;
		for (reader_slot* cur = slots_head.load(std::memory_order_acquire);
			 cur != nullptr;
			 cur = cur->next) {
			if (cur->state.load(std::memory_order_acquire) == target_state) {
				return false;
			}
		}
		return true;
	}

	void wait_epoch_drained(uint64_t old_epoch) noexcept {
		if (epoch_drained(old_epoch)) {
			return;
		}
		drain_waiters.fetch_add(1, std::memory_order_seq_cst);
		{
			std::unique_lock<std::mutex> lk(drain_cv_mutex);
			drain_cv.wait(lk, [this, old_epoch]() {
				return epoch_drained(old_epoch);
			});
		}
		drain_waiters.fetch_sub(1, std::memory_order_seq_cst);
	}

	// Cold path: rebuild dirty snapshots under unique_lock (out-of-line to keep hot path small)
#if defined(__GNUC__) || defined(__clang__)
	__attribute__((noinline))
#endif
	void rebuild_dirty_exact(std::string_view topic,
							 std::shared_mutex& mtx,
							 sub_list_ptr& out,
							 route_pin_guard& pin_guard) {
		std::unique_lock lock(mtx);
		if (auto it = exact_subscriptions.find(topic);
			it != exact_subscriptions.end() && !it->second.entries.empty()) {
			if (!it->second.snapshot) {
				it->second.snapshot =
					std::make_shared<const std::vector<sub_ptr>>(it->second.entries);
			}
			out = it->second.snapshot;
			if (out && !out->empty()) {
				pin_guard.pin(this);
			}
		}
	}

#if defined(__GNUC__) || defined(__clang__)
	__attribute__((noinline))
#endif
	void rebuild_dirty_all(std::string_view topic,
						   std::shared_mutex& mtx,
						   bucket_collector& out,
						   route_pin_guard* pin_guard) {
		out.clear();
		std::unique_lock lock(mtx);
		if (auto it = exact_subscriptions.find(topic);
			it != exact_subscriptions.end() && !it->second.entries.empty()) {
			if (!it->second.snapshot) {
				it->second.snapshot =
					std::make_shared<const std::vector<sub_ptr>>(it->second.entries);
			}
			out.push(it->second.snapshot);
		}
		if (wildcard_sub_count > 0) {
			std::array<std::string_view, kStackSegmentsCap> topic_stack;
			std::vector<std::string_view> topic_heap;
			auto segs = split_segments_sv(topic, topic_stack, topic_heap);
			collect_trie_build(&wildcard_root, segs, 0, out);
		}
		if (pin_guard != nullptr && !out.empty()) {
			pin_guard->pin(this);
		}
	}
};

topic_router::topic_router()
	: index_(std::make_unique<router_index>()) {
}

topic_router::~topic_router() = default;

void topic_router::set_callbacks(topic_router_callbacks callbacks) {
	std::unique_lock lock(mutex_);
	callbacks_ = std::move(callbacks);
}

// Helper function to split topic string by '.'
std::vector<std::string> topic_router::split_topic(
	const std::string& str) const {
	std::vector<std::string> segments;
	segment_cursor cursor(str);
	std::string_view seg;
	while (cursor.next(seg)) {
		segments.emplace_back(seg);
	}
	return segments;
}

// Pattern matching implementation
bool topic_router::match_pattern(const std::string& topic,
								 const std::string& pattern) const {
	return match_topic_pattern_sv(topic, pattern);
}

// Subscription::matches implementation
bool subscription::matches(const std::string& topic) const {
	return match_topic_pattern_sv(topic, topic_pattern);
}

common::Result<uint64_t> topic_router::subscribe(
	const std::string& pattern,
	subscription_callback callback,
	message_filter filter,
	int priority) {
	if (!callback) {
		common::logging::log_error("Subscribe failed: callback is null");
		return common::error_info(
			common::error::codes::common_errors::invalid_argument,
			"Callback cannot be null");
	}

	if (pattern.empty()) {
		common::logging::log_error("Subscribe failed: topic pattern is empty");
		return common::error_info(
			common::error::codes::common_errors::invalid_argument,
			"Topic pattern cannot be empty");
	}

	if (priority < 0 || priority > 10) {
		common::logging::log_error("Subscribe failed: invalid priority " +
			std::to_string(priority));
		return common::error_info(
			common::error::codes::common_errors::invalid_argument,
			"Priority must be between 0 and 10");
	}

	topic_router_callbacks cb_copy;
	bool is_new_topic = false;
	uint64_t id = 0;

	{
		std::unique_lock lock(mutex_);

		id = next_id_.fetch_add(1, std::memory_order_relaxed);
		auto sub = std::make_shared<const subscription>(subscription{
			id, pattern, std::move(callback), std::move(filter), priority});

		const bool is_wildcard = has_wildcard_segment(pattern);
		index_->id_index.emplace(id, std::make_pair(pattern, is_wildcard));

		if (!is_wildcard) {
			auto it = index_->exact_subscriptions.find(std::string_view(pattern));
			if (it == index_->exact_subscriptions.end()) {
				is_new_topic = true;
				auto [inserted_it, _] = index_->exact_subscriptions.emplace(
					pattern, sub_bucket{});
				inserted_it->second.insert_sorted(std::move(sub));
			} else {
				is_new_topic = it->second.entries.empty();
				it->second.insert_sorted(std::move(sub));
			}
		} else {
			trie_node* node = &index_->wildcard_root;
			segment_cursor cursor(pattern);
			std::string_view seg;
			while (cursor.next(seg)) {
				if (seg == "*") {
					if (!node->single_wildcard) {
						node->single_wildcard = std::make_unique<trie_node>();
					}
					node = node->single_wildcard.get();
				} else if (seg == "#") {
					if (!node->multi_wildcard) {
						node->multi_wildcard = std::make_unique<trie_node>();
					}
					node = node->multi_wildcard.get();
				} else {
					auto cit = node->children.find(seg);
					if (cit == node->children.end()) {
						auto child = std::make_unique<trie_node>();
						auto [inserted_it, _] =
							node->children.emplace(std::string(seg), std::move(child));
						node = inserted_it->second.get();
					} else {
						node = cit->second.get();
					}
				}
			}
			is_new_topic = node->bucket.entries.empty();
			if (is_new_topic) {
				node->pattern = pattern;
			}
			node->bucket.insert_sorted(std::move(sub));
			++index_->wildcard_sub_count;
		}

		if (is_new_topic) {
			cb_copy.on_topic_created = callbacks_.on_topic_created;
		}
		cb_copy.on_subscriber_added = callbacks_.on_subscriber_added;

		if (common::logging::is_enabled(common::interfaces::log_level::debug)) {
			common::logging::log_debug("Subscription created, id: " + std::to_string(id) +
				", pattern: " + pattern + ", priority: " + std::to_string(priority));
		}
	}

	// Invoke callbacks outside lock to avoid potential deadlocks
	if (is_new_topic && cb_copy.on_topic_created) {
		cb_copy.on_topic_created(pattern);
	}
	if (cb_copy.on_subscriber_added) {
		cb_copy.on_subscriber_added(id, pattern, priority);
	}

	return id;
}

common::VoidResult topic_router::unsubscribe(uint64_t subscription_id) {
	std::string removed_pattern;
	subscriber_removed_callback on_removed;
	const bool reentrant = is_tls_in_router(index_->router_id);

	auto remove_under_lock = [&](bool flip_epoch, uint64_t& old_epoch) -> bool {
		std::unique_lock lock(mutex_);

		auto id_it = index_->id_index.find(subscription_id);
		if (id_it == index_->id_index.end()) {
			return false;
		}

		removed_pattern = id_it->second.first;
		const bool is_wildcard = id_it->second.second;
		bool removed = false;

		if (!is_wildcard) {
			auto it = index_->exact_subscriptions.find(std::string_view(removed_pattern));
			if (it != index_->exact_subscriptions.end()) {
				removed = it->second.remove_by_id(subscription_id);
				if (it->second.entries.empty()) {
					index_->exact_subscriptions.erase(it);
				}
			}
		} else {
			std::array<std::string_view, kStackSegmentsCap> pat_stack;
			std::vector<std::string_view> pat_heap;
			auto segs = split_segments_sv(removed_pattern, pat_stack, pat_heap);
			remove_from_trie(&index_->wildcard_root, segs, 0, subscription_id, removed);
			if (removed && index_->wildcard_sub_count > 0) {
				--index_->wildcard_sub_count;
			}
		}

		index_->id_index.erase(id_it);
		on_removed = callbacks_.on_subscriber_removed;

		if (flip_epoch) {
			old_epoch = index_->active_epoch.fetch_xor(1ULL, std::memory_order_relaxed) & 1ULL;
		}

		if (common::logging::is_enabled(common::interfaces::log_level::debug)) {
			common::logging::log_debug("Subscription removed, id: " +
				std::to_string(subscription_id) + ", pattern: " + removed_pattern);
		}
		return true;
	};

	if (reentrant) {
		uint64_t unused_epoch = 0;
		remove_under_lock(false, unused_epoch);
	} else {
		std::lock_guard<std::mutex> drain_lock(index_->drain_mutex);
		uint64_t old_epoch = 0;
		if (remove_under_lock(true, old_epoch)) {
			index_->wait_epoch_drained(old_epoch);
		}
	}

	if (!removed_pattern.empty()) {
		if (on_removed) {
			on_removed(subscription_id, removed_pattern);
		}
		return common::ok();
	}

	common::logging::log_warning("Unsubscribe failed: subscription not found, id: " +
		std::to_string(subscription_id));
	return common::VoidResult::err(
		make_typed_error_code(messaging_error_category::subscription_not_found));
}

std::vector<subscription> topic_router::find_matching_subscriptions(
	const std::string& topic) const {
	bucket_collector buckets;
	bool any_dirty = false;
	{
		std::shared_lock lock(mutex_);
		if (auto it = index_->exact_subscriptions.find(std::string_view(topic));
			it != index_->exact_subscriptions.end() && !it->second.entries.empty()) {
			if (!it->second.snapshot) {
				any_dirty = true;
			} else {
				buckets.push(it->second.snapshot);
			}
		}
		if (!any_dirty && index_->wildcard_sub_count > 0) {
			std::array<std::string_view, kStackSegmentsCap> topic_stack;
			std::vector<std::string_view> topic_heap;
			auto segs = split_segments_sv(topic, topic_stack, topic_heap);
			collect_trie_read(&index_->wildcard_root, segs, 0, buckets, any_dirty);
		}
	}
	if (any_dirty) {
		index_->rebuild_dirty_all(topic, mutex_, buckets, nullptr);
	}

	std::vector<subscription> matches;
	if (buckets.empty()) {
		return matches;
	}

	if (buckets.size() == 1) {
		const auto& bucket = *buckets[0];
		matches.reserve(bucket.size());
		for (const auto& s : bucket) {
			matches.push_back(*s);
		}
		return matches;
	}

	std::vector<sub_ptr> merged;
	size_t total = 0;
	for (size_t i = 0; i < buckets.size(); ++i) {
		total += buckets[i]->size();
	}
	merged.reserve(total);
	for (size_t i = 0; i < buckets.size(); ++i) {
		const auto& bucket = *buckets[i];
		merged.insert(merged.end(), bucket.begin(), bucket.end());
	}

	std::sort(merged.begin(), merged.end(),
			  [](const sub_ptr& a, const sub_ptr& b) {
				  if (a->priority != b->priority) {
					  return a->priority > b->priority;
				  }
				  return a->id < b->id;
			  });

	merged.erase(
		std::unique(merged.begin(), merged.end(),
					[](const sub_ptr& a, const sub_ptr& b) {
						return a->id == b->id;
					}),
		merged.end());

	matches.reserve(merged.size());
	for (const auto& s : merged) {
		matches.push_back(*s);
	}
	return matches;
}

common::VoidResult topic_router::route(const message& msg) {
	const std::string& topic = msg.metadata().topic;

	if (topic.empty()) {
		common::logging::log_error("Route failed: message topic is empty");
		return common::error_info(
			common::error::codes::common_errors::invalid_argument,
			"Message topic cannot be empty");
	}

	const bool trace_enabled =
		common::logging::is_enabled(common::interfaces::log_level::trace);

	bool any_matched_filter = false;
	bool any_succeeded = false;
	std::string error_messages;

	auto dispatch_list = [&](const std::vector<sub_ptr>& list) {
		for (const auto& sub : list) {
			if (sub->filter && !sub->filter(msg)) {
				continue;
			}
			any_matched_filter = true;
			auto result = sub->callback(msg);
			if (result.is_ok()) {
				any_succeeded = true;
			} else {
				if (!error_messages.empty()) {
					error_messages += "; ";
				}
				error_messages += "Subscription " + std::to_string(sub->id) +
								  " failed: " + result.error().message;
			}
		}
	};

	// Fast path for exact-match-only routing (no bucket_collector or trie setup)
	router_index::route_pin_guard route_pin;
	{
		sub_list_ptr exact_list;
		bool exact_only = false;
		bool exact_dirty = false;
		{
			std::shared_lock lock(mutex_);
			if (index_->wildcard_sub_count == 0) {
				exact_only = true;
				if (auto it = index_->exact_subscriptions.find(std::string_view(topic));
					it != index_->exact_subscriptions.end() && !it->second.entries.empty()) {
					if (!it->second.snapshot) {
						exact_dirty = true;
					} else {
						exact_list = it->second.snapshot;
						if (exact_list && !exact_list->empty()) {
							route_pin.pin(index_.get());
						}
					}
				}
			}
		}

		if (exact_only) {
			if (exact_dirty) {
				index_->rebuild_dirty_exact(topic, mutex_, exact_list, route_pin);
			}
			if (!exact_list || exact_list->empty()) {
				if (trace_enabled) {
					common::logging::log_trace("No subscribers for topic: " + topic);
				}
				return common::error_info(
					common::error::codes::common_errors::not_found,
					"No subscribers found for topic: " + topic);
			}
			if (trace_enabled) {
				common::logging::log_trace("Found " + std::to_string(exact_list->size()) +
					" subscribers for topic: " + topic);
			}
			dispatch_list(*exact_list);
			route_pin.release();

			if (!any_matched_filter) {
				if (trace_enabled) {
					common::logging::log_trace("No subscribers after filtering for topic: " + topic);
				}
				return common::error_info(
					common::error::codes::common_errors::not_found,
					"No subscribers found for topic after filtering: " + topic);
			}
			if (!any_succeeded && !error_messages.empty()) {
				common::logging::log_warning("All subscribers failed for topic: " + topic +
					", errors: " + error_messages);
				return common::error_info(
					common::error::codes::common_errors::internal_error,
					"All subscribers failed: " + error_messages);
			}
			return common::ok();
		}
	}

	bucket_collector buckets;
	bool any_dirty = false;
	{
		std::shared_lock lock(mutex_);

		if (auto it = index_->exact_subscriptions.find(std::string_view(topic));
			it != index_->exact_subscriptions.end() && !it->second.entries.empty()) {
			if (!it->second.snapshot) {
				any_dirty = true;
			} else {
				buckets.push(it->second.snapshot);
			}
		}

		if (!any_dirty && index_->wildcard_sub_count > 0) {
			std::array<std::string_view, kStackSegmentsCap> topic_stack;
			std::vector<std::string_view> topic_heap;
			auto segs = split_segments_sv(topic, topic_stack, topic_heap);
			collect_trie_read(&index_->wildcard_root, segs, 0, buckets, any_dirty);
		}

		if (!any_dirty && !buckets.empty()) {
			route_pin.pin(index_.get());
		}
	}

	if (any_dirty) {
		index_->rebuild_dirty_all(topic, mutex_, buckets, &route_pin);
	}

	if (buckets.empty()) {
		if (trace_enabled) {
			common::logging::log_trace("No subscribers for topic: " + topic);
		}
		return common::error_info(
			common::error::codes::common_errors::not_found,
			"No subscribers found for topic: " + topic);
	}

	if (buckets.size() == 1) {
		const auto& list = *buckets[0];
		if (trace_enabled) {
			common::logging::log_trace("Found " + std::to_string(list.size()) +
				" subscribers for topic: " + topic);
		}
		dispatch_list(list);
	} else {
		std::vector<sub_ptr> merged;
		size_t total = 0;
		for (size_t i = 0; i < buckets.size(); ++i) {
			total += buckets[i]->size();
		}
		merged.reserve(total);
		for (size_t i = 0; i < buckets.size(); ++i) {
			const auto& b = *buckets[i];
			merged.insert(merged.end(), b.begin(), b.end());
		}

		std::sort(merged.begin(), merged.end(),
				  [](const sub_ptr& a, const sub_ptr& b) {
					  if (a->priority != b->priority) {
						  return a->priority > b->priority;
					  }
					  return a->id < b->id;
				  });

		merged.erase(
			std::unique(merged.begin(), merged.end(),
						[](const sub_ptr& a, const sub_ptr& b) {
							return a->id == b->id;
						}),
			merged.end());

		if (trace_enabled) {
			common::logging::log_trace("Found " + std::to_string(merged.size()) +
				" subscribers for topic: " + topic);
		}
		dispatch_list(merged);
	}
	route_pin.release();

	if (!any_matched_filter) {
		if (trace_enabled) {
			common::logging::log_trace("No subscribers after filtering for topic: " + topic);
		}
		return common::error_info(
			common::error::codes::common_errors::not_found,
			"No subscribers found for topic after filtering: " + topic);
	}

	if (!any_succeeded && !error_messages.empty()) {
		common::logging::log_warning("All subscribers failed for topic: " + topic +
			", errors: " + error_messages);
		return common::error_info(
			common::error::codes::common_errors::internal_error,
			"All subscribers failed: " + error_messages);
	}

	return common::ok();
}

size_t topic_router::subscriber_count(const std::string& topic) const {
	std::shared_lock lock(mutex_);

	size_t count = 0;
	if (auto it = index_->exact_subscriptions.find(std::string_view(topic));
		it != index_->exact_subscriptions.end()) {
		count += it->second.entries.size();
	}

	if (index_->wildcard_sub_count > 0) {
		std::array<std::string_view, kStackSegmentsCap> topic_stack;
		std::vector<std::string_view> topic_heap;
		auto segs = split_segments_sv(topic, topic_stack, topic_heap);
		std::vector<const sub_bucket*> visited;
		count_trie_matches(&index_->wildcard_root, segs, 0, visited, count);
	}

	return count;
}

std::vector<std::string> topic_router::get_topics() const {
	std::shared_lock lock(mutex_);

	std::vector<std::string> topics;
	topics.reserve(index_->exact_subscriptions.size() + index_->wildcard_sub_count);

	for (const auto& [pattern, bucket] : index_->exact_subscriptions) {
		if (!bucket.entries.empty()) {
			topics.push_back(pattern);
		}
	}

	if (index_->wildcard_sub_count > 0) {
		collect_trie_topics(&index_->wildcard_root, topics);
	}

	return topics;
}

void topic_router::clear() {
	if (is_tls_in_router(index_->router_id)) {
		std::unique_lock lock(mutex_);
		index_->exact_subscriptions.clear();
		index_->wildcard_root = trie_node{};
		index_->wildcard_sub_count = 0;
		index_->id_index.clear();
		return;
	}

	std::lock_guard<std::mutex> drain_lock(index_->drain_mutex);
	uint64_t old_epoch = 0;
	bool had_entries = false;
	{
		std::unique_lock lock(mutex_);
		had_entries = !index_->id_index.empty();
		index_->exact_subscriptions.clear();
		index_->wildcard_root = trie_node{};
		index_->wildcard_sub_count = 0;
		index_->id_index.clear();
		if (had_entries) {
			old_epoch = index_->active_epoch.fetch_xor(1ULL, std::memory_order_relaxed) & 1ULL;
		}
	}
	if (had_entries) {
		index_->wait_epoch_drained(old_epoch);
	}
}

}  // namespace kcenon::messaging
