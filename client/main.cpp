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
    std::string conversation;
    std::string invitation;
    bool incoming = false;
    std::string switch_target;
    std::string switch_wait_id;
    bool switch_ready = false;
};

void update_chat_state(const chat::Json& message, ChatState& state) {
    const std::lock_guard<std::mutex> lock(state.mutex);
    const auto type = message.value("type", "");
    const auto& payload = message.at("payload");
    if (type == "RESPONSE") {
        const auto operation = payload.value("operation", "");
        const auto& result = payload.at("result");
        if (operation == "LOGIN" || operation == "ONLINE_LIST") {
            state.users.clear();
            for (const auto& user : result.at(operation == "LOGIN" ? "online_users" : "users")) {
                state.users[user.at("username").get<std::string>()] = user.at("user_id").get<std::string>();
            }
        } else if (operation == "CHAT_REQUEST") {
            state.invitation = result.at("chat_request_id").get<std::string>();
            state.incoming = false;
        }
        if (message.value("request_id", "") == state.switch_wait_id && !state.switch_wait_id.empty()) {
            state.switch_wait_id.clear();
            state.switch_ready = true;
        }
    } else if (type == "ERROR" && message.contains("request_id") && message["request_id"] == state.switch_wait_id) {
        state.switch_target.clear();
        state.switch_wait_id.clear();
        state.switch_ready = false;
    } else if (type == "USER_ONLINE") {
        const auto& user = payload.at("user");
        state.users[user.at("username").get<std::string>()] = user.at("user_id").get<std::string>();
    } else if (type == "USER_OFFLINE") {
        for (auto it = state.users.begin(); it != state.users.end();) {
            if (it->second == payload.at("user_id")) it = state.users.erase(it);
            else ++it;
        }
    } else if (type == "CHAT_REQUESTED") {
        state.invitation = payload.at("chat_request_id").get<std::string>();
        state.incoming = true;
    } else if (type == "CHAT_STARTED") {
        state.conversation = payload.at("conversation_id").get<std::string>();
        state.invitation.clear();
    } else if (type == "CHAT_ENDED" && payload.at("conversation_id") == state.conversation) {
        state.conversation.clear();
    } else if (type == "CHAT_REQUEST_CLOSED" && payload.at("chat_request_id") == state.invitation) {
        state.invitation.clear();
    }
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
    print_line("Chat: /chat <username> | /accept [request id] | /reject [request id] | /msg <text> | /end | /switch <username>");
    print_line("History: /chats [after user id] | /history <user id> [before cursor]");
    print_line("Enter the password on the next line after /login. Wait for CHAT_STARTED before /msg.");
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
            } else if (line.rfind("/chat ", 0) == 0 || line.rfind("/switch ", 0) == 0) {
                const bool switching = line.rfind("/switch ", 0) == 0;
                const auto target = line.substr(switching ? 8 : 6);
                const std::lock_guard<std::mutex> lock(state.mutex);
                const auto found = state.users.find(target);
                if (found == state.users.end()) throw std::invalid_argument("user is not online; use /online first");
                if (!state.switch_target.empty()) throw std::invalid_argument("a switch is already in progress");
                if (switching && (!state.conversation.empty() || !state.invitation.empty())) {
                    request["type"] = state.conversation.empty() && state.incoming ? "CHAT_REJECT" : "CHAT_END";
                    request["payload"] = state.conversation.empty() ? chat::Json{{"chat_request_id", state.invitation}}
                                                                   : chat::Json{{"conversation_id", state.conversation}};
                    state.switch_target = target;
                    state.switch_wait_id = request["request_id"].get<std::string>();
                } else {
                    request["type"] = "CHAT_REQUEST";
                    request["payload"] = {{"target_user_id", found->second}};
                }
            } else if (line == "/accept" || line.rfind("/accept ", 0) == 0 ||
                       line == "/reject" || line.rfind("/reject ", 0) == 0) {
                const std::lock_guard<std::mutex> lock(state.mutex);
                const auto id = line.size() > 7 ? line.substr(8) : state.invitation;
                if (id.empty()) throw std::invalid_argument("no pending invitation");
                request["type"] = line.rfind("/accept", 0) == 0 ? "CHAT_ACCEPT" : "CHAT_REJECT";
                request["payload"] = {{"chat_request_id", id}};
            } else if (line.rfind("/msg ", 0) == 0) {
                const std::lock_guard<std::mutex> lock(state.mutex);
                if (state.conversation.empty()) throw std::invalid_argument("no active conversation");
                request["type"] = "PRIVATE_MESSAGE";
                request["payload"] = {{"conversation_id", state.conversation}, {"text", line.substr(5)}};
            } else if (line == "/end") {
                const std::lock_guard<std::mutex> lock(state.mutex);
                if (state.conversation.empty() && state.invitation.empty()) throw std::invalid_argument("no active chat or invitation");
                request["type"] = state.conversation.empty() && state.incoming ? "CHAT_REJECT" : "CHAT_END";
                request["payload"] = state.conversation.empty() ? chat::Json{{"chat_request_id", state.invitation}}
                                                               : chat::Json{{"conversation_id", state.conversation}};
            } else if (line == "/chats" || line.rfind("/chats ", 0) == 0) {
                request["type"] = "CHAT_LIST";
                if (line.size() > 6) request["payload"]["after_user_id"] = line.substr(7);
            } else if (line.rfind("/history ", 0) == 0) {
                request["type"] = "CHAT_HISTORY";
                const auto arguments = line.substr(9);
                const auto split = arguments.find(' ');
                request["payload"]["peer_user_id"] = arguments.substr(0, split);
                if (split != std::string::npos) request["payload"]["before"] = arguments.substr(split + 1);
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
            std::string switch_target;
            {
                const std::lock_guard<std::mutex> lock(state.mutex);
                if (state.switch_ready) {
                    switch_target = std::move(state.switch_target);
                    state.switch_target.clear();
                    state.switch_ready = false;
                }
            }
            if (!switch_target.empty() && !command(socket, "/chat " + switch_target, sequence, send_failed, input_state, state)) break;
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
