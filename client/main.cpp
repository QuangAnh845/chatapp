#include "common/framing.hpp"
#include "common/protocol.hpp"
#include "common/socket.hpp"

#include <array>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <functional>
#include <iostream>
#include <mutex>
#include <poll.h>
#include <stdexcept>
#include <sys/socket.h>
#include <thread>
#include <termios.h>
#include <unistd.h>

namespace {

std::mutex output_mutex;
volatile std::sig_atomic_t stop_requested = 0;

void request_stop(int) { stop_requested = 1; }

class PasswordPrompt {
public:
    ~PasswordPrompt() { restore(); }
    void hide() {
        if (::isatty(STDIN_FILENO)) {
            if (::tcgetattr(STDIN_FILENO, &saved_) < 0) {
                throw std::runtime_error("cannot read terminal settings");
            }
            auto hidden = saved_;
            hidden.c_lflag &= static_cast<tcflag_t>(~ECHO);
            if (::tcsetattr(STDIN_FILENO, TCSANOW, &hidden) < 0) {
                throw std::runtime_error("cannot hide password input");
            }
            active_ = true;
        }
    }
    void restore() noexcept {
        if (active_) {
            while (::tcsetattr(STDIN_FILENO, TCSANOW, &saved_) < 0 && errno == EINTR) {}
            active_ = false;
        }
    }
private:
    termios saved_{};
    bool active_ = false;
};

struct InputState {
    std::string login_username;
    PasswordPrompt prompt;
};

void print_line(const std::string& text) {
    const std::lock_guard<std::mutex> lock(output_mutex);
    std::cout << text << std::endl;
}

void receive_loop(int socket, std::atomic<bool>& running, std::atomic<bool>& failed) {
    chat::FrameDecoder decoder;
    std::array<char, 8192> buffer{};
    try {
        while (running) {
            const auto received = ::recv(socket, buffer.data(), buffer.size(), 0);
            if (received > 0) {
                for (const auto& frame : decoder.feed(buffer.data(), received)) {
                    const auto message = chat::parse_json(frame);
                    print_line("[server] " + message.dump(-1, ' ', false));
                    if (message.value("type", "") == "RESPONSE" && message.contains("payload") &&
                        message["payload"].value("operation", "") == "LOGOUT") {
                        running = false;
                        break;
                    }
                }
            } else if (received < 0 && errno == EINTR) {
                continue;
            } else {
                if (running) {
                    failed = true;
                    print_line(decoder.has_pending() ? "[system] Server closed during an incomplete frame."
                                                      : "[system] Server disconnected.");
                }
                break;
            }
        }
    } catch (const std::exception& error) {
        failed = true;
        print_line(std::string("[system] Receive failed: ") + error.what());
    }
    running = false;
}

void help() {
    print_line("Commands: /login <username> | /logout | /online | /ping | /echo <text> | /raw <JSON> | /help | /quit");
    print_line("Enter the password on the next line after /login. Chat is not implemented yet.");
}

bool command(int socket, const std::string& line, std::size_t& sequence, bool& failed, InputState& input) {
    const bool password_line = !input.login_username.empty();
    if (line.empty() && !password_line) {
        return true;
    }
    if (line == "/quit" && !password_line) {
        return false;
    }
    if (line == "/help" && !password_line) {
        help();
        return true;
    }
    if (!password_line && line.rfind("/login ", 0) == 0) {
        const auto username = line.substr(7);
        if (username.size() < 3 || username.size() > 32 ||
            username.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos) {
            print_line("[system] Username must be 3..32 ASCII letters, digits or underscores.");
            return true;
        }
        input.prompt.hide();
        input.login_username = username;
        print_line("[system] Password (input hidden):");
        return true;
    }
    try {
        chat::Json request;
        if (!password_line && line.rfind("/raw ", 0) == 0) {
            request = chat::parse_json(line.substr(5));
        } else {
            request = {{"version", chat::kProtocolVersion},
                       {"request_id", "req-" + std::to_string(++sequence)},
                       {"payload", chat::Json::object()}};
            if (password_line) {
                request["type"] = "LOGIN";
                request["payload"] = {{"username", input.login_username}, {"password", line}};
                input.login_username.clear();
                input.prompt.restore();
                if (line.size() < 8 || line.size() > 128) {
                    print_line("[system] Password must contain 8..128 bytes.");
                    return true;
                }
            } else if (line == "/logout") {
                request["type"] = "LOGOUT";
            } else if (line == "/online") {
                request["type"] = "ONLINE_LIST";
            } else if (line == "/ping") {
                request["type"] = "PING";
            } else if (line == "/echo" || line.rfind("/echo ", 0) == 0) {
                request["type"] = "ECHO";
                request["payload"]["text"] = line.size() > 5 ? line.substr(6) : "";
            } else {
                print_line("[system] Unknown command. Use /help.");
                return true;
            }
        }
        const auto frame = chat::encode_frame(request.dump());
        if (!chat::send_all(socket, frame)) {
            print_line("[system] Send failed or timed out.");
            failed = true;
            return false;
        }
    } catch (const std::exception& error) {
        print_line(std::string("[system] Invalid command: ") + error.what());
    }
    return true;
}

int run(int socket) {
    std::atomic<bool> running{true};
    std::atomic<bool> receive_failed{false};
    std::thread receiver(receive_loop, socket, std::ref(running), std::ref(receive_failed));
    bool send_failed = false;
    InputState input_state;
    try {
        help();
        std::size_t sequence = 0;
        std::string pending;
        std::array<char, 4096> input{};
        while (running && !stop_requested) {
            pollfd stdin_event{STDIN_FILENO, POLLIN, 0};
            const int ready = ::poll(&stdin_event, 1, 100);
            if (ready < 0) {
                if (errno == EINTR) {
                    continue;
                }
                throw std::runtime_error("stdin poll failed");
            }
            if (stdin_event.revents & (POLLERR | POLLNVAL)) {
                throw std::runtime_error("stdin failed");
            }
            if (!(stdin_event.revents & (POLLIN | POLLHUP))) {
                continue;
            }
            const auto size = ::read(STDIN_FILENO, input.data(), input.size());
            if (size < 0 && errno == EINTR) {
                continue;
            }
            if (size < 0) {
                throw std::runtime_error("stdin read failed");
            }
            if (size == 0) {
                if (!pending.empty()) {
                    command(socket, pending, sequence, send_failed, input_state);
                }
                break;
            }
            pending.append(input.data(), static_cast<std::size_t>(size));
            std::size_t newline = 0;
            while ((newline = pending.find('\n')) != std::string::npos) {
                auto line = pending.substr(0, newline);
                pending.erase(0, newline + 1);
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                if (!command(socket, line, sequence, send_failed, input_state)) {
                    running = false;
                    break;
                }
            }
            if (pending.size() > chat::kMaxPayloadBytes) {
                throw std::length_error("input line exceeds 65536 bytes");
            }
        }
    } catch (...) {
        running = false;
        ::shutdown(socket, SHUT_RDWR);
        receiver.join();
        throw;
    }
    running = false;
    ::shutdown(socket, SHUT_RDWR);
    receiver.join();
    return (send_failed || receive_failed) ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string(argv[1]) == "--help") {
            std::cout << "Usage: chat_client [server host] [port]\nDefaults: 127.0.0.1 5555\n";
            return 0;
        }
        if (argc > 3) {
            throw std::invalid_argument("usage: chat_client [server host] [port]");
        }
        const std::string host = argc > 1 ? argv[1] : "127.0.0.1";
        const int port = argc > 2 ? chat::parse_port(argv[2]) : 5555;
        std::signal(SIGINT, request_stop);
        std::signal(SIGTERM, request_stop);
        auto socket = chat::connect_tcp(host, port);
        print_line("[system] Connected to " + host + ":" + std::to_string(port));
        return run(socket.get());
    } catch (const std::exception& error) {
        std::cerr << "client: " << error.what() << '\n';
        return 1;
    }
}
