#include "common/framing.hpp"
#include "common/protocol.hpp"
#include "common/socket.hpp"
#include "server/sessions/session_registry.hpp"
#include "server/auth/auth_worker.hpp"
#include "server/auth/password.hpp"
#include "server/storage/account_store.hpp"
#include "server/storage/history_worker.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <deque>
#include <iostream>
#include <map>
#include <optional>
#include <poll.h>
#include <stdexcept>
#include <sys/socket.h>
#include <utility>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;
constexpr std::size_t kMaxConnections = 64;
constexpr std::size_t kMaxQueuedBytes = 1024 * 1024;
constexpr std::size_t kIoBudget = 64 * 1024;
volatile std::sig_atomic_t stop_requested = 0;

void request_stop(int) { stop_requested = 1; }

struct Connection {
    Connection(chat::UniqueFd fd, chat::ConnectionId id) : socket(std::move(fd)), id(id) {}
    chat::UniqueFd socket;
    chat::ConnectionId id;
    chat::FrameDecoder decoder;
    std::deque<std::string> outgoing;
    std::size_t send_offset = 0;
    std::size_t queued_bytes = 0;
    bool read_closed = false;
    bool failed = false;
    bool announced_online = false;
    std::size_t pending_responses = 0;
    std::string close_reason = "connection_closed";
    std::optional<Clock::time_point> incomplete_since;
    Clock::time_point last_write = Clock::now();
};

struct Delivery { chat::ConnectionId connection; chat::Json message; };
struct PendingDelivery {
    chat::ConnectionId source;
    chat::Json request;
    chat::Json response;
    std::vector<Delivery> events;
    bool ready;
    std::map<std::string, chat::ConnectionId> targets;
};

struct Runtime {
    chat::SessionRegistry sessions;
    chat::AuthWorker& auth;
    chat::HistoryWorker& history;
    std::map<chat::ConnectionId, chat::Json> pending_logins;
    std::map<int, Connection>& connections;
    std::uint64_t next_event = 1;
    std::uint64_t next_delivery = 1;
    std::map<std::uint64_t, PendingDelivery> deliveries{};
};

bool enqueue(Connection& connection, const chat::Json& message) {
    auto frame = chat::encode_frame(message.dump());
    if (frame.size() > kMaxQueuedBytes - connection.queued_bytes) {
        connection.failed = true;
        connection.close_reason = "slow_consumer";
        return false;
    }
    if (connection.outgoing.empty()) {
        connection.last_write = Clock::now();
    }
    connection.queued_bytes += frame.size();
    connection.outgoing.push_back(std::move(frame));
    return true;
}

chat::Json user_json(const chat::UserIdentity& user) {
    return {{"user_id", user.id}, {"username", user.username}};
}

chat::Json online_json(const Runtime& runtime, chat::ConnectionId exclude) {
    auto users = chat::Json::array();
    for (const auto& user : runtime.sessions.online_users(exclude)) {
        users.push_back(user_json(user));
    }
    return users;
}

Connection* find_connection(Runtime& runtime, chat::ConnectionId id) {
    const auto found = std::find_if(runtime.connections.begin(), runtime.connections.end(),
        [id](const auto& entry) { return entry.second.id == id; });
    return found == runtime.connections.end() ? nullptr : &found->second;
}

void flush_deliveries(Runtime& runtime) {
    while (!runtime.deliveries.empty() && runtime.deliveries.begin()->second.ready) {
        auto action = std::move(runtime.deliveries.begin()->second);
        runtime.deliveries.erase(runtime.deliveries.begin());
        if (auto* connection = find_connection(runtime, action.source)) {
            --connection->pending_responses;
            if (!connection->failed) enqueue(*connection, action.response);
        }
        for (const auto& delivery : action.events) {
            if (auto* connection = find_connection(runtime, delivery.connection)) {
                if (!connection->failed && !connection->read_closed) enqueue(*connection, delivery.message);
            }
        }
    }
}

