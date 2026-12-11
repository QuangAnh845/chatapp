#include "server/storage/groups.hpp"

#include <algorithm>
#include <memory>
#include <sqlite3.h>
#include <stdexcept>

namespace chat {
namespace {
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
void execute(sqlite3* db, const char* sql) {
    if (sqlite3_exec(db, sql, nullptr, nullptr, nullptr) != SQLITE_OK) throw std::runtime_error("group database statement failed");
}
Statement prepare(sqlite3* db, const char* sql) {
    sqlite3_stmt* raw = nullptr;
    const auto code = sqlite3_prepare_v2(db, sql, -1, &raw, nullptr);
    Statement result(raw, sqlite3_finalize);
    if (code != SQLITE_OK) throw std::runtime_error("group query failed");
    return result;
}
void bind_text(sqlite3_stmt* statement, int index, const std::string& value) {
    if (sqlite3_bind_text(statement, index, value.data(), static_cast<int>(value.size()), SQLITE_TRANSIENT) != SQLITE_OK) throw std::runtime_error("group binding failed");
}
bool row(sqlite3_stmt* statement) {
    const auto result = sqlite3_step(statement);
    if (result != SQLITE_ROW && result != SQLITE_DONE) throw std::runtime_error("group query step failed");
    return result == SQLITE_ROW;
}
std::string column(sqlite3_stmt* statement, int index) {
    const auto* value = sqlite3_column_text(statement, index);
    if (!value) throw std::runtime_error("missing group column");
    return {reinterpret_cast<const char*>(value), static_cast<std::size_t>(sqlite3_column_bytes(statement, index))};
}
struct Transaction {
    sqlite3* db;
    bool committed = false;
    explicit Transaction(sqlite3* database) : db(database) { execute(db, "BEGIN IMMEDIATE"); }
    ~Transaction() { if (!committed) sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr); }
    void commit() { execute(db, "COMMIT"); committed = true; }
};
Json error(const char* code) { return {{"error_code", code}}; }
bool valid_id(const Json& payload, const char* field) {
    return payload.contains(field) && payload[field].is_string() && !payload[field].get_ref<const std::string&>().empty() && payload[field].get_ref<const std::string&>().size() <= 64;
}
bool cursor(const std::string& value) {
    return !value.empty() && value.size() <= 19 && value.front() != '0' && value.find_first_not_of("0123456789") == std::string::npos && (value.size() < 19 || value <= "9223372036854775807");
}
bool valid_text(const Json& payload, const char* field, std::size_t limit) {
    if (!payload.contains(field) || !payload[field].is_string()) return false;
    const auto& value = payload[field].get_ref<const std::string&>();
    return !value.empty() && value.size() <= limit && value.find_first_not_of(" \t\r\n\f\v") != std::string::npos;
}
Json user(sqlite3* db, const std::string& id) {
    auto query = prepare(db, "SELECT id,username FROM users WHERE id=?1");
    bind_text(query.get(), 1, id);
    if (!row(query.get())) return nullptr;
    return {{"user_id", column(query.get(), 0)}, {"username", column(query.get(), 1)}};
}
bool member(sqlite3* db, const std::string& group, const std::string& actor) {
    auto query = prepare(db, "SELECT 1 FROM group_members WHERE group_id=?1 AND user_id=?2");
    bind_text(query.get(), 1, group); bind_text(query.get(), 2, actor);
    return row(query.get());
}
int memberships(sqlite3* db, const std::string& actor) {
    auto query = prepare(db, "SELECT count(*) FROM group_members WHERE user_id=?1");
    bind_text(query.get(), 1, actor); row(query.get());
    return sqlite3_column_int(query.get(), 0);
}
Json group_info(sqlite3* db, const std::string& id) {
    auto query = prepare(db, "SELECT id,name,owner_id,(SELECT count(*) FROM group_members WHERE group_id=?1) FROM chat_groups WHERE id=?1");
    bind_text(query.get(), 1, id);
    if (!row(query.get())) return nullptr;
    return {{"group_id", column(query.get(), 0)}, {"name", column(query.get(), 1)},
        {"owner_id", column(query.get(), 2)}, {"member_count", sqlite3_column_int(query.get(), 3)}};
}
Json members(sqlite3* db, const std::string& id) {
    auto query = prepare(db, "SELECT u.id,u.username,m.id FROM group_members m JOIN users u ON u.id=m.user_id WHERE m.group_id=?1 ORDER BY m.id");
    bind_text(query.get(), 1, id);
    auto result = Json::array();
    while (row(query.get())) result.push_back({{"user_id", column(query.get(), 0)}, {"username", column(query.get(), 1)}, {"join_order", column(query.get(), 2)}});
    return result;
}
std::vector<std::string> recipients(const Json& users) {
    std::vector<std::string> result;
    for (const auto& entry : users) result.push_back(entry.at("user_id").get<std::string>());
    return result;
}
Json group_summary(sqlite3* db, const std::string& id, const std::string& actor) {
    auto result = group_info(db, id);
    auto reader = prepare(db, "SELECT last_read_seq FROM group_members WHERE group_id=?1 AND user_id=?2");
    bind_text(reader.get(), 1, id); bind_text(reader.get(), 2, actor);
    if (!row(reader.get())) return nullptr;
    result["read_through"] = column(reader.get(), 0);
    result["activity_id"] = "0";
    result["last_message"] = nullptr;
    auto latest = prepare(db, "SELECT m.seq,m.sender_id,u.username,substr(m.text,1,120),coalesce(a.id,0) FROM group_messages m JOIN users u ON u.id=m.sender_id LEFT JOIN message_activity a ON a.group_seq=m.seq WHERE m.group_id=?1 ORDER BY m.seq DESC LIMIT 1");
    bind_text(latest.get(), 1, id);
    if (row(latest.get())) {
        result["last_message"] = {{"history_id", column(latest.get(), 0)},
            {"sender", {{"user_id", column(latest.get(), 1)}, {"username", column(latest.get(), 2)}}}, {"text", column(latest.get(), 3)}};
        result["activity_id"] = column(latest.get(), 4);
    }
    return result;
}
void close_invites(sqlite3* db, const std::string& group, const std::string& actor,
                   bool all, const char* reason, std::vector<UserEvent>& events) {
    auto query = prepare(db, "SELECT id,invited_by,target_user FROM group_invites WHERE group_id=?1 AND status='pending' AND (?2='' OR invited_by=?2)");
    bind_text(query.get(), 1, group); bind_text(query.get(), 2, all ? "" : actor);
    std::vector<std::string> ids;
    while (row(query.get())) {
        const auto id = column(query.get(), 0);
        events.push_back({{column(query.get(), 1), column(query.get(), 2)}, "GROUP_INVITE_CLOSED", {{"invite_id", id}, {"group_id", group}, {"reason", reason}}});
        ids.push_back(id);
    }
    for (const auto& id : ids) {
        auto update = prepare(db, "UPDATE group_invites SET status='cancelled' WHERE id=?1");
        bind_text(update.get(), 1, id); row(update.get());
    }
}
}

