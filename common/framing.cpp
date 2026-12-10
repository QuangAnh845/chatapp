#include "common/framing.hpp"

#include <algorithm>
#include <stdexcept>

namespace chat {

std::string encode_frame(std::string_view payload) {
    if (payload.empty() || payload.size() > kMaxPayloadBytes) {
        throw std::length_error("payload length must be between 1 and 65536 bytes");
    }
    const auto length = static_cast<std::uint32_t>(payload.size());
    std::string result(4, '\0');
    for (std::size_t i = 0; i < 4; ++i) {
        result[i] = static_cast<char>((length >> (24 - i * 8)) & 0xff);
    }
    result.append(payload.data(), payload.size());
    return result;
}

std::vector<std::string> FrameDecoder::feed(const char* data, std::size_t size) {
    std::vector<std::string> frames;
    while (size > 0) {
        if (expected_ == 0) {
            const auto count = std::min(4 - header_.size(), size);
            header_.append(data, count);
            data += count;
            size -= count;
            if (header_.size() < 4) {
                break;
            }
            std::uint32_t length = 0;
            for (const unsigned char byte : header_) {
                length = (length << 8) | byte;
            }
            header_.clear();
            if (length == 0 || length > kMaxPayloadBytes) {
                throw std::length_error("invalid frame length");
            }
            expected_ = length;
            payload_.reserve(expected_);
        }
        const auto count = std::min(static_cast<std::size_t>(expected_) - payload_.size(), size);
        payload_.append(data, count);
        data += count;
        size -= count;
        if (payload_.size() == expected_) {
            frames.push_back(std::move(payload_));
            payload_.clear();
            expected_ = 0;
        }
    }
    return frames;
}

bool FrameDecoder::has_pending() const noexcept {
    return !header_.empty() || expected_ != 0;
}

}  // namespace chat