std::vector<Delivery> capture_events(Runtime& runtime, const std::vector<chat::UserEvent>& events) {
    std::vector<Delivery> deliveries;
    for (const auto& entry : events) {
        const chat::Json event = {{"version", 1}, {"type", entry.type},
            {"event_id", "ev-" + std::to_string(runtime.next_event++)}, {"payload", entry.payload}};
        for (const auto& [fd, connection] : runtime.connections) {
            (void)fd;
            const auto* session = runtime.sessions.find(connection.id);
            if (!session || !session->user || session->state != chat::SessionState::Authenticated ||
                connection.failed || connection.read_closed) continue;
            if (std::find(entry.recipients.begin(), entry.recipients.end(), session->user->id) != entry.recipients.end()) {
                // Capture connection IDs now: never deliver an old event to a new login.
                deliveries.push_back({connection.id, event});
            }
        }
    }
    return deliveries;
}

void queue_response(Runtime& runtime, Connection& connection, const chat::Json& request,
                    chat::Json response, const std::vector<chat::UserEvent>& events = {},
                    bool async = false, const chat::Json& work = chat::Json::object(),
                    chat::HistoryOperation operation = chat::HistoryOperation::Append) {
    const auto ticket = runtime.next_delivery++;
    ++connection.pending_responses;
    runtime.deliveries.emplace(ticket, PendingDelivery{connection.id, request, std::move(response),
        capture_events(runtime, events), !async, {}});
    if (async) {
        for (const auto& [fd, peer] : runtime.connections) {
            (void)fd;
            const auto* authenticated = runtime.sessions.find(peer.id);
            if (authenticated && authenticated->user && authenticated->state == chat::SessionState::Authenticated) {
                runtime.deliveries.at(ticket).targets[authenticated->user->id] = peer.id;
            }
        }
        const auto* session = runtime.sessions.find(connection.id);
        if (!runtime.history.submit(ticket, operation, session->user->id, work)) {
            auto& pending = runtime.deliveries.at(ticket);
            pending.ready = true;
            pending.events.clear();
            pending.response = chat::make_error(request["request_id"], "LIMIT_EXCEEDED", "history queue is full");
        }
    }
    flush_deliveries(runtime);
}

void broadcast(Runtime& runtime, const std::string& type, const chat::Json& payload,
               chat::ConnectionId exclude = 0) {
    std::vector<std::string> recipients;
    for (const auto& user : runtime.sessions.online_users(exclude)) recipients.push_back(user.id);
    auto events = capture_events(runtime, {{recipients, type, payload}});
    if (!events.empty()) runtime.deliveries.emplace(runtime.next_delivery++, PendingDelivery{0, {}, {}, std::move(events), true, {}});
    flush_deliveries(runtime);
}

void depart(Connection& connection, Runtime& runtime) {
    runtime.pending_logins.erase(connection.id);
    const auto user = runtime.sessions.begin_close(connection.id);
    if (user && connection.announced_online) {
        connection.announced_online = false;
        broadcast(runtime, "USER_OFFLINE", {{"user_id", user->id}, {"reason", connection.close_reason}},
                  connection.id);
    }
}