void initialize_groups(sqlite3* db) {
    Transaction transaction(db);
    execute(db, R"sql(
        CREATE TABLE IF NOT EXISTS chat_groups(id TEXT PRIMARY KEY,name TEXT NOT NULL,owner_id TEXT NOT NULL REFERENCES users(id));
        CREATE TABLE IF NOT EXISTS group_members(
            id INTEGER PRIMARY KEY AUTOINCREMENT,group_id TEXT NOT NULL REFERENCES chat_groups(id) ON DELETE CASCADE,
            user_id TEXT NOT NULL REFERENCES users(id),last_read_seq INTEGER NOT NULL DEFAULT 0 CHECK(last_read_seq>=0),UNIQUE(group_id,user_id));
        CREATE INDEX IF NOT EXISTS group_members_user ON group_members(user_id,group_id);
        CREATE TABLE IF NOT EXISTS group_invites(
            id INTEGER PRIMARY KEY AUTOINCREMENT,group_id TEXT NOT NULL REFERENCES chat_groups(id) ON DELETE CASCADE,
            invited_by TEXT NOT NULL REFERENCES users(id),target_user TEXT NOT NULL REFERENCES users(id),
            status TEXT NOT NULL CHECK(status IN ('pending','accepted','rejected','cancelled')));
        CREATE UNIQUE INDEX IF NOT EXISTS group_pending_pair ON group_invites(group_id,target_user) WHERE status='pending';
        CREATE INDEX IF NOT EXISTS group_invites_target ON group_invites(target_user,status);
        CREATE TABLE IF NOT EXISTS group_messages(
            seq INTEGER PRIMARY KEY AUTOINCREMENT,message_id TEXT NOT NULL UNIQUE,
            group_id TEXT NOT NULL REFERENCES chat_groups(id) ON DELETE CASCADE,sender_id TEXT NOT NULL REFERENCES users(id),
            text TEXT NOT NULL CHECK(length(CAST(text AS BLOB)) BETWEEN 1 AND 4096),sent_at TEXT NOT NULL);
        CREATE INDEX IF NOT EXISTS group_messages_history ON group_messages(group_id,seq);
        CREATE TABLE IF NOT EXISTS message_activity(
            id INTEGER PRIMARY KEY AUTOINCREMENT,private_seq INTEGER UNIQUE REFERENCES private_messages(seq) ON DELETE CASCADE,
            group_seq INTEGER UNIQUE REFERENCES group_messages(seq) ON DELETE CASCADE,
            CHECK((private_seq IS NULL)!=(group_seq IS NULL)));
        INSERT OR IGNORE INTO message_activity(private_seq) SELECT seq FROM private_messages
            WHERE NOT EXISTS(SELECT 1 FROM schema_migrations WHERE name='group_activity_v1') ORDER BY seq;
        INSERT OR IGNORE INTO schema_migrations(name) VALUES('group_activity_v1');
    )sql");
    transaction.commit();
}

