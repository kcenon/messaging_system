#include <kcenon/messaging/core/message.h>
#include <gtest/gtest.h>

#include <chrono>
#include <set>
#include <thread>
#include <unordered_set>
#include <vector>

using namespace kcenon::messaging;

// Test message construction
TEST(MessageTest, DefaultConstruction) {
	message msg;

	EXPECT_FALSE(msg.metadata().id.empty());
	EXPECT_EQ(msg.metadata().type, message_type::event);
	EXPECT_EQ(msg.metadata().priority, message_priority::normal);
	EXPECT_TRUE(msg.metadata().topic.empty());
}

TEST(MessageTest, TopicConstruction) {
	message msg("test.topic");

	EXPECT_EQ(msg.metadata().topic, "test.topic");
	EXPECT_EQ(msg.metadata().type, message_type::event);
	EXPECT_FALSE(msg.metadata().id.empty());
}

TEST(MessageTest, TypeConstruction) {
	message msg("test.topic", message_type::command);

	EXPECT_EQ(msg.metadata().topic, "test.topic");
	EXPECT_EQ(msg.metadata().type, message_type::command);
}

// Test message expiration
TEST(MessageTest, NoExpiration) {
	message msg;
	EXPECT_FALSE(msg.is_expired());
}

TEST(MessageTest, NotExpiredYet) {
	message msg;
	msg.metadata().ttl = std::chrono::milliseconds(1000);
	EXPECT_FALSE(msg.is_expired());
}

TEST(MessageTest, ExpiredMessage) {
	message msg;
	msg.metadata().ttl = std::chrono::milliseconds(10);
	std::this_thread::sleep_for(std::chrono::milliseconds(20));
	EXPECT_TRUE(msg.is_expired());
}

// Test message age
TEST(MessageTest, MessageAge) {
	message msg;
	// Allow headroom for CLOCK_MONOTONIC (sleep_for) vs system_clock (age)
	// truncation and minor NTP slew under continuous soak execution.
	std::this_thread::sleep_for(std::chrono::milliseconds(25));
	auto age = msg.age();
	EXPECT_GE(age.count(), 10);
}

// Test message builder
TEST(MessageBuilderTest, BasicBuild) {
	auto result = message_builder()
					  .topic("test.topic")
					  .type(message_type::command)
					  .priority(message_priority::high)
					  .build();

	ASSERT_FALSE(result.is_err());
	auto msg = result.unwrap();

	EXPECT_EQ(msg.metadata().topic, "test.topic");
	EXPECT_EQ(msg.metadata().type, message_type::command);
	EXPECT_EQ(msg.metadata().priority, message_priority::high);
}

TEST(MessageBuilderTest, WithMetadata) {
	auto result = message_builder()
					  .topic("test.topic")
					  .source("service.a")
					  .target("service.b")
					  .correlation_id("corr-123")
					  .trace_id("trace-456")
					  .ttl(std::chrono::milliseconds(5000))
					  .build();

	ASSERT_FALSE(result.is_err());
	auto msg = result.unwrap();

	EXPECT_EQ(msg.metadata().source, "service.a");
	EXPECT_EQ(msg.metadata().target, "service.b");
	EXPECT_EQ(msg.metadata().correlation_id, "corr-123");
	EXPECT_EQ(msg.metadata().trace_id, "trace-456");
	ASSERT_TRUE(msg.metadata().ttl.has_value());
	EXPECT_EQ(msg.metadata().ttl.value().count(), 5000);
}

TEST(MessageBuilderTest, WithHeaders) {
	auto result = message_builder()
					  .topic("test.topic")
					  .header("key1", "value1")
					  .header("key2", "value2")
					  .build();

	ASSERT_FALSE(result.is_err());
	auto msg = result.unwrap();

	EXPECT_EQ(msg.metadata().headers.size(), 2);
	EXPECT_EQ(msg.metadata().headers.at("key1"), "value1");
	EXPECT_EQ(msg.metadata().headers.at("key2"), "value2");
}

TEST(MessageBuilderTest, EmptyTopicFails) {
	auto result = message_builder()
					  .type(message_type::command)
					  .build();

	EXPECT_TRUE(result.is_err());
}