bool handle_frame(Connection& connection, const std::string& frame, Runtime& runtime) {
    chat::Json request;
    try {
        request = chat::parse_json(frame);
    } catch (const std::invalid_argument&) {
        return enqueue(connection, chat::make_error(nullptr, "INVALID_JSON",
            "invalid JSON, UTF-8, number or nesting depth"));
    }
    const auto invalid = chat::validate_request(request);
    if (!invalid.empty()) {
        return enqueue(connection, chat::make_error(chat::request_id_of(request), "INVALID_REQUEST", invalid));
    }

    const auto type = request["type"].get<std::string>();
    chat::Json response;
    if (type == "PING") {
        response = chat::make_response(request, {{"pong", true}});
    } else if (type == "ECHO") {
        response = chat::make_response(request, request["payload"]);
    } else if (type == "LOGIN") {
        const auto* session = runtime.sessions.find(connection.id);
        if (session->state == chat::SessionState::Authenticated) {
            response = chat::make_error(request["request_id"], "ALREADY_AUTHENTICATED", "already logged in");
        } else if (session->state == chat::SessionState::Authenticating) {
            response = chat::make_error(request["request_id"], "AUTH_IN_PROGRESS", "authentication is in progress");
        } else {
            const auto& payload = request["payload"];
            if (!payload.contains("username") || !payload["username"].is_string() ||
                !payload.contains("password") || !payload["password"].is_string() ||
                !chat::storage::valid_username(payload["username"].get_ref<const std::string&>()) ||
                !chat::auth::valid_password_length(payload["password"].get_ref<const std::string&>())) {
                response = chat::make_error(request["request_id"], "INVALID_REQUEST", "invalid username or password format");
            } else {
                runtime.sessions.begin_auth(connection.id);
                if (runtime.auth.submit(connection.id, payload["username"].get<std::string>(),
                                        payload["password"].get<std::string>())) {
                    runtime.pending_logins.emplace(connection.id, chat::Json{
                        {"version", 1}, {"type", "LOGIN"}, {"request_id", request["request_id"]},
                        {"payload", chat::Json::object()}});
                    return true;
                }
                runtime.sessions.fail_auth(connection.id);
                response = chat::make_error(request["request_id"], "LIMIT_EXCEEDED", "authentication queue is full");
            }
        }
    } else if (type == "LOGOUT") {
        const auto* session = runtime.sessions.find(connection.id);
        if (session->state != chat::SessionState::Authenticated) {
            response = chat::make_error(request["request_id"], "UNAUTHENTICATED", "login required");
        } else {
            connection.read_closed = true;
            connection.close_reason = "logout";
            response = chat::make_response(request, chat::Json::object());
        }
    } else if (type == "ONLINE_LIST") {
        const auto* session = runtime.sessions.find(connection.id);
        if (session->state != chat::SessionState::Authenticated) {
            response = chat::make_error(request["request_id"], "UNAUTHENTICATED", "login required");
        } else {
            response = chat::make_response(request, {{"users", online_json(runtime, connection.id)}});
        }
    } else if (type == "CHAT_HISTORY") {
        const auto* session = runtime.sessions.find(connection.id);
        const auto& payload = request["payload"];
        const auto valid_string = [&](const char* key, bool required) {
            if (!payload.contains(key)) return !required;
            return payload[key].is_string() && !payload[key].get_ref<const std::string&>().empty() &&
                   payload[key].get_ref<const std::string&>().size() <= 64;
        };
        bool valid = valid_string("peer_user_id", true) && valid_string("before", false);
        if (valid && type == "CHAT_HISTORY") {
            valid = payload["peer_user_id"] != (session->user ? session->user->id : "");
            if (payload.contains("before")) {
                const auto cursor = payload["before"].get<std::string>();
                valid = valid && cursor.size() <= 19 && cursor.find_first_not_of("0123456789") == std::string::npos &&
                    cursor.front() != '0' && (cursor.size() < 19 || cursor <= "9223372036854775807");
            }
        }
        if (session->state != chat::SessionState::Authenticated || !session->user) {
            response = chat::make_error(request["request_id"], "UNAUTHENTICATED", "login required");
        } else if (!valid) {
            response = chat::make_error(request["request_id"], "INVALID_REQUEST", "invalid history parameters");
        } else if (!runtime.history.has_capacity() || runtime.deliveries.size() >= 128) {
            return enqueue(connection, chat::make_error(request["request_id"], "LIMIT_EXCEEDED", "history queue is full"));
        } else {
            queue_response(runtime, connection, request, {}, {}, true, payload, chat::HistoryOperation::Read);
            return true;
        }
    } else if (type == "USER_SEARCH" || type == "FRIEND_REQUEST" || type == "FRIEND_RESPOND" ||
               type == "FRIEND_REQUESTS" || type == "FRIEND_LIST" || type == "CHAT_LIST" || type == "PRIVATE_MESSAGE" || type == "CHAT_MARK_READ") {
        const auto* session = runtime.sessions.find(connection.id);
        if (session->state != chat::SessionState::Authenticated || !session->user) {
            response = chat::make_error(request["request_id"], "UNAUTHENTICATED", "login required");
        } else if (runtime.deliveries.size() >= 128 || !runtime.history.has_capacity()) {
            return enqueue(connection, chat::make_error(request["request_id"], "LIMIT_EXCEEDED", "storage queue is full"));
        } else {
            const auto operation = type == "USER_SEARCH" ? chat::HistoryOperation::Search :
                type == "FRIEND_REQUEST" ? chat::HistoryOperation::FriendRequest :
                type == "FRIEND_RESPOND" ? chat::HistoryOperation::FriendRespond :
                type == "FRIEND_REQUESTS" ? chat::HistoryOperation::FriendRequests :
                type == "PRIVATE_MESSAGE" ? chat::HistoryOperation::Append :
                type == "CHAT_MARK_READ" ? chat::HistoryOperation::MarkRead : chat::HistoryOperation::List;
            queue_response(runtime, connection, request, {}, {}, true, request["payload"], operation);
            return true;
        }
    } else if (type == "GROUP_CREATE" || type == "GROUP_LIST" || type == "GROUP_MEMBERS" ||
               type == "GROUP_INVITE" || type == "GROUP_INVITES" || type == "GROUP_INVITE_ACCEPT" ||
               type == "GROUP_INVITE_REJECT" || type == "GROUP_LEAVE" || type == "GROUP_MESSAGE" ||
               type == "GROUP_HISTORY" || type == "GROUP_MARK_READ") {
        const auto* session = runtime.sessions.find(connection.id);
        if (session->state != chat::SessionState::Authenticated || !session->user) {
            response = chat::make_error(request["request_id"], "UNAUTHENTICATED", "login required");
        } else if (runtime.deliveries.size() >= 128 || !runtime.history.has_capacity()) {
            return enqueue(connection, chat::make_error(request["request_id"], "LIMIT_EXCEEDED", "storage queue is full"));
        } else {
            const auto operation = type == "GROUP_CREATE" ? chat::HistoryOperation::GroupCreate :
                type == "GROUP_LIST" ? chat::HistoryOperation::GroupList :
                type == "GROUP_MEMBERS" ? chat::HistoryOperation::GroupMembers :
                type == "GROUP_INVITE" ? chat::HistoryOperation::GroupInvite :
                type == "GROUP_INVITES" ? chat::HistoryOperation::GroupInvites :
                type == "GROUP_INVITE_ACCEPT" ? chat::HistoryOperation::GroupAccept :
                type == "GROUP_INVITE_REJECT" ? chat::HistoryOperation::GroupReject :
                type == "GROUP_LEAVE" ? chat::HistoryOperation::GroupLeave :
                type == "GROUP_MESSAGE" ? chat::HistoryOperation::GroupMessage :
                type == "GROUP_HISTORY" ? chat::HistoryOperation::GroupHistory : chat::HistoryOperation::GroupMarkRead;
            queue_response(runtime, connection, request, {}, {}, true, request["payload"], operation);
            return true;
        }
    } else {
        const bool planned = chat::is_planned_operation(type);
        response = chat::make_error(request["request_id"],
            planned ? "NOT_IMPLEMENTED" : "UNKNOWN_TYPE",
            planned ? "operation is specified but not implemented yet"
                    : "unknown operation");
    }
    const auto serialized = response.dump();
    if (serialized.size() > chat::kMaxPayloadBytes) {
        response = chat::make_error(request["request_id"], "RESPONSE_TOO_LARGE",
                                    "response exceeds 65536 bytes");
    } else {
        try {
            // ECHO's response envelope adds one nesting level to the result.
            // Never produce an envelope that a conforming client must reject.
            chat::parse_json(serialized);
        } catch (const std::invalid_argument&) {
            response = chat::make_error(request["request_id"], "INVALID_REQUEST",
                                       "ECHO payload is too deeply nested for the response envelope");
        }
    }
    if (runtime.deliveries.size() >= 128 || type == "PING" || type == "ECHO") {
        enqueue(connection, response);
    } else {
        queue_response(runtime, connection, request, response);
    }
    if (connection.read_closed) {
        depart(connection, runtime);
    }
    return !connection.failed;
}