Json process_groups(sqlite3* db, HistoryOperation operation, const std::string& actor,
                    const Json& payload, std::vector<UserEvent>& events) {
    if (operation == HistoryOperation::GroupCreate) {
        if (!valid_text(payload, "name", 128)) return error("INVALID_REQUEST");
        Transaction transaction(db);
        auto total = prepare(db, "SELECT count(*) FROM chat_groups"); row(total.get());
        if (sqlite3_column_int(total.get(), 0) >= 128 || memberships(db, actor) >= 16) return error("LIMIT_EXCEEDED");
        auto identifier = prepare(db, "SELECT 'g_'||lower(hex(randomblob(16)))"); row(identifier.get());
        const auto id = column(identifier.get(), 0);
        auto create = prepare(db, "INSERT INTO chat_groups(id,name,owner_id) VALUES(?1,?2,?3)");
        bind_text(create.get(), 1, id); bind_text(create.get(), 2, payload["name"].get<std::string>()); bind_text(create.get(), 3, actor); row(create.get());
        auto join = prepare(db, "INSERT INTO group_members(group_id,user_id) VALUES(?1,?2)");
        bind_text(join.get(), 1, id); bind_text(join.get(), 2, actor); row(join.get());
        const auto result = group_summary(db, id, actor);
        transaction.commit();
        return {{"group", result}};
    }
    if (operation == HistoryOperation::GroupList) {
        auto query = prepare(db, "SELECT group_id FROM group_members WHERE user_id=?1 ORDER BY id"); bind_text(query.get(), 1, actor);
        auto groups = Json::array();
        while (row(query.get())) groups.push_back(group_summary(db, column(query.get(), 0), actor));
        return {{"groups", groups}};
    }
    if (operation == HistoryOperation::GroupInvites) {
        auto query = prepare(db, "SELECT id,group_id,invited_by FROM group_invites WHERE target_user=?1 AND status='pending' ORDER BY id");
        bind_text(query.get(), 1, actor);
        auto invites = Json::array();
        while (row(query.get())) invites.push_back({{"invite_id", column(query.get(), 0)}, {"group", group_info(db, column(query.get(), 1))}, {"invited_by", user(db, column(query.get(), 2))}});
        return {{"invites", invites}};
    }
    if (operation == HistoryOperation::GroupAccept || operation == HistoryOperation::GroupReject) {
        if (!valid_id(payload, "invite_id") || !cursor(payload["invite_id"].get<std::string>())) return error("INVALID_REQUEST");
        Transaction transaction(db);
        const auto invite = payload["invite_id"].get<std::string>();
        auto query = prepare(db, "SELECT group_id,invited_by,target_user FROM group_invites WHERE id=?1 AND status='pending'"); bind_text(query.get(), 1, invite);
        if (!row(query.get())) return error("NOT_FOUND");
        const auto id = column(query.get(), 0), from = column(query.get(), 1), to = column(query.get(), 2);
        if (to != actor) return error("FORBIDDEN");
        const bool accepted = operation == HistoryOperation::GroupAccept;
        if (accepted) {
            if (member(db, id, actor)) return error("ALREADY_MEMBER");
            if (!member(db, id, from)) return error("INVALID_STATE");
            if (memberships(db, actor) >= 16 || group_info(db, id)["member_count"].get<int>() >= 20) return error("LIMIT_EXCEEDED");
            auto join = prepare(db, "INSERT INTO group_members(group_id,user_id) VALUES(?1,?2)");
            bind_text(join.get(), 1, id); bind_text(join.get(), 2, actor); row(join.get());
        }
        auto update = prepare(db, "UPDATE group_invites SET status=?1 WHERE id=?2");
        bind_text(update.get(), 1, accepted ? "accepted" : "rejected"); bind_text(update.get(), 2, invite); row(update.get());
        const auto result = accepted ? Json{{"group", group_summary(db, id, actor)}} : Json::object();
        events.push_back({{from, to}, "GROUP_INVITE_CLOSED", {{"invite_id", invite}, {"group_id", id}, {"reason", accepted ? "accepted" : "rejected"}}});
        if (accepted) {
            const auto list = members(db, id);
            events.push_back({recipients(list), "GROUP_MEMBER_JOINED", {{"group", group_info(db, id)}, {"user", user(db, actor)}, {"members", list}}});
        }
        transaction.commit();
        return result;
    }
    if (!valid_id(payload, "group_id")) return error("INVALID_REQUEST");
    const auto id = payload["group_id"].get<std::string>();
    // One worker serializes operations. Mutations use a transaction for all related records.
    const bool writing = operation == HistoryOperation::GroupInvite || operation == HistoryOperation::GroupLeave ||
                         operation == HistoryOperation::GroupMessage || operation == HistoryOperation::GroupMarkRead;
    std::unique_ptr<Transaction> transaction;
    if (writing) transaction = std::make_unique<Transaction>(db);
    const auto info = group_info(db, id);
    if (info.is_null()) return error("NOT_FOUND");
    if (!member(db, id, actor)) return error("FORBIDDEN");
    if (operation == HistoryOperation::GroupMembers) {
        auto query = prepare(db, "SELECT id,target_user,invited_by FROM group_invites WHERE group_id=?1 AND status='pending' ORDER BY id"); bind_text(query.get(), 1, id);
        auto invites = Json::array();
        while (row(query.get())) invites.push_back({{"invite_id", column(query.get(), 0)}, {"target_user", user(db, column(query.get(), 1))}, {"invited_by", user(db, column(query.get(), 2))}});
        return {{"group", info}, {"members", members(db, id)}, {"invites", invites}};
    }
    if (operation == HistoryOperation::GroupInvite) {
        if (!valid_id(payload, "target_user_id")) return error("INVALID_REQUEST");
        const auto to = payload["target_user_id"].get<std::string>();
        if (user(db, to).is_null()) return error("NOT_FOUND");
        if (member(db, id, to)) return error("ALREADY_MEMBER");
        auto friendship = prepare(db, "SELECT 1 FROM friendships WHERE first_id=?1 AND second_id=?2");
        bind_text(friendship.get(), 1, std::min(actor, to)); bind_text(friendship.get(), 2, std::max(actor, to));
        if (!row(friendship.get())) return error("NOT_FRIENDS");
        auto existing = prepare(db, "SELECT 1 FROM group_invites WHERE group_id=?1 AND target_user=?2 AND status='pending'");
        bind_text(existing.get(), 1, id); bind_text(existing.get(), 2, to);
        if (row(existing.get())) return error("ALREADY_INVITED");
        auto total = prepare(db, "SELECT count(*) FROM group_invites WHERE status='pending' AND (group_id=?1 OR target_user=?2)");
        bind_text(total.get(), 1, id); bind_text(total.get(), 2, to); row(total.get());
        if (info["member_count"].get<int>() >= 20 || memberships(db, to) >= 16 || sqlite3_column_int(total.get(), 0) >= 32) return error("LIMIT_EXCEEDED");
        auto invite = prepare(db, "INSERT INTO group_invites(group_id,invited_by,target_user,status) VALUES(?1,?2,?3,'pending')");
        bind_text(invite.get(), 1, id); bind_text(invite.get(), 2, actor); bind_text(invite.get(), 3, to); row(invite.get());
        const auto identifier = std::to_string(sqlite3_last_insert_rowid(db));
        const Json event{{"invite_id", identifier}, {"group", info}, {"invited_by", user(db, actor)}};
        transaction->commit();
        events.push_back({{to}, "GROUP_INVITED", event});
        return event;
    }
    if (operation == HistoryOperation::GroupLeave) {
        const auto before = members(db, id);
        auto remove = prepare(db, "DELETE FROM group_members WHERE group_id=?1 AND user_id=?2");
        bind_text(remove.get(), 1, id); bind_text(remove.get(), 2, actor); row(remove.get());
        const auto remaining = members(db, id);
        close_invites(db, id, actor, remaining.empty(), remaining.empty() ? "group_deleted" : "inviter_left", events);
        Json updated = nullptr;
        if (remaining.empty()) {
            auto erase = prepare(db, "DELETE FROM chat_groups WHERE id=?1"); bind_text(erase.get(), 1, id); row(erase.get());
        } else {
            if (info["owner_id"] == actor) {
                auto owner = prepare(db, "UPDATE chat_groups SET owner_id=?1 WHERE id=?2");
                bind_text(owner.get(), 1, remaining[0]["user_id"].get<std::string>()); bind_text(owner.get(), 2, id); row(owner.get());
            }
            updated = group_info(db, id);
        }
        transaction->commit();
        events.push_back({recipients(before), "GROUP_MEMBER_LEFT", {{"group_id", id}, {"group", updated}, {"user", user(db, actor)}, {"members", remaining}}});
        return Json::object();
    }
    if (operation == HistoryOperation::GroupMessage) {
        if (!valid_text(payload, "text", 4096)) return error("INVALID_REQUEST");
        auto metadata = prepare(db, "SELECT 'gm_'||lower(hex(randomblob(16))),strftime('%Y-%m-%dT%H:%M:%fZ','now')"); row(metadata.get());
        const auto message = column(metadata.get(), 0), time = column(metadata.get(), 1);
        auto insert = prepare(db, "INSERT INTO group_messages(message_id,group_id,sender_id,text,sent_at) VALUES(?1,?2,?3,?4,?5)");
        bind_text(insert.get(), 1, message); bind_text(insert.get(), 2, id); bind_text(insert.get(), 3, actor);
        bind_text(insert.get(), 4, payload["text"].get<std::string>()); bind_text(insert.get(), 5, time); row(insert.get());
        const auto sequence = std::to_string(sqlite3_last_insert_rowid(db));
        auto activity = prepare(db, "INSERT INTO message_activity(group_seq) VALUES(?1)"); bind_text(activity.get(), 1, sequence); row(activity.get());
        const auto activity_id = std::to_string(sqlite3_last_insert_rowid(db));
        const auto targets = recipients(members(db, id));
        const Json event{{"group_id", id}, {"message_id", message}, {"history_id", sequence}, {"activity_id", activity_id},
            {"sender", user(db, actor)}, {"text", payload["text"]}, {"sent_at", time}};
        transaction->commit();
        events.push_back({targets, "GROUP_MESSAGE", event});
        return {{"message_id", message}, {"accepted_at", time}};
    }
    if (operation == HistoryOperation::GroupMarkRead) {
        if (!valid_id(payload, "history_id") || !cursor(payload["history_id"].get<std::string>())) return error("INVALID_REQUEST");
        const auto sequence = payload["history_id"].get<std::string>();
        auto message = prepare(db, "SELECT 1 FROM group_messages WHERE group_id=?1 AND seq=?2");
        bind_text(message.get(), 1, id); bind_text(message.get(), 2, sequence);
        if (!row(message.get())) return error("NOT_FOUND");
        auto update = prepare(db, "UPDATE group_members SET last_read_seq=max(last_read_seq,CAST(?1 AS INTEGER)) WHERE group_id=?2 AND user_id=?3");
        bind_text(update.get(), 1, sequence); bind_text(update.get(), 2, id); bind_text(update.get(), 3, actor); row(update.get());
        const Json result{{"group_id", id}, {"read_through", group_summary(db, id, actor)["read_through"]}};
        transaction->commit(); events.push_back({{actor}, "GROUP_READ", result});
        return result;
    }
    if (operation == HistoryOperation::GroupHistory) {
        if (payload.contains("before") && (!valid_id(payload, "before") || !cursor(payload["before"].get<std::string>()))) return error("INVALID_REQUEST");
        auto query = prepare(db, "SELECT m.seq,m.message_id,m.sender_id,u.username,m.text,m.sent_at FROM group_messages m JOIN users u ON u.id=m.sender_id WHERE m.group_id=?1 AND (?2='' OR m.seq<CAST(?2 AS INTEGER)) ORDER BY m.seq DESC LIMIT 21");
        bind_text(query.get(), 1, id); bind_text(query.get(), 2, payload.value("before", std::string{}));
        auto messages = Json::array(); std::size_t bytes = 0; bool more = false;
        while (row(query.get())) {
            Json message{{"history_id", column(query.get(), 0)}, {"message_id", column(query.get(), 1)}, {"group_id", id},
                {"sender", {{"user_id", column(query.get(), 2)}, {"username", column(query.get(), 3)}}}, {"text", column(query.get(), 4)}, {"sent_at", column(query.get(), 5)}};
            const auto size = message.dump().size() + 1;
            if (messages.size() >= 20 || bytes + size > 48000) { more = true; break; }
            bytes += size; messages.push_back(std::move(message));
        }
        const Json before = more ? messages.back()["history_id"] : Json(nullptr);
        std::reverse(messages.begin(), messages.end());
        return {{"group", info}, {"messages", messages}, {"next_before", before}};
    }
    return error("UNKNOWN_TYPE");
}
}
