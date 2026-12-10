#include "server/storage/history_worker.hpp"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <future>
#include <memory>
#include <sqlite3.h>
#include <stdexcept>
#include <unistd.h>
#include <utility>

namespace chat {
namespace {

using Database = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

void execute(sqlite3* db, const char* sql) {
    if (sqlite3_exec(db, sql, nullptr, nullptr, nullptr) != SQLITE_OK) throw std::runtime_error("history database statement failed");
}

Statement prepare(sqlite3* db, const char* sql) {
    sqlite3_stmt* raw = nullptr;
    const auto code = sqlite3_prepare_v2(db, sql, -1, &raw, nullptr);
    Statement statement(raw, sqlite3_finalize);
    if (code != SQLITE_OK) throw std::runtime_error("history query failed");
    return statement;
}

void bind_text(sqlite3_stmt* statement, int index, const std::string& text) {
    if (sqlite3_bind_text(statement, index, text.data(), static_cast<int>(text.size()), SQLITE_TRANSIENT) != SQLITE_OK) {
        throw std::runtime_error("history binding failed");
    }
}

std::string column(sqlite3_stmt* statement, int index) {
    const auto* text = sqlite3_column_text(statement, index);
    if (!text) throw std::runtime_error("missing history column");
    return {reinterpret_cast<const char*>(text), static_cast<std::size_t>(sqlite3_column_bytes(statement, index))};
}

bool row(sqlite3_stmt* statement) {
    const auto code = sqlite3_step(statement);
    if (code != SQLITE_ROW && code != SQLITE_DONE) throw std::runtime_error("history query step failed");
    return code == SQLITE_ROW;
}

Json process(sqlite3* db, HistoryOperation operation, const std::string& actor, const Json& payload) {
    if (operation == HistoryOperation::Append) {
        auto insert = prepare(db, "INSERT INTO private_messages (message_id,conversation_id,sender_id,recipient_id,text,sent_at) VALUES (?1,?2,?3,?4,?5,?6)");
        bind_text(insert.get(), 1, payload.at("message_id").get<std::string>());
        bind_text(insert.get(), 2, payload.at("conversation_id").get<std::string>());
        bind_text(insert.get(), 3, actor);
        bind_text(insert.get(), 4, payload.at("recipient_id").get<std::string>());
        bind_text(insert.get(), 5, payload.at("text").get<std::string>());
        bind_text(insert.get(), 6, payload.at("sent_at").get<std::string>());
        row(insert.get()); // The implicit transaction commits before acknowledgement.
        return Json::object();
    }
    if (operation == HistoryOperation::List) {
        auto query = prepare(db, R"sql(
            SELECT u.id,u.username FROM users u WHERE u.id > ?2 AND u.id != ?1 AND
            (EXISTS(SELECT 1 FROM private_messages m WHERE m.sender_id=?1 AND m.recipient_id=u.id)
             OR EXISTS(SELECT 1 FROM private_messages m WHERE m.recipient_id=?1 AND m.sender_id=u.id))
            ORDER BY u.id LIMIT 51
        )sql");
        bind_text(query.get(), 1, actor);
        bind_text(query.get(), 2, payload.value("after_user_id", std::string{}));
        auto users = Json::array();
        bool more = false;
        while (row(query.get())) {
            if (users.size() == 50) { more = true; break; }
            users.push_back({{"user_id", column(query.get(), 0)}, {"username", column(query.get(), 1)}});
        }
        return {{"users", users}, {"next_after_user_id", more ? users.back()["user_id"] : Json(nullptr)}};
    }
    const auto peer_id = payload.at("peer_user_id").get<std::string>();
    auto peer_query = prepare(db, "SELECT id,username FROM users WHERE id=?1");
    bind_text(peer_query.get(), 1, peer_id);
    if (!row(peer_query.get())) return {{"error_code", "NOT_FOUND"}};
    const Json peer{{"user_id", column(peer_query.get(), 0)}, {"username", column(peer_query.get(), 1)}};
    auto query = prepare(db, R"sql(
        SELECT m.seq,m.message_id,m.conversation_id,m.sender_id,u.username,m.text,m.sent_at
        FROM private_messages m JOIN users u ON u.id=m.sender_id
        WHERE ((m.sender_id=?1 AND m.recipient_id=?2) OR (m.sender_id=?2 AND m.recipient_id=?1))
        AND (?3='' OR m.seq < CAST(?3 AS INTEGER)) ORDER BY m.seq DESC LIMIT 21
    )sql");
    bind_text(query.get(), 1, actor);
    bind_text(query.get(), 2, peer_id);
    bind_text(query.get(), 3, payload.value("before", std::string{}));
    auto messages = Json::array();
    std::size_t bytes = 0;
    bool more = false;
    while (row(query.get())) {
        Json message{{"history_id", std::to_string(sqlite3_column_int64(query.get(), 0))},
            {"message_id", column(query.get(), 1)}, {"conversation_id", column(query.get(), 2)},
            {"sender", {{"user_id", column(query.get(), 3)}, {"username", column(query.get(), 4)}}},
            {"text", column(query.get(), 5)}, {"sent_at", column(query.get(), 6)}};
        const auto size = message.dump().size() + 1;
        if (messages.size() == 20 || bytes + size > 48000) { more = true; break; }
        bytes += size;
        messages.push_back(std::move(message));
    }
    const Json next = more ? messages.back()["history_id"] : Json(nullptr);
    std::reverse(messages.begin(), messages.end());
    return {{"peer", peer}, {"messages", messages}, {"next_before", next}};
}

}  // namespace

HistoryWorker::HistoryWorker(const std::string& path) {
    int pipes[2];
    if (pipe2(pipes, O_NONBLOCK | O_CLOEXEC) < 0) throw std::runtime_error("cannot create history notification pipe");
    read_pipe_.reset(pipes[0]);
    write_pipe_.reset(pipes[1]);
    std::promise<void> ready;
    auto initialized = ready.get_future();
    thread_ = std::thread([this, path, signal = std::move(ready)]() mutable {
        Database db(nullptr, sqlite3_close);
        try {
            sqlite3* raw = nullptr;
            const auto code = sqlite3_open_v2(path.c_str(), &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
            db.reset(raw);
            if (code != SQLITE_OK) throw std::runtime_error("cannot open history database");
            sqlite3_busy_timeout(db.get(), 2000);
            execute(db.get(), "PRAGMA journal_mode=WAL; PRAGMA synchronous=FULL; PRAGMA foreign_keys=ON;");
            execute(db.get(), R"sql(
                CREATE TABLE IF NOT EXISTS private_messages (
                    seq INTEGER PRIMARY KEY AUTOINCREMENT,
                    message_id TEXT NOT NULL UNIQUE,
                    conversation_id TEXT NOT NULL,
                    sender_id TEXT NOT NULL REFERENCES users(id),
                    recipient_id TEXT NOT NULL REFERENCES users(id),
                    text TEXT NOT NULL CHECK(length(CAST(text AS BLOB)) BETWEEN 1 AND 4096),
                    sent_at TEXT NOT NULL,
                    CHECK(sender_id != recipient_id)
                );
                CREATE INDEX IF NOT EXISTS private_messages_sender ON private_messages(sender_id,recipient_id,seq);
                CREATE INDEX IF NOT EXISTS private_messages_recipient ON private_messages(recipient_id,sender_id,seq);
            )sql");
        } catch (...) { signal.set_exception(std::current_exception()); return; }
        signal.set_value();
        while (true) {
            Job job;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                available_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
                if (jobs_.empty() && stopping_) return; // Drain accepted writes on graceful shutdown.
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }
            HistoryResult result{job.ticket, Json::object(), {}};
            try {
                result.result = process(db.get(), job.operation, job.actor, job.payload);
                if (result.result.contains("error_code")) result.error = result.result["error_code"].get<std::string>();
            } catch (const std::exception&) { result.error = "INTERNAL_ERROR"; }
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                results_.push_back(std::move(result));
            }
            const char byte = 1;
            while (write(write_pipe_.get(), &byte, 1) < 0 && errno == EINTR) {}
        }
    });
    try { initialized.get(); } catch (...) { thread_.join(); throw; }
}

HistoryWorker::~HistoryWorker() {
    { const std::lock_guard<std::mutex> lock(mutex_); stopping_ = true; }
    available_.notify_one();
    thread_.join();
}

bool HistoryWorker::has_capacity() {
    const std::lock_guard<std::mutex> lock(mutex_);
    return !stopping_ && outstanding_ < 32;
}

bool HistoryWorker::submit(std::uint64_t ticket, HistoryOperation operation, std::string actor, Json payload) {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_ || outstanding_ >= 32) return false;
        jobs_.push_back({ticket, operation, std::move(actor), std::move(payload)});
        ++outstanding_;
    }
    available_.notify_one();
    return true;
}

std::vector<HistoryResult> HistoryWorker::take_results() {
    char bytes[128];
    while (true) {
        const auto count = read(read_pipe_.get(), bytes, sizeof(bytes));
        if (count > 0 || (count < 0 && errno == EINTR)) continue;
        break;
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    std::vector<HistoryResult> results;
    results.swap(results_);
    outstanding_ -= results.size();
    return results;
}

}  // namespace chat
