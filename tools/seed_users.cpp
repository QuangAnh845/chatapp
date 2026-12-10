#include "server/storage/account_store.hpp"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string(argv[1]) == "--help") {
            std::cout << "Usage: seed_users [database path]\n"
                         "Default: data/chatapp.sqlite3\n"
                         "Adds 10 demo accounts; keeps existing accounts and password hashes.\n"
                         "See docs/ACCOUNTS.md for demo credentials.\n";
            return 0;
        }
        if (argc > 2 || (argc == 2 && std::string(argv[1]).rfind("--", 0) == 0)) {
            throw std::invalid_argument("usage: seed_users [database path]");
        }
        const std::filesystem::path path = argc == 2 ? argv[1] : "data/chatapp.sqlite3";
        if (path.empty()) {
            throw std::invalid_argument("database path must not be empty");
        }
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path());
        }
        chat::storage::AccountStore accounts(path.string());
        const auto added = accounts.seed_demo_users();
        std::cout << "Added " << added << " demo account(s); kept "
                  << chat::storage::kDemoUsernames.size() - added << " existing demo account(s).\n";
        std::cout << "Database: " << path.string() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "seed_users: " << error.what() << '\n';
        return 1;
    }
}
