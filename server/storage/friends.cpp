#include "server/storage/friends.hpp"

#include <algorithm>
#include <memory>
#include <sqlite3.h>
#include <stdexcept>

namespace chat {
namespace {
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
void execute(sqlite3* db, const char* sql) {
    if (sqlite3_exec(db, sql, nullptr, nullptr, nullptr) != SQLITE_OK) throw std::runtime_error("friend database statement failed");
}
Statement prepare(sqlite3* db, const char* sql) {
    sqlite3_stmt* raw = nullptr;
    const auto code = sqlite3_prepare_v2(db, sql, -1, &raw, nullptr);
    Statement statement(raw, sqlite3_finalize);
    if (code != SQLITE_OK) throw std::runtime_error("friend query failed");
    return statement;
}
void bind_text(sqlite3_stmt* statement, int index, const std::string& text) {
    if (sqlite3_bind_text(statement, index, text.data(), static_cast<int>(text.size()), SQLITE_TRANSIENT) != SQLITE_OK) throw std::runtime_error("friend binding failed");
}
bool row(sqlite3_stmt* statement) {
    const auto code = sqlite3_step(statement);
    if (code != SQLITE_ROW && code != SQLITE_DONE) throw std::runtime_error("friend query step failed");
    return code == SQLITE_ROW;
}
std::string column(sqlite3_stmt* statement, int index) {
    const auto* text = sqlite3_column_text(statement, index);
    if (!text) throw std::runtime_error("missing friend column");
    return {reinterpret_cast<const char*>(text), static_cast<std::size_t>(sqlite3_column_bytes(statement, index))};
}
struct Transaction {
    sqlite3* db;
    bool committed = false;
    explicit Transaction(sqlite3* database) : db(database) { execute(db, "BEGIN IMMEDIATE"); }
    ~Transaction() { if (!committed) sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr); }
    void commit() { execute(db, "COMMIT"); committed = true; }
};
Json error(const char* code) { return {{"error_code", code}}; }
Json user(sqlite3* db, const std::string& id) {
    auto query = prepare(db, "SELECT id,username FROM users WHERE id=?1");
    bind_text(query.get(), 1, id);
    if (!row(query.get())) return nullptr;
    return {{"user_id", column(query.get(), 0)}, {"username", column(query.get(), 1)}};
}
std::string friendship(sqlite3* db, const std::string& a, const std::string& b) {
    auto query = prepare(db, "SELECT id FROM friendships WHERE first_id=?1 AND second_id=?2");
    bind_text(query.get(), 1, std::min(a, b));
    bind_text(query.get(), 2, std::max(a, b));
    return row(query.get()) ? column(query.get(), 0) : "";
}
Json pending(sqlite3* db, const std::string& a, const std::string& b) {
    auto query = prepare(db, "SELECT id,from_user,to_user FROM friend_requests WHERE first_id=?1 AND second_id=?2 AND status='pending'");
    bind_text(query.get(), 1, std::min(a, b));
    bind_text(query.get(), 2, std::max(a, b));
    if (!row(query.get())) return nullptr;
    return {{"friend_request_id", column(query.get(), 0)},
        {"from_user", user(db, column(query.get(), 1))}, {"to_user", user(db, column(query.get(), 2))}};
}
bool valid_id(const Json& payload, const char* key) {
    return payload.contains(key) && payload[key].is_string() && !payload[key].get_ref<const std::string&>().empty() && payload[key].get_ref<const std::string&>().size() <= 64;
}
}