bool receive_ready(Connection& connection, Runtime& runtime) {
    std::array<char, 8192> buffer{};
    std::size_t received_this_round = 0;
    while (received_this_round < kIoBudget) {
        const auto received = ::recv(connection.socket.get(), buffer.data(), buffer.size(), 0);
        if (received > 0) {
            received_this_round += static_cast<std::size_t>(received);
            try {
                for (const auto& frame : connection.decoder.feed(buffer.data(), received)) {
                    if (!handle_frame(connection, frame, runtime)) {
                        return false;
                    }
                    if (connection.read_closed) {
                        return true;
                    }
                }
            } catch (const std::length_error&) {
                connection.close_reason = "protocol_error";
                return false;
            }
            if (connection.decoder.has_pending()) {
                if (!connection.incomplete_since) {
                    connection.incomplete_since = Clock::now();
                }
            } else {
                connection.incomplete_since.reset();
            }
        } else if (received == 0) {
            // A FIN after complete requests still permits flushing their responses.
            connection.read_closed = true;
            if (connection.decoder.has_pending()) {
                connection.close_reason = "protocol_error";
            }
            return !connection.decoder.has_pending();
        } else if (errno == EINTR) {
            continue;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return true;
            }
            connection.close_reason = "socket_error";
            return false;
        }
    }
    return true;
}

