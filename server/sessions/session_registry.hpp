#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace chat {

using ConnectionId = std::uint64_t;
enum class SessionState { Connected, Authenticating, Authenticated, Closing };

struct UserIdentity {
    std::string id;
    std::string username;
};

struct Session {
    ConnectionId id;
    SessionState state = SessionState::Connected;
    std::optional<UserIdentity> user;
};

enum class AuthOutcome { Accepted, AlreadyOnline, Stale };

// Owned exclusively by the server's network loop. IDs never reuse socket FDs.
class SessionRegistry {
public:
    ConnectionId open();
    const Session* find(ConnectionId id) const;
    bool begin_auth(ConnectionId id);
    bool fail_auth(ConnectionId id);
    AuthOutcome authenticate(ConnectionId id, UserIdentity user);
    // Detaches the user once while allowing queued responses to drain.
    std::optional<UserIdentity> begin_close(ConnectionId id);
    std::optional<UserIdentity> disconnect(ConnectionId id);
    std::vector<UserIdentity> online_users(ConnectionId exclude = 0) const;

private:
    ConnectionId next_id_ = 1;
    std::map<ConnectionId, Session> sessions_;
    std::map<std::string, ConnectionId> online_;
};

}  // namespace chat
