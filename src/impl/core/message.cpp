#include "kcenon/messaging/core/message.h"

#include <kcenon/messaging/error/messaging_error_category.h>

#include <array>
#include <atomic>
#include <random>

namespace kcenon::messaging {

namespace {

uint64_t seed_thread_rng() {
	static std::atomic<uint64_t> thread_counter{0};
	std::random_device rd;
	const uint64_t hi = static_cast<uint64_t>(rd());
	const uint64_t lo = static_cast<uint64_t>(rd());
	const uint64_t seq =
		thread_counter.fetch_add(1, std::memory_order_relaxed) + 1ULL;
	uint64_t z = ((hi << 32) | lo) ^ (seq * 0x9e3779b97f4a7c15ULL);
	z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
	z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
	return z ^ (z >> 31);
}

void write_hex64(uint64_t value, char* out) noexcept {
	static constexpr char kHexDigits[] = "0123456789abcdef";
	for (int i = 15; i >= 0; --i) {
		out[i] = kHexDigits[value & 0xFULL];
		value >>= 4;
	}
}

// Generate a unique message ID using thread-local PRNG and stack hex formatting
std::string generate_message_id(std::chrono::system_clock::time_point now) {
	thread_local std::mt19937_64 gen(seed_thread_rng());

	const auto timestamp =
		std::chrono::duration_cast<std::chrono::microseconds>(
			now.time_since_epoch())
			.count();

	std::array<char, 33> buf{};
	write_hex64(static_cast<uint64_t>(timestamp), buf.data());
	buf[16] = '-';
	write_hex64(gen(), buf.data() + 17);
	return std::string(buf.data(), buf.size());
}

}  // namespace

// ============================================================================
// message implementation
// ============================================================================

message::message() : metadata_{}, payload_(nullptr) {
	const auto now = std::chrono::system_clock::now();
	metadata_.id = generate_message_id(now);
	metadata_.type = message_type::event;
	metadata_.priority = message_priority::normal;
	metadata_.timestamp = now;
}

message::message(const std::string& topic)
	: message() {
	metadata_.topic = topic;
}

message::message(const std::string& topic, message_type type)
	: message(topic) {
	metadata_.type = type;
}

const container_module::value_container& message::payload() const {
	if (!payload_) {
		static const container_module::value_container empty_payload;
		return empty_payload;
	}
	return *payload_;
}

container_module::value_container& message::payload() {
	if (!payload_) {
		payload_ = std::make_shared<container_module::value_container>();
	}
	return *payload_;
}

bool message::is_expired() const {
	if (!metadata_.ttl.has_value()) {
		return false;
	}

	auto now = std::chrono::system_clock::now();
	auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
		now - metadata_.timestamp);

	return elapsed >= metadata_.ttl.value();
}

std::chrono::milliseconds message::age() const {
	auto now = std::chrono::system_clock::now();
	return std::chrono::duration_cast<std::chrono::milliseconds>(
		now - metadata_.timestamp);
}

common::Result<std::vector<uint8_t>> message::serialize() const {
	// TODO: Implement proper serialization
	// For now, return a placeholder implementation with minimal data
	std::vector<uint8_t> result;

	// Add a placeholder byte to indicate serialization format version
	result.push_back(0x01);  // Format version 1

	// Add topic length and topic bytes
	const auto& topic = metadata_.topic;
	result.push_back(static_cast<uint8_t>(topic.size()));
	result.insert(result.end(), topic.begin(), topic.end());

	// Serialize metadata
	// This is a simplified implementation - in production,
	// use a proper serialization library like Protocol Buffers or MessagePack

	return common::ok(std::move(result));
}

common::Result<message> message::deserialize(const std::vector<uint8_t>& data) {
	// TODO: Implement proper deserialization
	// For now, return a default message
	if (data.empty()) {
		return common::Result<message>::err(
			make_typed_error_code(messaging_error_category::invalid_message));
	}

	message msg;
	return common::ok(std::move(msg));
}

// ============================================================================
// message_builder implementation
// ============================================================================

message_builder::message_builder() : msg_() {
}

void message_builder::ensure_ready() {
	if (needs_reset_) {
		msg_ = message();
		needs_reset_ = false;
	}
}

message_builder& message_builder::topic(std::string topic) {
	ensure_ready();
	msg_.metadata_.topic = std::move(topic);
	return *this;
}

message_builder& message_builder::source(std::string source) {
	ensure_ready();
	msg_.metadata_.source = std::move(source);
	return *this;
}

message_builder& message_builder::target(std::string target) {
	ensure_ready();
	msg_.metadata_.target = std::move(target);
	return *this;
}

message_builder& message_builder::type(message_type type) {
	ensure_ready();
	msg_.metadata_.type = type;
	return *this;
}

message_builder& message_builder::priority(message_priority priority) {
	ensure_ready();
	msg_.metadata_.priority = priority;
	return *this;
}

message_builder& message_builder::ttl(std::chrono::milliseconds ttl) {
	ensure_ready();
	msg_.metadata_.ttl = ttl;
	return *this;
}

message_builder& message_builder::correlation_id(std::string id) {
	ensure_ready();
	msg_.metadata_.correlation_id = std::move(id);
	return *this;
}

message_builder& message_builder::trace_id(std::string id) {
	ensure_ready();
	msg_.metadata_.trace_id = std::move(id);
	return *this;
}

message_builder& message_builder::header(std::string key, std::string value) {
	ensure_ready();
	msg_.metadata_.headers[std::move(key)] = std::move(value);
	return *this;
}

message_builder& message_builder::payload(
	std::shared_ptr<container_module::value_container> payload) {
	ensure_ready();
	msg_.payload_ = std::move(payload);
	return *this;
}

common::Result<message> message_builder::build() {
	ensure_ready();

	// Validate the message
	if (msg_.metadata_.topic.empty()) {
		return common::Result<message>::err(
			make_typed_error_code(messaging_error_category::invalid_message));
	}

	message result = std::move(msg_);
	// Defer re-initialization until the builder is reused
	needs_reset_ = true;

	return common::ok(std::move(result));
}

}  // namespace kcenon::messaging