void initialize_friends(sqlite3* db) {
    Transaction transaction(db);
    execute(db, R"sql(
        CREATE TABLE IF NOT EXISTS friendships (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            first_id TEXT NOT NULL REFERENCES users(id),
            second_id TEXT NOT NULL REFERENCES users(id),
            UNIQUE(first_id,second_id), CHECK(first_id < second_id)
        );
        CREATE TABLE IF NOT EXISTS friend_requests (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            from_user TEXT NOT NULL REFERENCES users(id),
            to_user TEXT NOT NULL REFERENCES users(id),
            first_id TEXT NOT NULL REFERENCES users(id),
            second_id TEXT NOT NULL REFERENCES users(id),
            status TEXT NOT NULL CHECK(status IN ('pending','accepted','rejected')),
            CHECK(from_user != to_user), CHECK(first_id < second_id)
        );
        CREATE UNIQUE INDEX IF NOT EXISTS friend_pending_pair ON friend_requests(first_id,second_id) WHERE status='pending';
        CREATE INDEX IF NOT EXISTS friend_incoming ON friend_requests(to_user,status);
        CREATE INDEX IF NOT EXISTS friend_outgoing ON friend_requests(from_user,status);
        CREATE TABLE IF NOT EXISTS conversation_reads (
            reader_id TEXT NOT NULL REFERENCES users(id),
            peer_id TEXT NOT NULL REFERENCES users(id),
            last_read_seq INTEGER NOT NULL CHECK(last_read_seq >= 0),
            PRIMARY KEY(reader_id,peer_id), CHECK(reader_id != peer_id)
        );
        CREATE TABLE IF NOT EXISTS schema_migrations (name TEXT PRIMARY KEY);
        INSERT OR IGNORE INTO friendships(first_id,second_id)
            SELECT DISTINCT min(sender_id,recipient_id),max(sender_id,recipient_id) FROM private_messages
            WHERE NOT EXISTS(SELECT 1 FROM schema_migrations WHERE name='friends_v1');
        INSERT OR IGNORE INTO schema_migrations(name) VALUES('friends_v1');
    )sql");
    transaction.commit();
}

