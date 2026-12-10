#include "common/protocol.hpp"

#include <array>
#include <stdexcept>

namespace chat {

Json parse_json(std::string_view data) {
    try {
        return Json::parse(data.begin(), data.end(), [](int depth, Json::parse_event_t, Json&) {
            if (depth > 32) {
                throw std::invalid_argument("JSON nesting exceeds 32 levels");
            }
            return true;
        });
    } catch (const Json::exception&) {
        throw std::invalid_argument("invalid JSON, UTF-8 or number");
    }
}

std::string validate_request(const Json& message) {
    if (!message.is_object()) {
        return "request must be a JSON object";
    }
    if (!message.contains("version") || !message["version"].is_number_integer() ||
        message["version"] != kProtocolVersion) {
        return "version must be integer 1";
    }
    if (!message.contains("type") || !message["type"].is_string() ||
        message["type"].get_ref<const std::string&>().empty() ||
        message["type"].get_ref<const std::string&>().size() > 64) {
        return "type must be a string of 1..64 bytes";
    }
    const auto id = request_id_of(message);
    if (id.is_null()) {
        return "request_id must be a string of 1..64 bytes";
    }
    if (!message.contains("payload") || !message["payload"].is_object()) {
        return "payload must be an object";
    }
    return {};
}

Json request_id_of(const Json& message) {
    if (message.is_object() && message.contains("request_id") && message["request_id"].is_string()) {
        const auto& id = message["request_id"].get_ref<const std::string&>();
        if (!id.empty() && id.size() <= 64) {
            return id;
        }
    }
    return nullptr;
}

Json make_response(const Json& request, const Json& result) {
    return {{"version", kProtocolVersion}, {"type", "RESPONSE"},
            {"request_id", request["request_id"]},
            {"payload", {{"operation", request["type"]}, {"result", result}}}};
}

Json make_error(const Json& request_id, const std::string& code, const std::string& message) {
    return {{"version", kProtocolVersion}, {"type", "ERROR"}, {"request_id", request_id},
            {"payload", {{"code", code}, {"message", message}}}};
}

Json make_hello() {
    return {{"version", kProtocolVersion}, {"type", "HELLO"}, {"event_id", "hello"},
            {"payload", {{"server", "chatapp"}, {"stage", "private_chat"},
                         {"max_payload_bytes", 65536},
                         {"implemented_operations", Json::array({"PING", "ECHO", "LOGIN", "LOGOUT", "ONLINE_LIST",
                             "CHAT_REQUEST", "CHAT_ACCEPT", "CHAT_REJECT", "PRIVATE_MESSAGE", "CHAT_END", "CHAT_LIST", "CHAT_HISTORY"})}}}};
}

bool is_planned_operation(const std::string& type) {
    static constexpr std::array<const char*, 19> operations = {
        "LOGIN", "LOGOUT", "ONLINE_LIST", "CHAT_REQUEST", "CHAT_ACCEPT", "CHAT_REJECT",
        "PRIVATE_MESSAGE", "CHAT_END", "GROUP_CREATE", "GROUP_LIST", "GROUP_INVITE",
        "GROUP_INVITE_ACCEPT", "GROUP_INVITE_REJECT", "GROUP_MEMBERS", "GROUP_LEAVE",
        "GROUP_MESSAGE", "PONG", "CHAT_LIST", "CHAT_HISTORY"};
    for (const auto* operation : operations) {
        if (type == operation) {
            return true;
        }
    }
    return false;
}

}  // namespace chat
