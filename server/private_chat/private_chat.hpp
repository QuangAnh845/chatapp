#pragma once

#include "common/protocol.hpp"
#include "server/sessions/session_registry.hpp"

#include <chrono>
#include <map>
#include <string>
#include <vector>

namespace chat {

struct ChatEvent {
    std::vector<std::string> recipients;
    std::string type;
    Json payload;
};

struct ChatAction {
    Json response;
    std::vector<ChatEvent> events;
};

// All operations run on the network loop, including timeout and disconnect cleanup.
class PrivateChatService {
public:
    PrivateChatService();
    using Clock = std::chrono::steady_clock;
    static bool handles(const std::string& type);
    ChatAction handle(const UserIdentity& actor, const Json& request,
                      const std::vector<UserIdentity>& online, Clock::time_point now = Clock::now());
    std::vector<ChatEvent> expire(Clock::time_point now = Clock::now());
    std::vector<ChatEvent> disconnect(const std::string& user_id, const std::string& reason);

private:
    struct Invitation {
        std::string id;
        UserIdentity from;
        UserIdentity to;
        Clock::time_point deadline;
    };
    struct Conversation { std::string id; UserIdentity first; UserIdentity second; };
    bool busy(const std::string& user_id) const;
    std::map<std::string, Invitation> invitations_;
    std::map<std::string, Conversation> conversations_;
    std::uint64_t next_invitation_ = 1;
    std::uint64_t next_conversation_ = 1;
    std::uint64_t next_message_ = 1;
    std::string message_prefix_;
};

}  // namespace chat
