#include "server/auth/auth_worker.hpp"

#include <chrono>
#include <iostream>
#include <poll.h>
#include <set>
#include <stdexcept>

void check(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

int main() {
    try {
        chat::AuthWorker worker(":memory:");
        for (chat::ConnectionId id = 1; id <= 32; ++id) {
            check(worker.submit(id, "unknown_user", "UnknownPassword123!"), "queue rejected work before capacity");
        }
        // Completed-but-unread results still count toward the limit.
        check(!worker.submit(33, "unknown_user", "UnknownPassword123!"), "queue exceeded 32 outstanding jobs");
        std::set<chat::ConnectionId> completed;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (completed.size() < 32 && std::chrono::steady_clock::now() < deadline) {
            pollfd notification{worker.notification_fd(), POLLIN, 0};
            if (::poll(&notification, 1, 200) > 0) {
                for (const auto& result : worker.take_results()) {
                    check(!result.user && !result.internal_error, "unexpected authentication result");
                    check(result.connection_id >= 1 && result.connection_id <= 32, "result sent for rejected job");
                    check(completed.insert(result.connection_id).second, "duplicate worker result");
                }
            }
        }
        check(completed.size() == 32, "notification pipe lost a result");
        check(worker.submit(33, "unknown_user", "UnknownPassword123!"), "drained queue did not release capacity");
        // Destruction cancels queued jobs and joins any one running hash safely.
        bool startup_failed = false;
        try {
            chat::AuthWorker invalid("/dev/null/accounts.sqlite3");
        } catch (const std::exception&) {
            startup_failed = true;
        }
        check(startup_failed, "database startup failure was not propagated");
        std::cout << "bounded auth queue, notifications and startup failure tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
