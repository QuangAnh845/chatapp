#pragma once
#include "server/storage/history_worker.hpp"
struct sqlite3;
namespace chat {
void initialize_friends(sqlite3* db);
Json process_friends(sqlite3* db, HistoryOperation operation, const std::string& actor,
                     const Json& payload, std::vector<UserEvent>& events);
}
