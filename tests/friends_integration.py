#!/usr/bin/env python3
"""Persistent friendships and offline messaging over real TCP and the terminal client."""
import argparse
import json
from pathlib import Path
import queue
import sqlite3
import subprocess
import threading
import unittest

from server_case import ChatServerTests


class FriendsTests(ChatServerTests):
    def error(self, response, code):
        self.assertEqual(response["type"], "ERROR", response)
        self.assertEqual(response["payload"]["code"], code)

    def test_conversation_recency_is_persistent_scoped_and_uses_sent_and_received_messages(self):
        a, b, c, d = (self.peer(name) for name in ("alice", "bob", "charlie", "david"))
        for peer in (b, c, d):
            self.start_chat(a, peer)
        self.send(a, b, None, "Tin Alice gửi Bob")
        self.send(c, a, None, "Tin Charlie gửi Alice mới hơn")
        metadata = self.result(a.call("FRIEND_LIST"))["last_message_ids"]
        self.assertGreater(int(metadata[c.user["user_id"]]), int(metadata[b.user["user_id"]]))
        self.assertEqual(metadata[d.user["user_id"]], "0")
        self.assertEqual(self.result(d.call("FRIEND_LIST"))["last_message_ids"], {a.user["user_id"]: "0"})
        self.send(a, b, None, "Tin mới nhất cho Bob")
        metadata = self.result(a.call("CHAT_LIST"))["last_message_ids"]
        self.assertGreater(int(metadata[b.user["user_id"]]), int(metadata[c.user["user_id"]]))
        latest = self.history(a, b)["messages"][-1]
        self.assertEqual(metadata[b.user["user_id"]], latest["history_id"])
        with sqlite3.connect(self.db) as database:
            # Equal timestamps and int64 IDs beyond JavaScript Number's precision cannot erase ordering.
            database.execute("UPDATE private_messages SET sent_at='2026-12-10T00:00:00Z'")
            database.execute("UPDATE sqlite_sequence SET seq=9007199254740992 WHERE name='private_messages'")
        sent = self.result(c.call("PRIVATE_MESSAGE", {"peer_user_id": a.user["user_id"], "text": "ID int64 lớn"}))
        event = a.event("PRIVATE_MESSAGE")
        c.event("PRIVATE_MESSAGE")
        self.assertEqual(event["message_id"], sent["message_id"])
        self.assertGreater(int(event["history_id"]), 9007199254740992)
        metadata = self.result(a.call("FRIEND_LIST"))["last_message_ids"]
        self.assertEqual(metadata[c.user["user_id"]], event["history_id"])
        self.stop_server(); self.start_server()
        a = self.peer("alice")
        self.assertEqual(self.result(a.call("FRIEND_LIST"))["last_message_ids"], metadata)

    def test_username_search_finds_offline_users_and_validates_input(self):
        a = self.peer("alice")
        bob = self.result(a.call("USER_SEARCH", {"username": "@bob"}))
        self.assertEqual(bob["user"]["username"], "bob")
        self.assertEqual(bob["relationship"], "none")
        self.assertEqual(self.result(a.call("USER_SEARCH", {"username": "bob"}))["user"], bob["user"])
        self.assertIsNone(self.result(a.call("USER_SEARCH", {"username": "nobody_here"}))["user"])
        self.assertEqual(self.result(a.call("USER_SEARCH", {"username": "@alice"}))["relationship"], "self")
        for value in (None, [], "a", "@@bob", "bob' OR 1=1", "b" * 33):
            self.error(a.call("USER_SEARCH", {"username": value}), "INVALID_REQUEST")
        self.error(a.call("FRIEND_REQUEST", {"target_user_id": a.user["user_id"]}), "SELF_TARGET")
        self.error(a.call("FRIEND_REQUEST", {"target_user_id": "missing"}), "NOT_FOUND")

    def test_preview_and_read_cursors_are_persistent_monotonic_and_private(self):
        a, b, c, outsider = (self.peer(name) for name in ("alice", "bob", "charlie", "david"))
        self.start_chat(a, b); self.start_chat(b, c)
        empty = self.result(a.call("FRIEND_LIST"))["conversations"][b.user["user_id"]]
        self.assertEqual(empty, {"last_message": None, "read_through": "0", "activity_id": "0"})
        self.send(b, a, None, "Tin chưa đọc 👋")
        summary = self.result(a.call("FRIEND_LIST"))["conversations"][b.user["user_id"]]
        first = summary["last_message"]["history_id"]
        self.assertEqual(summary["last_message"]["text"], "Tin chưa đọc 👋")
        self.assertEqual(summary["last_message"]["sender_id"], b.user["user_id"])
        self.assertEqual(summary["read_through"], "0")
        mark = {"peer_user_id": b.user["user_id"], "history_id": first, "reader_id": b.user["user_id"]}
        anonymous = self.peer()
        self.error(anonymous.call("CHAT_MARK_READ", mark), "UNAUTHENTICATED")
        self.result(a.call("CHAT_MARK_READ", mark))
        self.assertEqual(a.event("CHAT_READ"), {"peer_user_id": b.user["user_id"], "read_through": first})
        self.assertTrue(b.quiet("CHAT_READ"))
        self.assertEqual(self.result(b.call("FRIEND_LIST"))["conversations"][a.user["user_id"]]["read_through"], "0")
        self.send(b, a, None, "Tin mới sau khi đã đọc")
        summary = self.result(a.call("FRIEND_LIST"))["conversations"][b.user["user_id"]]
        latest = summary["last_message"]["history_id"]
        self.assertEqual(summary["read_through"], first)
        self.result(a.call("CHAT_MARK_READ", {"peer_user_id": b.user["user_id"], "history_id": latest}))
        self.assertEqual(self.result(a.call("CHAT_MARK_READ", mark))["read_through"], latest)
        self.send(c, b, None, "Tin của người khác")
        foreign = self.history(b, c)["messages"][-1]["history_id"]
        self.error(a.call("CHAT_MARK_READ", {"peer_user_id": b.user["user_id"], "history_id": foreign}), "NOT_FOUND")
        self.error(outsider.call("CHAT_MARK_READ", {"peer_user_id": b.user["user_id"], "history_id": first}), "NOT_FOUND")
        for invalid in ("0", "-1", "1.0", "9223372036854775808", True, []):
            self.error(a.call("CHAT_MARK_READ", {"peer_user_id": b.user["user_id"], "history_id": invalid}), "INVALID_REQUEST")
        self.error(a.call("CHAT_MARK_READ", {"peer_user_id": b.user["user_id"], "history_id": "9223372036854775807"}), "NOT_FOUND")
        self.stop_server(); self.start_server()
        a = self.peer("alice")
        summary = self.result(a.call("FRIEND_LIST"))["conversations"][b.user["user_id"]]
        self.assertEqual(summary["read_through"], latest)
        self.assertEqual(summary["last_message"]["history_id"], latest)

    def test_previews_keep_a_full_friend_page_under_the_frame_limit(self):
        a = self.peer("alice")
        with sqlite3.connect(self.db) as database:
            password_hash = database.execute("SELECT password_hash FROM users LIMIT 1").fetchone()[0]
            for index in range(50):
                peer = "u_" + f"{index:032x}"
                database.execute("INSERT INTO users(id,username,password_hash) VALUES(?,?,?)", (peer, "preview_" + f"{index:024d}", password_hash))
                database.execute("INSERT INTO friendships(first_id,second_id) VALUES(?,?)", tuple(sorted([a.user["user_id"], peer])))
                database.execute("INSERT INTO private_messages(message_id,conversation_id,sender_id,recipient_id,text,sent_at) VALUES(?,?,?,?,?,?)",
                    (f"preview-{index}", "test", peer, a.user["user_id"], "\x01" * 4096, "2026-12-11T00:00:00Z"))
        response = a.call("FRIEND_LIST")
        self.assertLess(len(json.dumps(response, ensure_ascii=False).encode()), 65536)
        result = self.result(response)
        self.assertEqual(len(result["users"]), 50)
        self.assertIsNone(result["next_after_user_id"])
        for summary in result["conversations"].values():
            self.assertEqual(summary["last_message"]["text"], "\x01" * 120)
            self.assertEqual(summary["read_through"], "0")

    def test_request_and_friendship_survive_restart_then_messages_work_offline(self):
        a = self.peer("alice")
        bob = self.result(a.call("USER_SEARCH", {"username": "@bob"}))["user"]
        request = self.result(a.call("FRIEND_REQUEST", {"target_user_id": bob["user_id"]}))
        self.assertEqual(len(self.result(a.call("FRIEND_REQUESTS"))["outgoing"]), 1)
        self.assertEqual(self.result(a.call("USER_SEARCH", {"username": "bob"}))["relationship"], "outgoing")
        self.stop_server(); self.start_server()
        a, b = self.peer("alice"), self.peer("bob")
        self.assertEqual(self.result(b.call("FRIEND_REQUESTS"))["incoming"], [request])
        self.assertEqual(self.result(b.call("USER_SEARCH", {"username": "alice"}))["relationship"], "incoming")
        self.result(b.call("FRIEND_RESPOND", {"friend_request_id": request["friend_request_id"], "accept": True}))
        a.event("FRIEND_ACCEPTED"); b.event("FRIEND_ACCEPTED")
        self.stop_server(); self.start_server()
        a = self.peer("alice")
        self.assertEqual(self.result(a.call("FRIEND_LIST"))["users"], [bob])
        sent = self.result(a.call("PRIVATE_MESSAGE", {"peer_user_id": bob["user_id"], "text": "Tin lúc bạn offline 👋"}))
        self.assertEqual(a.event("PRIVATE_MESSAGE")["message_id"], sent["message_id"])
        self.stop_server(); self.start_server()
        b = self.peer("bob")
        alice = self.result(b.call("FRIEND_LIST"))["users"][0]
        saved = self.result(b.call("CHAT_HISTORY", {"peer_user_id": alice["user_id"]}))["messages"]
        self.assertEqual([message["text"] for message in saved], ["Tin lúc bạn offline 👋"])
        self.assertEqual(saved[0]["message_id"], sent["message_id"])
        self.assertEqual(self.result(b.call("FRIEND_REQUESTS")), {"incoming": [], "outgoing": []})

    def test_only_the_recipient_can_accept_and_nonfriends_cannot_send(self):
        a, b, c = (self.peer(name) for name in ("alice", "bob", "charlie"))
        self.error(a.call("PRIVATE_MESSAGE", {"peer_user_id": b.user["user_id"], "text": "No", "sender_id": c.user["user_id"]}), "NOT_FRIENDS")
        pending = self.result(a.call("FRIEND_REQUEST", {"target_user_id": b.user["user_id"]}))["friend_request_id"]
        b.event("FRIEND_REQUESTED")
        for outsider in (a, c):
            self.error(outsider.call("FRIEND_RESPOND", {"friend_request_id": pending, "accept": True}), "FORBIDDEN")
        self.error(b.call("FRIEND_RESPOND", {"friend_request_id": pending, "accept": "true"}), "INVALID_REQUEST")
        self.result(b.call("FRIEND_RESPOND", {"friend_request_id": pending, "accept": False}))
        a.event("FRIEND_REJECTED"); b.event("FRIEND_REJECTED")
        self.assertEqual(self.result(a.call("FRIEND_LIST"))["users"], [])
        self.error(b.call("FRIEND_RESPOND", {"friend_request_id": pending, "accept": True}), "NOT_FOUND")
        self.start_chat(a, b)
        self.error(a.call("FRIEND_REQUEST", {"target_user_id": b.user["user_id"]}), "ALREADY_FRIENDS")
        self.assertEqual(self.result(a.call("USER_SEARCH", {"username": "bob"}))["relationship"], "friend")
        self.error(c.call("PRIVATE_MESSAGE", {"peer_user_id": b.user["user_id"], "text": "No", "user_id": a.user["user_id"]}), "NOT_FRIENDS")

    def test_crossing_requests_reserve_one_pending_pair_and_multiple_friends_can_chat(self):
        a, b, c = (self.peer(name) for name in ("alice", "bob", "charlie"))
        ar = a.begin("FRIEND_REQUEST", {"target_user_id": b.user["user_id"]})
        br = b.begin("FRIEND_REQUEST", {"target_user_id": a.user["user_id"]})
        responses = [a.response(ar), b.response(br)]
        self.assertEqual(sum(item["type"] == "RESPONSE" for item in responses), 1)
        for response in responses:
            if response["type"] == "ERROR": self.error(response, "ALREADY_REQUESTED")
        sender, recipient = (a, b) if responses[0]["type"] == "RESPONSE" else (b, a)
        pending = self.result(recipient.call("FRIEND_REQUESTS"))["incoming"][0]["friend_request_id"]
        recipient.event("FRIEND_REQUESTED")
        first = recipient.begin("FRIEND_RESPOND", {"friend_request_id": pending, "accept": True})
        second = recipient.begin("FRIEND_RESPOND", {"friend_request_id": pending, "accept": True})
        self.result(recipient.response(first)); self.error(recipient.response(second), "NOT_FOUND")
        sender.event("FRIEND_ACCEPTED"); recipient.event("FRIEND_ACCEPTED")
        self.start_chat(a, c)
        self.send(a, b, None, "Chỉ Bob nhận tin này")
        self.assertTrue(c.quiet("PRIVATE_MESSAGE"))
        self.send(a, c, None, "Tin riêng cho Charlie")
        self.assertTrue(b.quiet("PRIVATE_MESSAGE"))
        self.send(b, a, None, "Bob trả lời mà không cần mời lại")
        self.assertEqual(len(self.result(a.call("FRIEND_LIST"))["users"]), 2)

    def test_authentication_validation_and_removed_private_invites(self):
        anonymous = self.peer()
        for operation in ("USER_SEARCH", "FRIEND_REQUEST", "FRIEND_RESPOND", "FRIEND_REQUESTS", "FRIEND_LIST", "PRIVATE_MESSAGE", "CHAT_HISTORY"):
            self.error(anonymous.call(operation), "UNAUTHENTICATED")
        a, b = self.peer("alice"), self.peer("bob")
        for old in ("CHAT_REQUEST", "CHAT_ACCEPT", "CHAT_REJECT", "CHAT_END"):
            self.error(a.call(old), "UNKNOWN_TYPE")
        self.start_chat(a, b)
        for text in ("", " \n\t", "é" * 2049, None, 42):
            self.error(a.call("PRIVATE_MESSAGE", {"peer_user_id": b.user["user_id"], "text": text}), "INVALID_REQUEST")
        self.send(a, b, None, "é" * 2048)

    def test_existing_message_pairs_migrate_to_friends_without_losing_history(self):
        a, b = self.peer("alice"), self.peer("bob")
        aid, bid = a.user["user_id"], b.user["user_id"]
        self.stop_server()
        with sqlite3.connect(self.db) as database:
            database.execute("DELETE FROM schema_migrations WHERE name='friends_v1'")
            database.execute("INSERT INTO private_messages(message_id,conversation_id,sender_id,recipient_id,text,sent_at) VALUES(?,?,?,?,?,?)", ("old-message", "c1", aid, bid, "Tin cũ trước tính năng kết bạn", "2026-12-10T00:00:00Z"))
        self.start_server()
        a = self.peer("alice")
        self.assertEqual(self.result(a.call("FRIEND_LIST"))["users"][0]["user_id"], bid)
        self.assertEqual(self.result(a.call("CHAT_HISTORY", {"peer_user_id": bid}))["messages"][0]["message_id"], "old-message")
        self.result(a.call("PRIVATE_MESSAGE", {"peer_user_id": bid, "text": "Gửi thêm khi Bob offline"}))
        self.stop_server(); self.start_server()
        a = self.peer("alice")
        self.assertEqual(len(self.result(a.call("FRIEND_LIST"))["users"]), 1)

    def test_terminal_search_friend_request_and_offline_message(self):
        b = self.peer("eve")
        cli = subprocess.Popen([self.CLIENT, "127.0.0.1", str(self.port)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", bufsize=1)
        output = queue.Queue()
        reader = threading.Thread(target=lambda: [output.put(line) for line in cli.stdout], daemon=True)
        reader.start()
        def command(text):
            cli.stdin.write(text + "\n"); cli.stdin.flush()
        def wait(operation):
            while True:
                line = output.get(timeout=5)
                if "{" not in line: continue
                try: message = json.loads(line[line.index("{"):])
                except json.JSONDecodeError: continue
                if message.get("type") == operation or message.get("payload", {}).get("operation") == operation:
                    self.assertNotEqual(message["type"], "ERROR", message)
                    return message
        try:
            command("/login david"); command("Chatapp123!"); wait("LOGIN")
            command("/find @eve"); wait("USER_SEARCH")
            command("/add @eve"); wait("FRIEND_REQUEST")
            request = b.event("FRIEND_REQUESTED")
            self.result(b.call("FRIEND_RESPOND", {"friend_request_id": request["friend_request_id"], "accept": True}))
            wait("FRIEND_ACCEPTED"); b.event("FRIEND_ACCEPTED")
            self.result(b.call("LOGOUT")); wait("USER_OFFLINE")
            command("/msg @eve Tin offline từ terminal 👋"); wait("PRIVATE_MESSAGE")
            command("/logout"); wait("LOGOUT")
            self.assertEqual(cli.wait(timeout=5), 0)
            b = self.peer("eve")
            david = self.result(b.call("FRIEND_LIST"))["users"][0]
            self.assertEqual(self.result(b.call("CHAT_HISTORY", {"peer_user_id": david["user_id"]}))["messages"][0]["text"], "Tin offline từ terminal 👋")
        finally:
            if cli.poll() is None: cli.terminate(); cli.wait(timeout=5)
            reader.join(timeout=2); cli.stdin.close(); cli.stdout.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--server", required=True); parser.add_argument("--seed", required=True); parser.add_argument("--client", required=True)
    args, remaining = parser.parse_known_args()
    FriendsTests.SERVER, FriendsTests.SEED, FriendsTests.CLIENT = (str(Path(value).resolve()) for value in (args.server, args.seed, args.client))
    unittest.main(argv=[__file__, *remaining], verbosity=2)