bool send_ready(Connection& connection) {
    std::size_t sent_this_round = 0;
    while (!connection.outgoing.empty() && sent_this_round < kIoBudget) {
        const auto& frame = connection.outgoing.front();
        const auto count = std::min(frame.size() - connection.send_offset, kIoBudget - sent_this_round);
        const auto sent = ::send(connection.socket.get(), frame.data() + connection.send_offset,
                                 count, MSG_NOSIGNAL);
        if (sent > 0) {
            const auto bytes = static_cast<std::size_t>(sent);
            connection.send_offset += bytes;
            connection.queued_bytes -= bytes;
            sent_this_round += bytes;
            connection.last_write = Clock::now();
            if (connection.send_offset == frame.size()) {
                connection.outgoing.pop_front();
                connection.send_offset = 0;
            }
        } else if (sent < 0 && errno == EINTR) {
            continue;
        } else {
            if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                return true;
            }
            connection.close_reason = "socket_error";
            return false;
        }
    }
    return true;
}

void accept_ready(int listener, std::map<int, Connection>& connections, chat::SessionRegistry& sessions) {
    for (int accepted = 0; accepted < 16; ++accepted) {
        chat::UniqueFd socket(::accept4(listener, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC));
        if (socket.get() < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                std::cerr << "accept failed, errno=" << errno << '\n';
            }
            break;
        }
        if (connections.size() >= kMaxConnections) {
            // Reject excess connections without creating an unbounded queue.
            continue;
        }
        const int fd = socket.get();
        auto inserted = connections.emplace(fd, Connection(std::move(socket), sessions.open()));
        enqueue(inserted.first->second, chat::make_hello());
        std::cerr << "connected fd=" << fd << " active=" << connections.size() << '\n';
    }
}

void apply_auth_results(Runtime& runtime, std::map<int, Connection>& connections) {
    for (auto& result : runtime.auth.take_results()) {
        const auto pending = runtime.pending_logins.find(result.connection_id);
        if (pending == runtime.pending_logins.end()) {
            continue;
        }
        const auto request = std::move(pending->second);
        runtime.pending_logins.erase(pending);
        const auto connection = std::find_if(connections.begin(), connections.end(), [&](const auto& entry) {
            return entry.second.id == result.connection_id;
        });
        if (connection == connections.end() || connection->second.read_closed || connection->second.failed) {
            continue;
        }
        chat::Json response;
        if (result.internal_error) {
            runtime.sessions.fail_auth(result.connection_id);
            response = chat::make_error(request["request_id"], "INTERNAL_ERROR", "authentication unavailable");
        } else if (!result.user) {
            runtime.sessions.fail_auth(result.connection_id);
            response = chat::make_error(request["request_id"], "INVALID_CREDENTIALS", "invalid username or password");
        } else {
            const auto outcome = runtime.sessions.authenticate(result.connection_id, *result.user);
            if (outcome == chat::AuthOutcome::Stale) {
                continue;
            }
            if (outcome == chat::AuthOutcome::AlreadyOnline) {
                response = chat::make_error(request["request_id"], "ALREADY_ONLINE", "account is already online");
            } else {
                response = chat::make_response(request, {{"user", user_json(*result.user)},
                    {"online_users", online_json(runtime, result.connection_id)},
                    {"groups", chat::Json::array()}});
            }
        }
        queue_response(runtime, connection->second, request, response);
        if (!connection->second.failed && response["type"] == "RESPONSE") {
            connection->second.announced_online = true;
            broadcast(runtime, "USER_ONLINE", {{"user", user_json(*result.user)}}, result.connection_id);
        }
    }
}

