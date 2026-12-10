#pragma once

#include <string>
#include <string_view>

namespace chat {

class UniqueFd {
public:
    explicit UniqueFd(int fd = -1) noexcept : fd_(fd) {}
    ~UniqueFd();
    UniqueFd(const UniqueFd&) = delete;
    UniqueFd& operator=(const UniqueFd&) = delete;
    UniqueFd(UniqueFd&& other) noexcept;
    UniqueFd& operator=(UniqueFd&& other) noexcept;

    int get() const noexcept { return fd_; }
    void reset(int fd = -1) noexcept;

private:
    int fd_;
};

int parse_port(const std::string& value, bool allow_zero = false);
void set_nonblocking(int fd);
UniqueFd make_listener(const std::string& host, int port, int& bound_port);
UniqueFd connect_tcp(const std::string& host, int port);
// Used only by the client, whose socket remains blocking and has one writer.
bool send_all(int fd, std::string_view data);

}  // namespace chat
