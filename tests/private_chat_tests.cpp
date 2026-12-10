#include "server/private_chat/private_chat.hpp"

#include <iostream>
#include <stdexcept>

void check(bool value, const char* description) {
    if (!value) throw std::runtime_error(description);
}

chat::Json request(const std::string& type, chat::Json payload) {
    return {{"version", 1}, {"type", type}, {"request_id", "test"}, {"payload", std::move(payload)}};
}

int main() {
    try {
        chat::PrivateChatService service;
        const chat::UserIdentity alice{"u1", "alice"}, bob{"u2", "bob"}, charlie{"u3", "charlie"};
        const std::vector<chat::UserIdentity> online{alice, bob, charlie};
        const auto start = chat::PrivateChatService::Clock::now();
        const auto invite = service.handle(alice, request("CHAT_REQUEST", {{"target_user_id", "u2"}}), online, start);
        const auto id = invite.response["payload"]["result"]["chat_request_id"];
        check(invite.events.size() == 1 && invite.events[0].recipients == std::vector<std::string>{"u2"}, "invitation leaked");
        check(service.handle(charlie, request("CHAT_REQUEST", {{"target_user_id", "u1"}}), online, start).response["payload"]["code"] == "BUSY", "pending slot not reserved");
        check(service.expire(start + std::chrono::seconds(59)).empty(), "invitation expired too early");
        const auto expired = service.expire(start + std::chrono::seconds(60));
        check(expired.size() == 1 && expired[0].payload["reason"] == "expired", "deadline boundary incorrect");
        check(service.expire(start + std::chrono::seconds(61)).empty(), "expiration emitted twice");
        check(service.handle(bob, request("CHAT_ACCEPT", {{"chat_request_id", id}}), online).response["payload"]["code"] == "NOT_FOUND", "expired invite accepted");
        const auto second = service.handle(alice, request("CHAT_REQUEST", {{"target_user_id", "u2"}}), online);
        const auto second_id = second.response["payload"]["result"]["chat_request_id"];
        check(service.handle(charlie, request("CHAT_ACCEPT", {{"chat_request_id", second_id}}), online).response["payload"]["code"] == "FORBIDDEN", "outsider accepted invite");
        const auto accepted = service.handle(bob, request("CHAT_ACCEPT", {{"chat_request_id", second_id}}), online);
        const auto conversation = accepted.response["payload"]["result"]["conversation_id"];
        const auto message = service.handle(alice, request("PRIVATE_MESSAGE", {{"conversation_id", conversation}, {"text", u8"Chào Bob 👋"}}), online);
        check(message.events.size() == 1 && message.events[0].recipients.size() == 2, "message recipients wrong");
        check(message.events[0].payload["sender"]["user_id"] == "u1", "sender identity wrong");
        const auto gone = service.disconnect("u2", "socket_error");
        check(gone.size() == 1 && gone[0].type == "CHAT_ENDED", "disconnect did not end conversation");
        check(service.disconnect("u2", "socket_error").empty(), "disconnect emitted twice");
        check(service.handle(alice, request("CHAT_REQUEST", {{"target_user_id", "u3"}}), online).response["type"] == "RESPONSE", "disconnect left sender busy");
        std::cout << "private chat lifecycle, expiry and isolation tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
