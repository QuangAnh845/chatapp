#!/usr/bin/env python3
"""Durable private history, authorization, pagination and asynchronous write failure."""
import argparse
from pathlib import Path
import select
import sqlite3
import subprocess
import tempfile
import unittest

from private_chat_integration import Peer


class HistoryTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="chatapp-history-")
        self.db = str(Path(self.temporary.name) / "chatapp.sqlite3")
        subprocess.run([SEED, self.db], check=True, capture_output=True, timeout=20)
        self.peers = []
        self.start_server()

    def start_server(self):
        self.server = subprocess.Popen([SERVER, "127.0.0.1", "0", self.db], stdout=subprocess.PIPE,
                                       stderr=subprocess.PIPE, text=True)
        if not select.select([self.server.stdout], [], [], 5)[0]:
            self.server.kill()
            raise RuntimeError("history server startup timed out")
        line = self.server.stdout.readline()
        self.assertTrue(line.startswith("LISTENING "), line)
        self.port = int(line.split()[2])

    def stop_server(self):
        for peer in self.peers:
            peer.close()
        self.peers = []
        self.server.terminate()
        self.assertEqual(self.server.wait(timeout=10), 0)
        self.server.stdout.close()
        self.server.stderr.close()

    def tearDown(self):
        self.stop_server()
        self.temporary.cleanup()

    def peer(self, username=None):
        peer = Peer(self.port)
        self.peers.append(peer)
        return peer.login(username) if username else peer

    def start_chat(self, a, b):
        invite = self.result(a.call("CHAT_REQUEST", {"target_user_id": b.user["user_id"]}))["chat_request_id"]
        b.event("CHAT_REQUESTED")
        conversation = self.result(b.call("CHAT_ACCEPT", {"chat_request_id": invite}))["conversation_id"]
        a.event("CHAT_STARTED")
        b.event("CHAT_STARTED")
        return conversation

    def result(self, response):
        self.assertEqual(response["type"], "RESPONSE", response)
        return response["payload"]["result"]

    def send(self, a, b, conversation, text):
        result = self.result(a.call("PRIVATE_MESSAGE", {"conversation_id": conversation, "text": text}))
        for peer in (a, b):
            self.assertEqual(peer.event("PRIVATE_MESSAGE")["message_id"], result["message_id"])
        return result["message_id"]

    def history(self, actor, peer, **extra):
        return self.result(actor.call("CHAT_HISTORY", {"peer_user_id": peer.user["user_id"], **extra}))

    def test_history_survives_logout_and_server_restart_and_ids_do_not_collide(self):
        a, b = self.peer("alice"), self.peer("bob")
        conversation = self.start_chat(a, b)
        first = self.send(a, b, conversation, "Chào Bob 👋\n' OR 1=1; -- <script>text</script>")
        self.send(b, a, conversation, "Chào Alice! Tin nhắn được lưu.")
        bob_user = b.user
        self.result(b.call("LOGOUT"))
        self.assertEqual(a.event("CHAT_ENDED")["reason"], "logout")
        self.assertEqual(self.result(a.call("CHAT_LIST"))["users"], [bob_user])
        self.assertEqual(len(self.history(a, b)["messages"]), 2)
        self.stop_server()
        self.start_server()
        a, b = self.peer("alice"), self.peer("bob")
        saved = self.history(a, b)["messages"]
        self.assertEqual(saved[0]["message_id"], first)
        self.assertEqual(saved[0]["sender"], a.user)
        self.assertIn("<script>text</script>", saved[0]["text"])
        self.assertEqual(self.history(b, a)["messages"], saved)
        second_conversation = self.start_chat(a, b)
        second = self.send(a, b, second_conversation, "Tin sau khi server khởi động lại.")
        self.assertNotEqual(first, second)
        self.assertEqual(len(self.history(a, b)["messages"]), 3)
        with sqlite3.connect(self.db) as database:
            self.assertEqual(database.execute("PRAGMA integrity_check").fetchone()[0], "ok")
            self.assertEqual(database.execute("SELECT count(*) FROM private_messages").fetchone()[0], 3)

    def test_history_pagination_is_bounded_stable_and_has_no_duplicates(self):
        a, b = self.peer("alice"), self.peer("bob")
        conversation = self.start_chat(a, b)
        expected = [self.send(a, b, conversation, f"Tin {index}") for index in range(25)]
        expected.extend(self.send(b, a, conversation, "\x01" * 4096) for _ in range(3))
        page = self.history(a, b)
        self.assertLessEqual(len(page["messages"]), 20)
        self.assertIsNotNone(page["next_before"])
        newest = self.send(a, b, conversation, "Tin mới khi đang xem lịch sử")
        seen = []
        while True:
            self.assertLess(len(str(page).encode()), 65536)
            seen[0:0] = [message["message_id"] for message in page["messages"]]
            if page["next_before"] is None:
                break
            page = self.history(a, b, before=page["next_before"])
        self.assertEqual(seen, expected)
        self.assertNotIn(newest, seen)
        self.assertEqual(len(seen), len(set(seen)))

    def test_history_cannot_read_other_peoples_messages_or_forge_the_reader(self):
        a, b, c = (self.peer(name) for name in ("alice", "bob", "charlie"))
        self.send(a, b, self.start_chat(a, b), "Nội dung chỉ dành cho Alice và Bob")
        self.assertEqual(self.history(c, b, user_id=a.user["user_id"], sender_id=a.user["user_id"])["messages"], [])
        self.assertEqual(self.result(c.call("CHAT_LIST", {"user_id": a.user["user_id"]}))["users"], [])
        anonymous = self.peer()
        for operation in ("CHAT_LIST", "CHAT_HISTORY"):
            self.assertEqual(anonymous.call(operation)["payload"]["code"], "UNAUTHENTICATED")
        for cursor in (0, "0", "-1", "x", "9223372036854775808", "1 OR 1=1"):
            self.assertEqual(a.call("CHAT_HISTORY", {"peer_user_id": b.user["user_id"], "before": cursor})["payload"]["code"], "INVALID_REQUEST")
        self.assertEqual(a.call("CHAT_HISTORY", {"peer_user_id": "missing"})["payload"]["code"], "NOT_FOUND")

    def test_write_wait_does_not_block_ping_and_message_precedes_end(self):
        a, b = self.peer("alice"), self.peer("bob")
        conversation = self.start_chat(a, b)
        with sqlite3.connect(self.db) as database:
            database.execute("BEGIN IMMEDIATE")
            pending = a.begin("PRIVATE_MESSAGE", {"conversation_id": conversation, "text": "Đang chờ database"})
            ended = a.begin("CHAT_END", {"conversation_id": conversation})
            self.assertTrue(self.result(a.call("PING"))["pong"])
            self.assertTrue(b.quiet("PRIVATE_MESSAGE"))
            database.commit()
        self.result(a.response(pending))
        self.result(a.response(ended))
        message = b.take(lambda event: event["type"] in ("PRIVATE_MESSAGE", "CHAT_ENDED"))
        self.assertEqual(message["type"], "PRIVATE_MESSAGE")
        self.assertEqual(b.event("CHAT_ENDED")["reason"], "user_ended")
        self.assertEqual(len(self.history(a, b)["messages"]), 1)

    def test_failed_commit_is_not_acknowledged_or_broadcast_and_can_be_retried(self):
        a, b = self.peer("alice"), self.peer("bob")
        conversation = self.start_chat(a, b)
        with sqlite3.connect(self.db) as database:
            database.execute("BEGIN IMMEDIATE")
            response = a.call("PRIVATE_MESSAGE", {"conversation_id": conversation, "text": "Không được báo đã gửi"})
            self.assertEqual(response["payload"]["code"], "INTERNAL_ERROR")
            database.rollback()
        self.assertTrue(b.quiet("PRIVATE_MESSAGE"))
        self.assertEqual(self.history(a, b)["messages"], [])
        self.send(a, b, conversation, "Gửi lại thành công")
        self.assertEqual(len(self.history(a, b)["messages"]), 1)

    def test_pending_writes_are_bounded_and_rejected_requests_are_not_stored(self):
        a, b = self.peer("alice"), self.peer("bob")
        conversation = self.start_chat(a, b)
        with sqlite3.connect(self.db) as database:
            database.execute("BEGIN IMMEDIATE")
            pending = [a.begin("PRIVATE_MESSAGE", {"conversation_id": conversation, "text": f"Tin chờ {index}"}) for index in range(35)]
            self.result(a.call("PING")) # The server has now processed the preceding requests.
            database.commit()
        responses = [a.response(identifier) for identifier in pending]
        self.assertEqual(sum(response["type"] == "RESPONSE" for response in responses), 32)
        rejected = [response for response in responses if response["type"] == "ERROR"]
        self.assertEqual([response["payload"]["code"] for response in rejected], ["LIMIT_EXCEEDED"] * 3)
        with sqlite3.connect(self.db) as database:
            self.assertEqual(database.execute("SELECT count(*) FROM private_messages").fetchone()[0], 32)
        for _ in range(32):
            b.event("PRIVATE_MESSAGE")
        self.assertTrue(b.quiet("PRIVATE_MESSAGE"))

    def test_logout_waits_for_accepted_write_and_stale_events_do_not_reach_new_login(self):
        a, b = self.peer("alice"), self.peer("bob")
        conversation = self.start_chat(a, b)
        with sqlite3.connect(self.db) as database:
            database.execute("BEGIN IMMEDIATE")
            pending = a.begin("PRIVATE_MESSAGE", {"conversation_id": conversation, "text": "Tin ngay trước logout"})
            logout = a.begin("LOGOUT")
            self.result(b.call("PING"))
            database.commit()
        self.result(a.response(pending))
        self.result(a.response(logout))
        self.assertEqual(b.take(lambda event: event["type"] in ("PRIVATE_MESSAGE", "CHAT_ENDED"))["type"], "PRIVATE_MESSAGE")
        self.assertEqual(b.event("CHAT_ENDED")["reason"], "logout")
        b.event("USER_OFFLINE")
        again = self.peer("alice")
        self.assertTrue(again.quiet("PRIVATE_MESSAGE"))
        self.assertEqual(self.history(again, b)["messages"][0]["text"], "Tin ngay trước logout")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--server", required=True)
    parser.add_argument("--seed", required=True)
    args, remaining = parser.parse_known_args()
    SERVER, SEED = str(Path(args.server).resolve()), str(Path(args.seed).resolve())
    unittest.main(argv=[__file__, *remaining], verbosity=2)