Json process_friends(sqlite3* db, HistoryOperation operation, const std::string& actor,
                     const Json& payload, std::vector<UserEvent>& events) {
    if (operation == HistoryOperation::Search) {
        if (!payload.contains("username") || !payload["username"].is_string()) return error("INVALID_REQUEST");
        auto name = payload["username"].get<std::string>();
        if (!name.empty() && name.front() == '@') name.erase(0, 1);
        if (name.size() < 3 || name.size() > 32 || name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos) return error("INVALID_REQUEST");
        auto query = prepare(db, "SELECT id FROM users WHERE username=?1 COLLATE BINARY");
        bind_text(query.get(), 1, name);
        if (!row(query.get())) return {{"user", nullptr}, {"relationship", "none"}};
        const auto id = column(query.get(), 0);
        const auto request = pending(db, actor, id);
        const auto relationship = id == actor ? "self" : !friendship(db, actor, id).empty() ? "friend" :
            request.is_null() ? "none" : request["from_user"]["user_id"] == actor ? "outgoing" : "incoming";
        return {{"user", user(db, id)}, {"relationship", relationship},
            {"friend_request_id", request.is_null() ? Json(nullptr) : request["friend_request_id"]}};
    }
    if (operation == HistoryOperation::List) {
        if (payload.contains("after_user_id") && !valid_id(payload, "after_user_id")) return error("INVALID_REQUEST");
        auto query = prepare(db, R"sql(
            SELECT u.id,u.username,coalesce(m.seq,0),m.sender_id,substr(m.text,1,120),coalesce(r.last_read_seq,0),coalesce(a.id,0)
            FROM users u JOIN friendships f
            ON (f.first_id=?1 AND f.second_id=u.id) OR (f.second_id=?1 AND f.first_id=u.id)
            LEFT JOIN private_messages m ON m.seq =
                max(coalesce((SELECT max(p.seq) FROM private_messages p WHERE p.sender_id=?1 AND p.recipient_id=u.id),0),
                    coalesce((SELECT max(p.seq) FROM private_messages p WHERE p.recipient_id=?1 AND p.sender_id=u.id),0))
            LEFT JOIN conversation_reads r ON r.reader_id=?1 AND r.peer_id=u.id
            LEFT JOIN message_activity a ON a.private_seq=m.seq
            WHERE u.id > ?2 ORDER BY u.id LIMIT 51
        )sql");
        bind_text(query.get(), 1, actor);
        bind_text(query.get(), 2, payload.value("after_user_id", std::string{}));
        auto users = Json::array();
        auto last_message_ids = Json::object();
        auto conversations = Json::object();
        bool more = false;
        while (row(query.get())) {
            if (users.size() == 50) { more = true; break; }
            const auto id = column(query.get(), 0), latest = column(query.get(), 2);
            users.push_back({{"user_id", id}, {"username", column(query.get(), 1)}});
            last_message_ids[id] = latest;
            const Json preview = latest == "0" ? Json(nullptr) : Json{{"history_id", latest},
                {"sender_id", column(query.get(), 3)}, {"text", column(query.get(), 4)}};
            conversations[id] = {{"last_message", preview}, {"read_through", column(query.get(), 5)}, {"activity_id", column(query.get(), 6)}};
        }
        return {{"users", users}, {"last_message_ids", last_message_ids}, {"conversations", conversations},
            {"next_after_user_id", more ? users.back()["user_id"] : Json(nullptr)}};
    }
    if (operation == HistoryOperation::MarkRead) {
        if (!valid_id(payload, "peer_user_id") || !valid_id(payload, "history_id")) return error("INVALID_REQUEST");
        const auto peer = payload["peer_user_id"].get<std::string>(), sequence = payload["history_id"].get<std::string>();
        if (peer == actor) return error("SELF_TARGET");
        if (sequence.size() > 19 || sequence.front() == '0' || sequence.find_first_not_of("0123456789") != std::string::npos ||
            (sequence.size() == 19 && sequence > "9223372036854775807")) return error("INVALID_REQUEST");
        Transaction transaction(db);
        auto message = prepare(db, "SELECT seq FROM private_messages WHERE seq=?1 AND ((sender_id=?2 AND recipient_id=?3) OR (sender_id=?3 AND recipient_id=?2))");
        bind_text(message.get(), 1, sequence); bind_text(message.get(), 2, actor); bind_text(message.get(), 3, peer);
        if (!row(message.get())) return error("NOT_FOUND");
        auto update = prepare(db, R"sql(
            INSERT INTO conversation_reads(reader_id,peer_id,last_read_seq) VALUES(?1,?2,?3)
            ON CONFLICT(reader_id,peer_id) DO UPDATE SET last_read_seq=max(last_read_seq,excluded.last_read_seq)
        )sql");
        bind_text(update.get(), 1, actor); bind_text(update.get(), 2, peer); bind_text(update.get(), 3, sequence); row(update.get());
        auto cursor = prepare(db, "SELECT last_read_seq FROM conversation_reads WHERE reader_id=?1 AND peer_id=?2");
        bind_text(cursor.get(), 1, actor); bind_text(cursor.get(), 2, peer); row(cursor.get());
        const Json result{{"peer_user_id", peer}, {"read_through", column(cursor.get(), 0)}};
        transaction.commit();
        events.push_back({{actor}, "CHAT_READ", result});
        return result;
    }
    if (operation == HistoryOperation::FriendRequests) {
        auto query = prepare(db, "SELECT id,from_user,to_user FROM friend_requests WHERE (from_user=?1 OR to_user=?1) AND status='pending' ORDER BY id");
        bind_text(query.get(), 1, actor);
        auto incoming = Json::array(), outgoing = Json::array();
        while (row(query.get())) {
            Json request{{"friend_request_id", column(query.get(), 0)}, {"from_user", user(db, column(query.get(), 1))}, {"to_user", user(db, column(query.get(), 2))}};
            (request["to_user"]["user_id"] == actor ? incoming : outgoing).push_back(std::move(request));
        }
        return {{"incoming", incoming}, {"outgoing", outgoing}};
    }
    if (operation == HistoryOperation::FriendRequest) {
        if (!valid_id(payload, "target_user_id")) return error("INVALID_REQUEST");
        const auto target = payload["target_user_id"].get<std::string>();
        if (target == actor) return error("SELF_TARGET");
        Transaction transaction(db);
        if (user(db, target).is_null()) return error("NOT_FOUND");
        if (!friendship(db, actor, target).empty()) return error("ALREADY_FRIENDS");
        if (!pending(db, actor, target).is_null()) return error("ALREADY_REQUESTED");
        auto count = prepare(db, "SELECT count(*) FROM friend_requests WHERE status='pending' AND (from_user=?1 OR to_user=?1 OR from_user=?2 OR to_user=?2)");
        bind_text(count.get(), 1, actor);
        bind_text(count.get(), 2, target);
        row(count.get());
        if (sqlite3_column_int(count.get(), 0) >= 50) return error("LIMIT_EXCEEDED");
        auto insert = prepare(db, "INSERT INTO friend_requests(from_user,to_user,first_id,second_id,status) VALUES(?1,?2,?3,?4,'pending')");
        bind_text(insert.get(), 1, actor); bind_text(insert.get(), 2, target);
        bind_text(insert.get(), 3, std::min(actor, target)); bind_text(insert.get(), 4, std::max(actor, target)); row(insert.get());
        const auto result = pending(db, actor, target);
        transaction.commit();
        events.push_back({{target}, "FRIEND_REQUESTED", result});
        return result;
    }
    if (operation == HistoryOperation::FriendRespond) {
        if (!valid_id(payload, "friend_request_id") || !payload.contains("accept") || !payload["accept"].is_boolean()) return error("INVALID_REQUEST");
        const auto id = payload["friend_request_id"].get<std::string>();
        if (id.size() > 19 || id.front() == '0' || id.find_first_not_of("0123456789") != std::string::npos || (id.size() == 19 && id > "9223372036854775807")) return error("INVALID_REQUEST");
        Transaction transaction(db);
        auto query = prepare(db, "SELECT from_user,to_user FROM friend_requests WHERE id=?1 AND status='pending'");
        bind_text(query.get(), 1, id);
        if (!row(query.get())) return error("NOT_FOUND");
        const auto from = column(query.get(), 0), to = column(query.get(), 1);
        if (to != actor) return error("FORBIDDEN");
        const bool accepted = payload["accept"].get<bool>();
        auto update = prepare(db, "UPDATE friend_requests SET status=?1 WHERE id=?2");
        bind_text(update.get(), 1, accepted ? "accepted" : "rejected"); bind_text(update.get(), 2, id); row(update.get());
        if (accepted) {
            auto insert = prepare(db, "INSERT INTO friendships(first_id,second_id) VALUES(?1,?2)");
            bind_text(insert.get(), 1, std::min(from, to)); bind_text(insert.get(), 2, std::max(from, to)); row(insert.get());
        }
        const Json result{{"friend_request_id", id}, {"users", Json::array({user(db, from), user(db, to)})}};
        transaction.commit();
        events.push_back({{from, to}, accepted ? "FRIEND_ACCEPTED" : "FRIEND_REJECTED", result});
        return result;
    }
    if (operation == HistoryOperation::Append) {
        if (!valid_id(payload, "peer_user_id") || !payload.contains("text") || !payload["text"].is_string()) return error("INVALID_REQUEST");
        const auto peer = payload["peer_user_id"].get<std::string>();
        const auto text = payload["text"].get<std::string>();
        if (peer == actor) return error("SELF_TARGET");
        if (text.empty() || text.size() > 4096 || text.find_first_not_of(" \t\n\r\f\v") == std::string::npos) return error("INVALID_REQUEST");
        const auto conversation = friendship(db, actor, peer);
        if (conversation.empty()) return error("NOT_FRIENDS");
        Transaction transaction(db);
        auto metadata = prepare(db, "SELECT 'pm_' || lower(hex(randomblob(16))), strftime('%Y-%m-%dT%H:%M:%fZ','now')");
        row(metadata.get());
        const auto id = column(metadata.get(), 0), time = column(metadata.get(), 1);
        auto insert = prepare(db, "INSERT INTO private_messages(message_id,conversation_id,sender_id,recipient_id,text,sent_at) VALUES(?1,?2,?3,?4,?5,?6)");
        bind_text(insert.get(), 1, id); bind_text(insert.get(), 2, "dm_" + conversation);
        bind_text(insert.get(), 3, actor); bind_text(insert.get(), 4, peer);
        bind_text(insert.get(), 5, text); bind_text(insert.get(), 6, time); row(insert.get());
        const auto history_id = std::to_string(sqlite3_last_insert_rowid(db));
        auto activity = prepare(db, "INSERT INTO message_activity(private_seq) VALUES(?1)");
        bind_text(activity.get(), 1, history_id); row(activity.get());
        const auto activity_id = std::to_string(sqlite3_last_insert_rowid(db));
        const Json message{{"message_id", id}, {"history_id", history_id}, {"activity_id", activity_id}, {"conversation_id", "dm_" + conversation},
            {"sender", user(db, actor)}, {"recipient", user(db, peer)}, {"text", text}, {"sent_at", time}};
        transaction.commit();
        events.push_back({{actor, peer}, "PRIVATE_MESSAGE", message});
        return {{"message_id", id}, {"accepted_at", time}};
    }
    return error("UNKNOWN_TYPE");
}
}