// Test message priority levels
TEST(MessageTest, PriorityLevels) {
	EXPECT_LT(static_cast<uint8_t>(message_priority::lowest),
			  static_cast<uint8_t>(message_priority::low));
	EXPECT_LT(static_cast<uint8_t>(message_priority::low),
			  static_cast<uint8_t>(message_priority::normal));
	EXPECT_LT(static_cast<uint8_t>(message_priority::normal),
			  static_cast<uint8_t>(message_priority::high));
	EXPECT_LT(static_cast<uint8_t>(message_priority::high),
			  static_cast<uint8_t>(message_priority::highest));
	EXPECT_LT(static_cast<uint8_t>(message_priority::highest),
			  static_cast<uint8_t>(message_priority::critical));
}

// Test serialization/deserialization
TEST(MessageTest, SerializeDeserialize) {
	auto build_result = message_builder()
							.topic("test.topic")
							.source("service.a")
							.type(message_type::command)
							.build();

	ASSERT_FALSE(build_result.is_err());
	auto original = build_result.unwrap();

	auto serialize_result = original.serialize();
	ASSERT_FALSE(serialize_result.is_err());

	auto data = serialize_result.unwrap();

	// Deserialization is not fully implemented yet, but test the API
	auto deserialize_result = message::deserialize(data);
	ASSERT_FALSE(deserialize_result.is_err());
}

TEST(MessageTest, DeserializeEmptyDataFails) {
	std::vector<uint8_t> empty_data;
	auto result = message::deserialize(empty_data);
	EXPECT_TRUE(result.is_err());
}

TEST(MessageTest, LazyPayloadConstAccessPreserved) {
	const message empty_msg("lazy.topic");
	EXPECT_NO_THROW({
		const auto& payload = empty_msg.payload();
		EXPECT_TRUE(payload.empty());
	});

	// Copy of payload-less message also remains readable without throwing
	const message copied_msg = empty_msg;
	EXPECT_TRUE(copied_msg.payload().empty());

	// Mutable payload() lazily allocates and persists values
	message mutable_msg("lazy.mutable");
	mutable_msg.payload().set("key", std::string("val"));
	const message& const_ref = mutable_msg;
	auto fetched = const_ref.payload().get("key");
	ASSERT_TRUE(fetched.has_value());
}

TEST(MessageBuilderTest, LazyResetAllowsSingleUseAndReuse) {
	message_builder builder;

	auto res1 = builder.topic("first.topic")
					   .type(message_type::command)
					   .source("svc.1")
					   .build();
	ASSERT_TRUE(res1.is_ok());
	auto msg1 = res1.unwrap();
	EXPECT_EQ(msg1.metadata().topic, "first.topic");
	EXPECT_EQ(msg1.metadata().type, message_type::command);
	EXPECT_EQ(msg1.metadata().source, "svc.1");

	// Calling build() immediately without re-setting topic must fail validation
	auto empty_res = builder.build();
	EXPECT_TRUE(empty_res.is_err());

	// Reusing builder after build() produces a fresh distinct message
	auto res2 = builder.topic("second.topic").build();
	ASSERT_TRUE(res2.is_ok());
	auto msg2 = res2.unwrap();
	EXPECT_EQ(msg2.metadata().topic, "second.topic");
	EXPECT_EQ(msg2.metadata().type, message_type::event);
	EXPECT_TRUE(msg2.metadata().source.empty());
	EXPECT_NE(msg1.metadata().id, msg2.metadata().id);
}

TEST(MessageTest, ConcurrentMessageIdGenerationUniqueAndValidHex) {
	constexpr int kThreads = 8;
	constexpr int kPerThread = 500;
	std::vector<std::vector<std::string>> per_thread_ids(kThreads);
	std::vector<std::thread> threads;
	threads.reserve(kThreads);

	for (int t = 0; t < kThreads; ++t) {
		threads.emplace_back([&, t]() {
			auto& out = per_thread_ids[static_cast<size_t>(t)];
			out.reserve(kPerThread);
			for (int i = 0; i < kPerThread; ++i) {
				message msg("concurrent.id");
				out.push_back(msg.metadata().id);
			}
		});
	}

	for (auto& th : threads) {
		th.join();
	}

	std::unordered_set<std::string> unique_ids;
	unique_ids.reserve(kThreads * kPerThread);
	for (const auto& vec : per_thread_ids) {
		for (const auto& id : vec) {
			ASSERT_EQ(id.size(), 33u);
			EXPECT_EQ(id[16], '-');
			for (size_t i = 0; i < id.size(); ++i) {
				if (i == 16) {
					continue;
				}
				const char c = id[i];
				EXPECT_TRUE((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
			}
			EXPECT_TRUE(unique_ids.insert(id).second);
		}
	}
	EXPECT_EQ(unique_ids.size(), static_cast<size_t>(kThreads * kPerThread));
}
