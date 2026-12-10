#include "server/auth/password.hpp"

#include <array>
#include <mutex>
#include <sodium.h>
#include <stdexcept>

namespace chat::auth {

void initialize_sodium() {
    static std::once_flag initialized;
    std::call_once(initialized, [] {
        if (::sodium_init() < 0) {
            throw std::runtime_error("libsodium initialization failed");
        }
    });
}

bool valid_password_length(std::string_view password) noexcept {
    return password.size() >= 8 && password.size() <= 128;
}

std::string hash_password(std::string_view password) {
    if (!valid_password_length(password)) {
        throw std::invalid_argument("password must contain 8..128 bytes");
    }
    initialize_sodium();
    std::array<char, crypto_pwhash_STRBYTES> encoded{};
    if (::crypto_pwhash_str_alg(encoded.data(), password.data(), password.size(),
                              crypto_pwhash_OPSLIMIT_INTERACTIVE,
                              crypto_pwhash_MEMLIMIT_INTERACTIVE,
                              crypto_pwhash_ALG_ARGON2ID13) != 0) {
        throw std::runtime_error("password hashing failed: insufficient resources");
    }
    return std::string(encoded.data());
}

bool verify_password(std::string_view password, const std::string& encoded_hash) {
    if (!valid_password_length(password) || encoded_hash.empty() ||
        encoded_hash.size() >= crypto_pwhash_STRBYTES ||
        encoded_hash.find('\0') != std::string::npos) {
        return false;
    }
    initialize_sodium();
    return ::crypto_pwhash_str_verify(encoded_hash.c_str(), password.data(), password.size()) == 0;
}

}  // namespace chat::auth
