#include "server/auth/password.hpp"
#include "server/storage/account_store.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void check(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template <typename Function>
void rejects_input(Function function) {
    bool rejected = false;
    try {
        function();
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    check(rejected, "invalid account input was accepted");
}

void test_passwords() {
    const std::string password = "AccountTest123!";
    const auto hash = chat::auth::hash_password(password);
    const auto salted_again = chat::auth::hash_password(password);
    check(hash.rfind("$argon2id$", 0) == 0, "hash is not Argon2id");
    check(hash != salted_again, "same password reused its salt");
    check(hash.find(password) == std::string::npos, "hash contains the plain password");
    check(chat::auth::verify_password(password, hash), "correct password rejected");
    check(!chat::auth::verify_password("WrongPassword123!", hash), "wrong password accepted");
    check(!chat::auth::verify_password(password, "not a hash"), "malformed hash accepted");
    check(!chat::auth::verify_password(password, hash + std::string(1, '\0') + "junk"),
          "stored hash with embedded NUL accepted");
    check(!chat::auth::verify_password("short", hash), "short password accepted");
    rejects_input([] { chat::auth::hash_password(std::string(7, 'x')); });
    rejects_input([] { chat::auth::hash_password(std::string(129, 'x')); });
    for (const auto size : {8, 128}) {
        const std::string boundary(size, 'x');
        check(chat::auth::verify_password(boundary, chat::auth::hash_password(boundary)),
              "valid boundary password rejected");
    }
    // The protocol defines byte lengths; do not truncate at an embedded NUL.
    const std::string binary_password("abcd\0efgh", 9);
    const auto binary_hash = chat::auth::hash_password(binary_password);
    check(chat::auth::verify_password(binary_password, binary_hash), "password was truncated at NUL");
    check(!chat::auth::verify_password("abcdefgh", binary_hash), "different byte sequence accepted");
}

void test_accounts() {
    using chat::storage::AccountStore;
    AccountStore accounts(":memory:");
    check(!accounts.find_by_username("alice"), "new database contains an account");
    check(accounts.create_user("alice", "OriginalPassword123!"), "first insert failed");
    const auto alice = accounts.find_by_username("alice");
    check(alice.has_value(), "inserted account missing");
    check(!alice->id.empty() && alice->username == "alice", "invalid account identity");
    check(chat::auth::verify_password("OriginalPassword123!", alice->password_hash), "stored hash invalid");
    check(!accounts.create_user("alice", "ReplacementPassword123!"), "duplicate username inserted");
    const auto unchanged = accounts.find_by_username("alice");
    check(unchanged->id == alice->id && unchanged->password_hash == alice->password_hash,
          "duplicate insert overwrote an account");
    check(accounts.create_user("Alice", "CapitalPassword123!"), "username matching is not case-sensitive");
    check(accounts.find_by_username("Alice")->id != alice->id, "two users share an ID");
    check(!accounts.find_by_username("ALICE"), "lookup ignored case");

    for (const std::string username : {"ab", "bad-name", "name space", "a'; DROP TABLE users;--"}) {
        rejects_input([&] { accounts.create_user(username, "ValidPassword123!"); });
    }
    rejects_input([&] { accounts.create_user(std::string(33, 'a'), "ValidPassword123!"); });
    rejects_input([&] { accounts.create_user("valid_user", "short"); });
    check(!accounts.find_by_username("' OR 1=1 --"), "invalid lookup returned an account");

    check(accounts.seed_demo_users() == 9, "seed did not preserve the existing demo account");
    check(accounts.find_by_username("alice")->password_hash == alice->password_hash,
          "seed replaced an existing password hash");
    std::vector<chat::storage::Account> snapshot;
    for (const auto username : chat::storage::kDemoUsernames) {
        const auto account = accounts.find_by_username(username);
        check(account.has_value(), "demo account missing");
        const auto expected_password = username == "alice" ? std::string_view("OriginalPassword123!")
                                                          : chat::storage::kDemoPassword;
        check(chat::auth::verify_password(expected_password, account->password_hash),
              "demo password does not match its stored hash");
        snapshot.push_back(*account);
    }
    check(accounts.seed_demo_users() == 0, "repeated seed created duplicates");
    for (const auto& before : snapshot) {
        const auto after = accounts.find_by_username(before.username);
        check(after->id == before.id && after->password_hash == before.password_hash,
              "repeated seed changed an account");
    }
    rejects_input([] { AccountStore invalid(""); });
    rejects_input([] { AccountStore invalid(std::string("test\0hidden", 11)); });
}

}  // namespace

int main() {
    try {
        test_passwords();
        test_accounts();
        std::cout << "password hashing and account storage tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "test failed: " << error.what() << '\n';
        return 1;
    }
}
