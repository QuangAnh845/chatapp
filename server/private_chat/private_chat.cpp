#include "server/private_chat/private_chat.hpp"

#include <algorithm>
#include <array>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <utility>
#include <sodium.h>
#include <stdexcept>

namespace chat {
namespace {

Json identity(const UserIdentity& user) {
    return {{"user_id", user.id}, {"username", user.username}};
}

std::string timestamp(std::chrono::system_clock::time_point time = std::chrono::system_clock::now()) {
    const auto raw = std::chrono::system_clock::to_time_t(time);
    std::tm utc{};
    ::gmtime_r(&raw, &utc);
    std::ostringstream result;
    result << std::put_time(&utc, "%Y-%m-%dT%H:%M:%SZ");
    return result.str();
}

bool valid_id(const Json& payload, const char* key) {
    if (!payload.contains(key) || !payload[key].is_string()) return false;
    const auto& value = payload[key].get_ref<const std::string&>();
    return !value.empty() && value.size() <= 64;
}

}  // namespace

PrivateChatService::PrivateChatService() {
    if (sodium_init() < 0) throw std::runtime_error("cannot initialize message IDs");
    std::array<unsigned char, 16> bytes{};
    std::array<char, 33> hex{};
    randombytes_buf(bytes.data(), bytes.size());
    sodium_bin2hex(hex.data(), hex.size(), bytes.data(), bytes.size());
    message_prefix_ = "pm_" + std::string(hex.data()) + "_";
}

bool PrivateChatService::handles(const std::string& type) {
    return type == "CHAT_REQUEST" || type == "CHAT_ACCEPT" || type == "CHAT_REJECT" ||
           type == "CHAT_END" || type == "PRIVATE_MESSAGE";
}

bool PrivateChatService::busy(const std::string& id) const {
    for (const auto& [key, invite] : invitations_) {
        (void)key;
        if (invite.from.id == id || invite.to.id == id) return true;
    }
    for (const auto& [key, conversation] : conversations_) {
        (void)key;
        if (conversation.first.id == id || conversation.second.id == id) return true;
    }
    return false;
}

ChatAction PrivateChatService::handle(const UserIdentity& actor, const Json& request,
                                    const std::vector<UserIdentity>& online, Clock::time_point now) {
    ChatAction action{Json{}, expire(now)};
    const auto& payload = request["payload"];
    const auto type = request["type"].get<std::string>();
    const auto error = [&](const char* code, const char* message) {
        action.response = make_error(request["request_id"], code, message);
    };
    const auto ok = [&](const Json& result = Json::object()) {
        action.response = make_response(request, result);
    };

    if (type == "CHAT_REQUEST") {
        if (!valid_id(payload, "target_user_id")) {
            error("INVALID_REQUEST", "target_user_id is required");
        } else {
            const auto target_id = payload["target_user_id"].get<std::string>();
            const auto target = std::find_if(online.begin(), online.end(), [&](const auto& user) { return user.id == target_id; });
            if (target_id == actor.id) error("SELF_TARGET", "cannot invite yourself");
            else if (target == online.end()) error("USER_OFFLINE", "user is offline");
            else if (busy(actor.id) || busy(target_id)) error("BUSY", "a user already has a conversation or invitation");
            else {
                const auto id = "cr" + std::to_string(next_invitation_++);
                const auto expires_at = timestamp(std::chrono::system_clock::now() + std::chrono::seconds(60));
                invitations_.emplace(id, Invitation{id, actor, *target, now + std::chrono::seconds(60)});
                ok({{"chat_request_id", id}, {"expires_at", expires_at}});
                action.events.push_back({{target_id}, "CHAT_REQUESTED",
                    {{"chat_request_id", id}, {"from_user", identity(actor)}, {"expires_at", expires_at}}});
            }
        }
    } else if (type == "CHAT_ACCEPT" || type == "CHAT_REJECT") {
        if (!valid_id(payload, "chat_request_id")) {
            error("INVALID_REQUEST", "chat_request_id is required");
        } else {
            const auto found = invitations_.find(payload["chat_request_id"].get<std::string>());
            if (found == invitations_.end()) error("NOT_FOUND", "invitation no longer exists");
            else if (found->second.to.id != actor.id) error("FORBIDDEN", "only the recipient can respond");
            else {
                const auto invite = found->second;
                invitations_.erase(found);
                if (type == "CHAT_ACCEPT") {
                    const auto id = "c" + std::to_string(next_conversation_++);
                    conversations_.emplace(id, Conversation{id, invite.from, invite.to});
                    ok({{"conversation_id", id}});
                    action.events.push_back({{invite.from.id, invite.to.id}, "CHAT_STARTED",
                        {{"conversation_id", id}, {"users", Json::array({identity(invite.from), identity(invite.to)})}}});
                } else {
                    ok();
                    action.events.push_back({{invite.from.id, invite.to.id}, "CHAT_REQUEST_CLOSED",
                        {{"chat_request_id", invite.id}, {"reason", "rejected"}}});
                }
            }
        }
    } else if (type == "PRIVATE_MESSAGE") {
        if (!valid_id(payload, "conversation_id") || !payload.contains("text") || !payload["text"].is_string()) {
            error("INVALID_REQUEST", "conversation_id and text are required");
        } else {
            const auto& text = payload["text"].get_ref<const std::string&>();
            const auto found = conversations_.find(payload["conversation_id"].get<std::string>());
            if (text.empty() || text.size() > 4096 || text.find_first_not_of(" \t\n\r\f\v") == std::string::npos) {
                error("INVALID_REQUEST", "text must contain 1..4096 UTF-8 bytes and not be blank");
            } else if (found == conversations_.end()) error("NOT_FOUND", "conversation no longer exists");
            else if (found->second.first.id != actor.id && found->second.second.id != actor.id) {
                error("FORBIDDEN", "not a participant in this conversation");
            } else {
                const auto& conversation = found->second;
                const auto id = message_prefix_ + std::to_string(next_message_++);
                const auto time = timestamp();
                ok({{"message_id", id}, {"accepted_at", time}});
                action.events.push_back({{conversation.first.id, conversation.second.id}, "PRIVATE_MESSAGE",
                    {{"conversation_id", conversation.id}, {"message_id", id}, {"sender", identity(actor)},
                     {"text", text}, {"sent_at", time}}});
            }
        }
    } else if (type == "CHAT_END") {
        const bool has_conversation = payload.contains("conversation_id");
        const bool has_invitation = payload.contains("chat_request_id");
        if (has_conversation == has_invitation ||
            !valid_id(payload, has_conversation ? "conversation_id" : "chat_request_id")) {
            error("INVALID_REQUEST", "provide exactly one conversation_id or chat_request_id");
        } else if (has_invitation) {
            const auto found = invitations_.find(payload["chat_request_id"].get<std::string>());
            if (found == invitations_.end()) error("NOT_FOUND", "invitation no longer exists");
            else if (found->second.from.id != actor.id) error("FORBIDDEN", "only the sender can cancel an invitation");
            else {
                const auto invite = found->second;
                invitations_.erase(found);
                ok();
                action.events.push_back({{invite.from.id, invite.to.id}, "CHAT_REQUEST_CLOSED",
                    {{"chat_request_id", invite.id}, {"reason", "cancelled"}}});
            }
        } else {
            const auto found = conversations_.find(payload["conversation_id"].get<std::string>());
            if (found == conversations_.end()) error("NOT_FOUND", "conversation no longer exists");
            else if (found->second.first.id != actor.id && found->second.second.id != actor.id) {
                error("FORBIDDEN", "not a participant in this conversation");
            } else {
                const auto conversation = found->second;
                conversations_.erase(found);
                ok();
                action.events.push_back({{conversation.first.id, conversation.second.id}, "CHAT_ENDED",
                    {{"conversation_id", conversation.id}, {"ended_by", actor.id}, {"reason", "user_ended"}}});
            }
        }
    } else error("UNKNOWN_TYPE", "unknown private chat operation");
    return action;
}

std::vector<ChatEvent> PrivateChatService::expire(Clock::time_point now) {
    std::vector<ChatEvent> events;
    for (auto it = invitations_.begin(); it != invitations_.end();) {
        if (it->second.deadline > now) { ++it; continue; }
        const auto& invite = it->second;
        events.push_back({{invite.from.id, invite.to.id}, "CHAT_REQUEST_CLOSED",
            {{"chat_request_id", invite.id}, {"reason", "expired"}}});
        it = invitations_.erase(it);
    }
    return events;
}

std::vector<ChatEvent> PrivateChatService::disconnect(const std::string& user_id, const std::string& reason) {
    std::vector<ChatEvent> events;
    for (auto it = invitations_.begin(); it != invitations_.end();) {
        const auto& invite = it->second;
        if (invite.from.id != user_id && invite.to.id != user_id) { ++it; continue; }
        events.push_back({{invite.from.id, invite.to.id}, "CHAT_REQUEST_CLOSED",
            {{"chat_request_id", invite.id}, {"reason", reason}}});
        it = invitations_.erase(it);
    }
    for (auto it = conversations_.begin(); it != conversations_.end();) {
        const auto& conversation = it->second;
        if (conversation.first.id != user_id && conversation.second.id != user_id) { ++it; continue; }
        events.push_back({{conversation.first.id, conversation.second.id}, "CHAT_ENDED",
            {{"conversation_id", conversation.id}, {"ended_by", user_id}, {"reason", reason}}});
        it = conversations_.erase(it);
    }
    return events;
}

}  // namespace chat
