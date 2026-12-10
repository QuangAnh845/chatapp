#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace chat {

inline constexpr std::size_t kMaxPayloadBytes = 64 * 1024;

// Throws std::length_error for empty or oversized payloads.
std::string encode_frame(std::string_view payload);

class FrameDecoder {
public:
    // Retains an incomplete header/body; returns all complete frames in order.
    // On an invalid length, close the connection and discard this decoder.
    std::vector<std::string> feed(const char* data, std::size_t size);
    bool has_pending() const noexcept;

private:
    std::string header_;
    std::string payload_;
    std::uint32_t expected_ = 0;
};

}  // namespace chat
