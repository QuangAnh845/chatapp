#include "server/sessions/session_registry.hpp"

#include <utility>
#include <algorithm>

namespace chat {

ConnectionId SessionRegistry::open() {
    const auto id = next_id_++;
    sessions_.emplace(id, Session{id, SessionState::Connected, std::nullopt});
    return id;
}

const Session* SessionRegistry::find(ConnectionId id) const {
    const auto found = sessions_.find(id);
    return found == sessions_.end() ? nullptr : &found->second;
}

bool SessionRegistry::begin_auth(ConnectionId id) {
    const auto found = sessions_.find(id);
    if (found == sessions_.end() || found->second.state != SessionState::Connected) {
        return false;
    }
    found->second.state = SessionState::Authenticating;
    return true;
}

bool SessionRegistry::fail_auth(ConnectionId id) {
    const auto found = sessions_.find(id);
    if (found == sessions_.end() || found->second.state != SessionState::Authenticating) {
        return false;
    }
    found->second.state = SessionState::Connected;
    return true;
}

AuthOutcome SessionRegistry::authenticate(ConnectionId id, UserIdentity user) {
    const auto found = sessions_.find(id);
    if (found == sessions_.end() || found->second.state != SessionState::Authenticating) {
        return AuthOutcome::Stale;
    }
    if (online_.count(user.id)) {
        found->second.state = SessionState::Connected;
        return AuthOutcome::AlreadyOnline;
    }
    online_.emplace(user.id, id);
    found->second.user = std::move(user);
    found->second.state = SessionState::Authenticated;
    return AuthOutcome::Accepted;
}

std::optional<UserIdentity> SessionRegistry::begin_close(ConnectionId id) {
    const auto found = sessions_.find(id);
    if (found == sessions_.end()) {
        return std::nullopt;
    }
    auto user = std::move(found->second.user);
    found->second.user.reset();
    found->second.state = SessionState::Closing;
    if (user) {
        online_.erase(user->id);
    }
    return user;
}

std::optional<UserIdentity> SessionRegistry::disconnect(ConnectionId id) {
    auto user = begin_close(id);
    sessions_.erase(id);
    return user;
}

std::vector<UserIdentity> SessionRegistry::online_users(ConnectionId exclude) const {
    std::vector<UserIdentity> users;
    for (const auto& [id, session] : sessions_) {
        if (id != exclude && session.state == SessionState::Authenticated && session.user) {
            users.push_back(*session.user);
        }
    }
    std::sort(users.begin(), users.end(), [](const auto& left, const auto& right) {
        return left.username < right.username;
    });
    return users;
}

}  // namespace chat
