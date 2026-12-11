#pragma once

#include "common/protocol.hpp"
#include "common/socket.hpp"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace chat {

enum class HistoryOperation {
    Append, List, Read, MarkRead, Search, FriendRequest, FriendRespond, FriendRequests,
    GroupCreate, GroupList, GroupMembers, GroupInvite, GroupInvites, GroupAccept,
    GroupReject, GroupLeave, GroupMessage, GroupHistory, GroupMarkRead
};
struct UserEvent {
    std::vector<std::string> recipients;
    std::string type;
    Json payload;
};
struct HistoryResult {
    std::uint64_t ticket;
    Json result;
    std::string error;
    std::vector<UserEvent> events{};
};

// Owns its SQLite connection. Only the network loop submits/takes results.
class HistoryWorker {
public:
    explicit HistoryWorker(const std::string& database_path);
    ~HistoryWorker();
    HistoryWorker(const HistoryWorker&) = delete;
    HistoryWorker& operator=(const HistoryWorker&) = delete;
    int notification_fd() const noexcept { return read_pipe_.get(); }
    bool has_capacity();
    bool submit(std::uint64_t ticket, HistoryOperation operation, std::string actor, Json payload);
    std::vector<HistoryResult> take_results();

private:
    struct Job { std::uint64_t ticket; HistoryOperation operation; std::string actor; Json payload; };
    UniqueFd read_pipe_, write_pipe_;
    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable available_;
    std::deque<Job> jobs_;
    std::vector<HistoryResult> results_;
    std::size_t outstanding_ = 0;
    bool stopping_ = false;
};

}  // namespace chat
