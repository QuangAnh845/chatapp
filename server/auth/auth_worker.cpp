#include "server/auth/auth_worker.hpp"

#include "server/auth/password.hpp"
#include "server/storage/account_store.hpp"

#include <cerrno>
#include <fcntl.h>
#include <future>
#include <memory>
#include <sodium.h>
#include <stdexcept>
#include <unistd.h>
#include <utility>

namespace chat {

AuthWorker::AuthWorker(const std::string& database_path) {
    int pipes[2];
    if (::pipe2(pipes, O_NONBLOCK | O_CLOEXEC) < 0) {
        throw std::runtime_error("cannot create authentication notification pipe");
    }
    read_pipe_.reset(pipes[0]);
    write_pipe_.reset(pipes[1]);
    std::promise<void> ready;
    auto initialized = ready.get_future();
    thread_ = std::thread([this, database_path, signal = std::move(ready)]() mutable {
        std::unique_ptr<storage::AccountStore> accounts;
        std::string dummy_hash;
        try {
            auth::initialize_sodium();
            accounts = std::make_unique<storage::AccountStore>(database_path);
            dummy_hash = auth::hash_password("unused-dummy-password");
        } catch (...) {
            signal.set_exception(std::current_exception());
            return;
        }
        signal.set_value();
        work(*accounts, dummy_hash);
    });
    try {
        initialized.get();
    } catch (...) {
        thread_.join();
        throw;
    }
}

AuthWorker::~AuthWorker() {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        for (auto& job : jobs_) {
            ::sodium_memzero(job.password.data(), job.password.size());
        }
        jobs_.clear();
    }
    available_.notify_one();
    thread_.join();
}

bool AuthWorker::submit(ConnectionId id, std::string username, std::string password) {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        // Count running work and results awaiting the network loop as well.
        if (stopping_ || outstanding_ >= 32) {
            ::sodium_memzero(password.data(), password.size());
            return false;
        }
        jobs_.push_back({id, std::move(username), std::move(password)});
        ++outstanding_;
    }
    available_.notify_one();
    return true;
}

void AuthWorker::work(storage::AccountStore& accounts, const std::string& dummy_hash) {
    // Verify unknown usernames too, so lookup misses still perform a password hash.
    while (true) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            available_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
            if (stopping_) {
                return;
            }
            job = std::move(jobs_.front());
            jobs_.pop_front();
        }
        AuthResult result{job.id, std::nullopt, false};
        try {
            const auto account = accounts.find_by_username(job.username);
            const bool valid = auth::verify_password(job.password, account ? account->password_hash : dummy_hash);
            if (account && valid) {
                result.user = UserIdentity{account->id, account->username};
            }
        } catch (const std::exception&) {
            result.internal_error = true;
        }
        ::sodium_memzero(job.password.data(), job.password.size());
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            results_.push_back(std::move(result));
        }
        const char byte = 1;
        while (::write(write_pipe_.get(), &byte, 1) < 0 && errno == EINTR) {}
        // EAGAIN means the pipe is already readable; the result remains queued.
    }
}

std::vector<AuthResult> AuthWorker::take_results() {
    char buffer[128];
    while (true) {
        const auto received = ::read(read_pipe_.get(), buffer, sizeof(buffer));
        if (received > 0 || (received < 0 && errno == EINTR)) {
            continue;
        }
        break;
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    std::vector<AuthResult> results;
    results.swap(results_);
    outstanding_ -= results.size();
    return results;
}

}  // namespace chat
