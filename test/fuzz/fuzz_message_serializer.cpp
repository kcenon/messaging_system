/**
 * @file fuzz_message_serializer.cpp
 * @brief libFuzzer target for messaging_system message_serializer
 */

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <kcenon/messaging/serialization/message_serializer.h>

using namespace kcenon::messaging::serialization;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    std::vector<uint8_t> bytes(data, data + size);
    std::string text(reinterpret_cast<const char*>(data), size);

    message_serializer binary_ser(serialization_format::binary);
    try {
        auto c = binary_ser.deserialize_container(bytes);
        if (c.is_ok() && c.value()) {
            (void)binary_ser.serialize(c.value());
        }
    } catch (const std::exception&) {
    } catch (...) {
    }

    try {
        auto m = binary_ser.deserialize_message(bytes);
        if (m.is_ok()) {
            (void)binary_ser.serialize(m.value());
        }
    } catch (const std::exception&) {
    } catch (...) {
    }

    try {
        (void)binary_ser.batch_deserialize(bytes);
    } catch (const std::exception&) {
    } catch (...) {
    }

    try {
        (void)binary_ser.deserialize_container(text);
    } catch (const std::exception&) {
    } catch (...) {
    }

    message_serializer json_ser(serialization_format::json);
    try {
        auto j = json_ser.from_json(text);
        if (j.is_ok() && j.value()) {
            (void)json_ser.to_json(j.value());
        }
    } catch (const std::exception&) {
    } catch (...) {
    }

    return 0;
}
