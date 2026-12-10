#pragma once

#include "common/socket.hpp"
#include "server/sessions/session_registry.hpp"

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace chat::storage { class AccountStore; }

namespace chat {

struct AuthResult {
    ConnectionId connection_id;
    std::optional<UserIdentity> user;
    bool internal_error = false;
};

class AuthWorker {
public:
    explicit AuthWorker(const std::string& database_path);
    ~AuthWorker();
    AuthWorker(const AuthWorker&) = delete;
    AuthWorker& operator=(const AuthWorker&) = delete;

    int notification_fd() const noexcept { return read_pipe_.get(); }
    bool submit(ConnectionId id, std::string username, std::string password);
    std::vector<AuthResult> take_results();

private:
    struct Job { ConnectionId id; std::string username; std::string password; };
    void work(storage::AccountStore& accounts, const std::string& dummy_hash);
    UniqueFd read_pipe_;
    UniqueFd write_pipe_;
    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable available_;
    std::deque<Job> jobs_;
    std::vector<AuthResult> results_;
    std::size_t outstanding_ = 0;
    bool stopping_ = false;
};

}  // namespace chat
