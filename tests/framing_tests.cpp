#include "common/framing.hpp"
#include "common/protocol.hpp"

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
void rejects_length(Function function) {
    bool rejected = false;
    try {
        function();
    } catch (const std::length_error&) {
        rejected = true;
    }
    check(rejected, "expected invalid length to be rejected");
}

}  // namespace

int main() {
    try {
        const std::string unicode = u8"Xin chào!\nTiếng Việt và emoji 👋";
        const auto frame = chat::encode_frame(unicode);
        const auto length = unicode.size();
        check(static_cast<unsigned char>(frame[0]) == ((length >> 24) & 0xff), "header byte 0");
        check(static_cast<unsigned char>(frame[3]) == (length & 0xff), "header byte 3");

        // Every possible two-part split covers partial headers and payloads.
        for (std::size_t split = 0; split <= frame.size(); ++split) {
            chat::FrameDecoder decoder;
            auto first = decoder.feed(frame.data(), split);
            auto second = decoder.feed(frame.data() + split, frame.size() - split);
            first.insert(first.end(), second.begin(), second.end());
            check(first == std::vector<std::string>{unicode}, "two-part split failed");
            check(!decoder.has_pending(), "complete frame left pending data");
        }

        chat::FrameDecoder bytewise;
        std::vector<std::string> decoded;
        const auto combined = frame + chat::encode_frame("second") + chat::encode_frame("third");
        for (const char byte : combined) {
            for (const auto& payload : bytewise.feed(&byte, 1)) {
                decoded.push_back(payload);
            }
        }
        check(decoded == std::vector<std::string>({unicode, "second", "third"}), "bytewise decode failed");

        chat::FrameDecoder coalesced;
        check(coalesced.feed(combined.data(), combined.size()) == decoded, "coalesced frames failed");
        const std::string largest(chat::kMaxPayloadBytes, 'x');
        const auto large_frame = chat::encode_frame(largest);
        chat::FrameDecoder large_decoder;
        check(large_decoder.feed(large_frame.data(), large_frame.size()) == std::vector<std::string>{largest},
              "maximum frame failed");
        check(static_cast<unsigned char>(large_frame[1]) == 1 && large_frame[2] == 0 && large_frame[3] == 0,
              "65536 length not encoded in network byte order");

        rejects_length([] { chat::encode_frame(""); });
        rejects_length([] { chat::encode_frame(std::string(chat::kMaxPayloadBytes + 1, 'x')); });
        rejects_length([] {
            chat::FrameDecoder decoder;
            const std::string zero(4, '\0');
            decoder.feed(zero.data(), zero.size());
        });
        rejects_length([] {
            chat::FrameDecoder decoder;
            const char too_large[] = {0, 1, 0, 1};
            decoder.feed(too_large, sizeof(too_large));
        });

        chat::FrameDecoder incomplete;
        incomplete.feed(frame.data(), frame.size() - 1);
        check(incomplete.has_pending(), "incomplete body not detected");
        check(chat::validate_request({{"version", 1}, {"type", "PING"}, {"request_id", "r1"},
                                      {"payload", chat::Json::object()}}).empty(), "valid request rejected");
        check(!chat::validate_request(chat::Json::array()).empty(), "array request accepted");
        check(!chat::validate_request({{"version", 1.0}, {"type", "PING"}, {"request_id", "r1"},
                                       {"payload", chat::Json::object()}}).empty(), "float version accepted");
        check(chat::request_id_of({{"request_id", std::string(65, 'x')}}).is_null(), "invalid id echoed");
        std::cout << "framing and envelope tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "test failed: " << error.what() << '\n';
        return 1;
    }
}
