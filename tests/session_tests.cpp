#include "server/sessions/session_registry.hpp"

#include <iostream>
#include <stdexcept>

void check(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

int main() {
    try {
        chat::SessionRegistry sessions;
        const auto first = sessions.open();
        const auto second = sessions.open();
        check(first != second, "connection IDs collide");
        check(sessions.find(first)->state == chat::SessionState::Connected, "wrong initial state");
        check(sessions.begin_auth(first), "cannot start authentication");
        check(!sessions.begin_auth(first), "authentication started twice");
        check(sessions.fail_auth(first), "failed authentication did not reset session");
        check(sessions.begin_auth(first), "cannot retry authentication");
        check(sessions.begin_auth(second), "cannot authenticate second session");
        const chat::UserIdentity alice{"u1", "alice"};
        check(sessions.authenticate(first, alice) == chat::AuthOutcome::Accepted, "login failed");
        check(sessions.online_users().size() == 1, "online snapshot missing user");
        check(sessions.online_users(first).empty(), "online snapshot includes self");
        check(sessions.authenticate(second, alice) == chat::AuthOutcome::AlreadyOnline, "duplicate login accepted");
        check(sessions.find(second)->state == chat::SessionState::Connected, "duplicate login cannot retry");
        check(sessions.begin_close(first)->id == "u1", "logout lost identity");
        check(!sessions.begin_close(first), "logout detached twice");
        check(sessions.online_users().empty(), "closing session still online");
        check(!sessions.begin_auth(first), "closing session accepted authentication");
        check(sessions.begin_auth(second), "second session cannot retry");
        check(sessions.authenticate(second, alice) == chat::AuthOutcome::Accepted, "logout did not release user");
        check(sessions.disconnect(second)->id == "u1", "disconnect did not release user");
        check(!sessions.find(second), "disconnected session retained");
        const auto replacement = sessions.open();
        check(replacement != second, "connection ID reused");
        check(sessions.begin_auth(replacement), "replacement auth failed");
        check(sessions.authenticate(second, alice) == chat::AuthOutcome::Stale, "late result applied to new session");
        check(sessions.authenticate(replacement, alice) == chat::AuthOutcome::Accepted, "stale result claimed user");
        check(!sessions.disconnect(second), "repeated disconnect changed state");
        std::cout << "session lifecycle and duplicate login tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
