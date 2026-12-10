#pragma once

#include <string>
#include <string_view>

namespace chat::auth {

void initialize_sodium();
bool valid_password_length(std::string_view password) noexcept;

// Argon2id with a random salt and libsodium's interactive work limits.
// The encoded string contains the salt and parameters needed for verification.
// Throws std::invalid_argument for a password outside 8..128 bytes.
std::string hash_password(std::string_view password);

// Wrong passwords, invalid lengths and malformed stored hashes return false.
bool verify_password(std::string_view password, const std::string& encoded_hash);

}  // namespace chat::auth
