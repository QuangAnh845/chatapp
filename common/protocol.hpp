#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

namespace chat {

using Json = nlohmann::json;
inline constexpr int kProtocolVersion = 1;

// Bounds JSON nesting before the parser/serializer can exhaust the stack.
// Malformed JSON, invalid UTF-8 and numeric overflow throw std::invalid_argument.
Json parse_json(std::string_view data);

// Empty return value means valid. A request always has an object payload.
std::string validate_request(const Json& message);
Json request_id_of(const Json& message);
Json make_response(const Json& request, const Json& result);
Json make_error(const Json& request_id, const std::string& code, const std::string& message);
Json make_hello();
bool is_planned_operation(const std::string& type);

}  // namespace chat
