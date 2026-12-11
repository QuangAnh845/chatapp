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
#include <map>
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

struct ChatState {
    std::mutex mutex;
    std::map<std::string, std::string> users;
};
void update_chat_state(const chat::Json& message, ChatState& state) {
    const std::lock_guard<std::mutex> lock(state.mutex);
    const auto type = message.value("type", "");
    const auto& payload = message.at("payload");
    const auto remember = [&](const chat::Json& user) {
        if (user.is_object()) state.users[user.at("username").get<std::string>()] = user.at("user_id").get<std::string>();
    };
    if (type == "RESPONSE") {
        const auto operation = payload.value("operation", "");
        const auto& result = payload.at("result");
        if (operation == "LOGIN" || operation == "ONLINE_LIST" || operation == "FRIEND_LIST" || operation == "CHAT_LIST") {
            for (const auto& user : result.at(operation == "LOGIN" ? "online_users" : "users")) remember(user);
        } else if (operation == "USER_SEARCH") remember(result.at("user"));
    } else if (type == "USER_ONLINE") remember(payload.at("user"));
    else if (type == "FRIEND_REQUESTED") { remember(payload.at("from_user")); remember(payload.at("to_user")); }
    else if (type == "FRIEND_ACCEPTED") for (const auto& user : payload.at("users")) remember(user);
    else if (type == "PRIVATE_MESSAGE") { remember(payload.at("sender")); remember(payload.at("recipient")); }
}

void print_line(const std::string& text) {
    const std::lock_guard<std::mutex> lock(output_mutex);
    std::cout << text << std::endl;
}

void receive_loop(int socket, std::atomic<bool>& running, std::atomic<bool>& failed, ChatState& state) {
    chat::FrameDecoder decoder;
    std::array<char, 8192> buffer{};
    try {
        while (running) {
            const auto received = ::recv(socket, buffer.data(), buffer.size(), 0);
            if (received > 0) {
                for (const auto& frame : decoder.feed(buffer.data(), received)) {
                    const auto message = chat::parse_json(frame);
                    update_chat_state(message, state);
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
    print_line("Friends: /find <@username> | /add <@username or user id> | /requests | /accept <request id> | /reject <request id>");
    print_line("Messages: /friends | /msg <@username or user id> <text> | /history <user id> [before cursor]");
    print_line("Use /find or /friends first to resolve a username, including offline friends.");
    print_line("Groups: /gcreate <name> | /groups | /gmembers <group id> | /ginvite <group id> <username or user id>");
    print_line("Groups: /ginvites | /gaccept <invite id> | /greject <invite id> | /gleave <group id> | /gmsg <group id> <text> | /ghistory <group id> [before]");
}

bool command(int socket, const std::string& line, std::size_t& sequence, bool& failed, InputState& input, ChatState& state) {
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
            } else if (line.rfind("/find ", 0) == 0) {
                request["type"] = "USER_SEARCH";
                request["payload"] = {{"username", line.substr(6)}};
            } else if (line == "/requests") {
                request["type"] = "FRIEND_REQUESTS";
            } else if (line.rfind("/accept ", 0) == 0 || line.rfind("/reject ", 0) == 0) {
                request["type"] = "FRIEND_RESPOND";
                request["payload"] = {{"friend_request_id", line.substr(8)}, {"accept", line.rfind("/accept ", 0) == 0}};
            } else if (line == "/friends") {
                request["type"] = "FRIEND_LIST";
            } else if (line.rfind("/add ", 0) == 0 || line.rfind("/msg ", 0) == 0) {
                const bool add = line.rfind("/add ", 0) == 0;
                const auto arguments = line.substr(5);
                const auto split = arguments.find(' ');
                auto target = arguments.substr(0, split);
                if (!target.empty() && target.front() == '@') target.erase(0, 1);
                const std::lock_guard<std::mutex> lock(state.mutex);
                const auto found = state.users.find(target);
                if (found != state.users.end()) target = found->second;
                else if (target.rfind("u_", 0) != 0) throw std::invalid_argument("unknown username; use /find or /friends first");
                request["type"] = add ? "FRIEND_REQUEST" : "PRIVATE_MESSAGE";
                request["payload"] = {{add ? "target_user_id" : "peer_user_id", target}};
                if (!add) {
                    if (split == std::string::npos) throw std::invalid_argument("use /msg <username> <text>");
                    request["payload"]["text"] = arguments.substr(split + 1);
                }
            } else if (line == "/chats" || line.rfind("/chats ", 0) == 0) {
                request["type"] = "CHAT_LIST";
                if (line.size() > 6) request["payload"]["after_user_id"] = line.substr(7);
            } else if (line.rfind("/history ", 0) == 0) {
                request["type"] = "CHAT_HISTORY";
                const auto arguments = line.substr(9);
                const auto split = arguments.find(' ');
                request["payload"]["peer_user_id"] = arguments.substr(0, split);
                if (split != std::string::npos) request["payload"]["before"] = arguments.substr(split + 1);
            } else if (line == "/groups" || line == "/ginvites") {
                request["type"] = line == "/groups" ? "GROUP_LIST" : "GROUP_INVITES";
            } else if (line.rfind("/gcreate ", 0) == 0) {
                request["type"] = "GROUP_CREATE";
                request["payload"]["name"] = line.substr(9);
            } else if (line.rfind("/gaccept ", 0) == 0 || line.rfind("/greject ", 0) == 0) {
                request["type"] = line.rfind("/gaccept ", 0) == 0 ? "GROUP_INVITE_ACCEPT" : "GROUP_INVITE_REJECT";
                request["payload"]["invite_id"] = line.substr(9);
            } else if (line.rfind("/gmembers ", 0) == 0 || line.rfind("/gleave ", 0) == 0) {
                const bool list = line.rfind("/gmembers ", 0) == 0;
                request["type"] = list ? "GROUP_MEMBERS" : "GROUP_LEAVE";
                request["payload"]["group_id"] = line.substr(list ? 10 : 8);
            } else if (line.rfind("/ginvite ", 0) == 0 || line.rfind("/gmsg ", 0) == 0 || line.rfind("/ghistory ", 0) == 0) {
                const bool invite = line.rfind("/ginvite ", 0) == 0, history = line.rfind("/ghistory ", 0) == 0;
                const auto arguments = line.substr(invite ? 9 : history ? 10 : 6);
                const auto split = arguments.find(' ');
                request["type"] = invite ? "GROUP_INVITE" : history ? "GROUP_HISTORY" : "GROUP_MESSAGE";
                request["payload"]["group_id"] = arguments.substr(0, split);
                if (split == std::string::npos && !history) throw std::invalid_argument("missing group command argument");
                if (invite) {
                    auto target = arguments.substr(split + 1);
                    if (!target.empty() && target.front() == '@') target.erase(0, 1);
                    const std::lock_guard<std::mutex> lock(state.mutex);
                    const auto found = state.users.find(target);
                    if (found != state.users.end()) target = found->second;
                    else if (target.rfind("u_", 0) != 0) throw std::invalid_argument("unknown username; use /find or /friends first");
                    request["payload"]["target_user_id"] = target;
                } else if (split != std::string::npos) request["payload"][history ? "before" : "text"] = arguments.substr(split + 1);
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
    ChatState state;
    std::thread receiver(receive_loop, socket, std::ref(running), std::ref(receive_failed), std::ref(state));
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
                    command(socket, pending, sequence, send_failed, input_state, state);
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
                if (!command(socket, line, sequence, send_failed, input_state, state)) {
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