void apply_history_results(Runtime& runtime) {
    for (auto& result : runtime.history.take_results()) {
        const auto found = runtime.deliveries.find(result.ticket);
        if (found == runtime.deliveries.end()) continue;
        auto& pending = found->second;
        if (!result.error.empty()) {
            pending.events.clear();
            pending.response = chat::make_error(pending.request["request_id"], result.error, "history operation failed");
        } else {
            pending.response = chat::make_response(pending.request, result.result);
            for (auto& delivery : capture_events(runtime, result.events)) {
                const bool original_session = std::any_of(pending.targets.begin(), pending.targets.end(),
                    [&](const auto& target) { return target.second == delivery.connection; });
                if (original_session) pending.events.push_back(std::move(delivery));
            }
        }
        pending.ready = true;
    }
    flush_deliveries(runtime);
}

void run(int listener, chat::AuthWorker& auth, chat::HistoryWorker& history) {
    std::map<int, Connection> connections;
    Runtime runtime{{}, auth, history, {}, connections};
    while (!stop_requested) {
        std::vector<pollfd> watched{{listener, POLLIN, 0}, {auth.notification_fd(), POLLIN, 0}, {history.notification_fd(), POLLIN, 0}};
        for (const auto& [fd, connection] : connections) {
            short events = connection.read_closed ? 0 : POLLIN;
            if (!connection.outgoing.empty()) {
                events = static_cast<short>(events | POLLOUT);
            }
            watched.push_back({fd, events, 0});
        }
        const int ready = ::poll(watched.data(), watched.size(), 200);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            throw std::runtime_error("poll failed");
        }
        if (watched.front().revents & (POLLERR | POLLHUP | POLLNVAL)) {
            throw std::runtime_error("listener failed");
        }
        if (watched.front().revents & POLLIN) {
            accept_ready(listener, connections, runtime.sessions);
        }
        if (watched[1].revents & POLLIN) {
            apply_auth_results(runtime, connections);
        }
        if (watched[2].revents & POLLIN) apply_history_results(runtime);
        for (std::size_t i = 3; i < watched.size(); ++i) {
            const auto fd = watched[i].fd;
            const auto events = watched[i].revents;
            auto& connection = connections.at(fd);
            bool alive = !connection.failed && !(events & (POLLERR | POLLNVAL));
            if (events & (POLLERR | POLLNVAL)) {
                connection.close_reason = "socket_error";
            }
            if (alive && !connection.read_closed && (events & (POLLIN | POLLHUP))) {
                alive = receive_ready(connection, runtime);
            }
            if (alive && (events & POLLOUT)) {
                alive = send_ready(connection);
            }
            const auto now = Clock::now();
            if (connection.incomplete_since && now - *connection.incomplete_since > std::chrono::seconds(15)) {
                connection.close_reason = "protocol_error";
                alive = false;
            }
            if (!connection.outgoing.empty() && now - connection.last_write > std::chrono::seconds(30)) {
                connection.close_reason = "slow_consumer";
                alive = false;
            }
            if (!alive || connection.read_closed) {
                depart(connection, runtime);
            }
            if (!alive || (connection.read_closed && connection.outgoing.empty() && connection.pending_responses == 0)) {
                runtime.pending_logins.erase(connection.id);
                runtime.sessions.disconnect(connection.id);
                connections.erase(fd);
                std::cerr << "disconnected fd=" << fd << " active=" << connections.size() << '\n';
            }
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string(argv[1]) == "--help") {
            std::cout << "Usage: chat_server [IPv4 bind address] [port] [database path]\n"
                         "Defaults: 127.0.0.1 5555 data/chatapp.sqlite3. Port 0 selects an available port.\n";
            return 0;
        }
        if (argc > 4) {
            throw std::invalid_argument("usage: chat_server [IPv4 bind address] [port] [database path]");
        }
        const std::string host = argc > 1 ? argv[1] : "127.0.0.1";
        const int port = argc > 2 ? chat::parse_port(argv[2], true) : 5555;
        const std::string database = argc > 3 ? argv[3] : "data/chatapp.sqlite3";
        chat::AuthWorker auth(database);
        chat::HistoryWorker history(database);
        std::signal(SIGINT, request_stop);
        std::signal(SIGTERM, request_stop);
        int bound_port = 0;
        auto listener = chat::make_listener(host, port, bound_port);
        std::cout << "LISTENING " << host << ' ' << bound_port << std::endl;
        run(listener.get(), auth, history);
        std::cerr << "server stopped\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "server: " << error.what() << '\n';
        return 1;
    }
}
