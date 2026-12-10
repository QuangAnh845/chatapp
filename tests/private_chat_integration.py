#!/usr/bin/env python3
"""Private chat over real TCP, including the terminal client's command flow."""
import argparse
import json
import os
from pathlib import Path
import queue
import select
import socket
import struct
import subprocess
import tempfile
import threading
import time
import unittest

from integration import frame, receive, request


class Peer:
    def __init__(self, port):
        self.socket = socket.create_connection(("127.0.0.1", port), timeout=5)
        self.buffer = []
        self.sequence = 0
        self.user = None
        self.closed = False
        assert receive(self.socket)["type"] == "HELLO"

    def take(self, predicate):
        for index, message in enumerate(self.buffer):
            if predicate(message):
                return self.buffer.pop(index)
        while True:
            message = receive(self.socket)
            if predicate(message):
                return message
            self.buffer.append(message)

    def begin(self, kind, payload=None):
        self.sequence += 1
        identifier = f"p-{self.sequence}"
        self.socket.sendall(frame(request(kind, identifier, payload)))
        return identifier

    def response(self, identifier):
        return self.take(lambda message: message.get("request_id") == identifier)

    def call(self, kind, payload=None):
        return self.response(self.begin(kind, payload))

    def event(self, kind):
        return self.take(lambda message: message["type"] == kind)["payload"]

    def login(self, username):
        result = self.call("LOGIN", {"username": username, "password": "Chatapp123!"})
        assert result["type"] == "RESPONSE", result
        self.user = result["payload"]["result"]["user"]
        return self

    def close(self):
        if not self.closed:
            self.socket.close()
            self.closed = True

    def quiet(self, kind):
        if any(message["type"] == kind for message in self.buffer):
            return False
        while select.select([self.socket], [], [], 0.08)[0]:
            message = receive(self.socket)
            self.buffer.append(message)
            if message["type"] == kind:
                return False
        return True


class PrivateChatTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="chatapp-private-")
        db = str(Path(cls.temporary.name) / "accounts.sqlite3")
        subprocess.run([SEED, db], check=True, capture_output=True, timeout=20)
        cls.log = []
        cls.server = subprocess.Popen([SERVER, "127.0.0.1", "0", db], stdout=subprocess.PIPE,
                                      stderr=subprocess.PIPE, text=True, encoding="utf-8")
        cls.reader = threading.Thread(target=lambda: cls.log.extend(cls.server.stderr), daemon=True)
        cls.reader.start()
        if not select.select([cls.server.stdout], [], [], 5)[0]:
            cls.server.kill()
            cls.server.wait()
            raise RuntimeError("server startup timed out")
        line = cls.server.stdout.readline()
        if not line.startswith("LISTENING "):
            raise RuntimeError("server failed to listen")
        cls.port = int(line.split()[2])

    @classmethod
    def tearDownClass(cls):
        cls.server.terminate()
        try:
            code = cls.server.wait(timeout=10)
        except subprocess.TimeoutExpired:
            cls.server.kill()
            cls.server.wait()
            raise AssertionError("server did not stop")
        finally:
            cls.reader.join(timeout=2)
            cls.server.stdout.close()
            cls.server.stderr.close()
            cls.temporary.cleanup()
        if code:
            raise AssertionError("server failed: " + "".join(cls.log))

    def setUp(self):
        self.peers = []

    def tearDown(self):
        for peer in self.peers:
            if not peer.closed:
                try:
                    if peer.user:
                        peer.call("LOGOUT")
                except (OSError, EOFError):
                    pass
                peer.close()

    def peer(self, username=None):
        peer = Peer(self.port)
        self.peers.append(peer)
        return peer.login(username) if username else peer

    def invite(self, sender, target):
        response = sender.call("CHAT_REQUEST", {"target_user_id": target.user["user_id"]})
        self.assertEqual(response["type"], "RESPONSE", response)
        invite = target.event("CHAT_REQUESTED")
        self.assertEqual(invite["chat_request_id"], response["payload"]["result"]["chat_request_id"])
        return invite["chat_request_id"]

    def start(self, sender, target):
        invite = self.invite(sender, target)
        accepted = target.call("CHAT_ACCEPT", {"chat_request_id": invite})
        self.assertEqual(accepted["type"], "RESPONSE")
        identifier = accepted["payload"]["result"]["conversation_id"]
        for peer in (sender, target):
            self.assertEqual(peer.event("CHAT_STARTED")["conversation_id"], identifier)
        return identifier

    def error(self, response, code):
        self.assertEqual(response["type"], "ERROR", response)
        self.assertEqual(response["payload"]["code"], code)

    def test_messages_bidirectional_and_isolated_from_other_users(self):
        a, b, c = (self.peer(name) for name in ("alice", "bob", "charlie"))
        conversation = self.start(a, b)
        ids = []
        for sender, text in ((a, "Chào Bob 👋\nTiếng Việt"), (b, "Chào Alice!")):
            response = sender.call("PRIVATE_MESSAGE", {"conversation_id": conversation,
                "text": text, "sender_id": c.user["user_id"]})
            self.assertEqual(response["type"], "RESPONSE")
            for peer in (a, b):
                event = peer.event("PRIVATE_MESSAGE")
                self.assertEqual(event["text"], text)
                self.assertEqual(event["sender"], sender.user)
                self.assertEqual(event["message_id"], response["payload"]["result"]["message_id"])
            ids.append(response["payload"]["result"]["message_id"])
        self.assertEqual(len(set(ids)), 2)
        self.assertTrue(c.quiet("PRIVATE_MESSAGE"))
        self.assertTrue(c.quiet("CHAT_STARTED"))

    def test_reject_cancel_and_permissions_release_pending_slots(self):
        a, b, c = (self.peer(name) for name in ("alice", "bob", "charlie"))
        invite = self.invite(a, b)
        self.error(c.call("CHAT_ACCEPT", {"chat_request_id": invite}), "FORBIDDEN")
        self.error(a.call("CHAT_REJECT", {"chat_request_id": invite}), "FORBIDDEN")
        self.error(b.call("CHAT_END", {"chat_request_id": invite}), "FORBIDDEN")
        self.assertEqual(b.call("CHAT_REJECT", {"chat_request_id": invite})["type"], "RESPONSE")
        for peer in (a, b):
            self.assertEqual(peer.event("CHAT_REQUEST_CLOSED")["reason"], "rejected")
        invite = self.invite(a, c)
        self.assertEqual(a.call("CHAT_END", {"chat_request_id": invite})["type"], "RESPONSE")
        for peer in (a, c):
            self.assertEqual(peer.event("CHAT_REQUEST_CLOSED")["reason"], "cancelled")
        self.error(a.call("CHAT_END", {"chat_request_id": invite}), "NOT_FOUND")
        self.assertTrue(c.quiet("CHAT_REQUEST_CLOSED"))

    def test_busy_self_offline_and_crossing_invitation_race(self):
        a, b, c = (self.peer(name) for name in ("alice", "bob", "charlie"))
        self.error(a.call("CHAT_REQUEST", {"target_user_id": a.user["user_id"]}), "SELF_TARGET")
        self.error(a.call("CHAT_REQUEST", {"target_user_id": "offline-id"}), "USER_OFFLINE")
        first = a.begin("CHAT_REQUEST", {"target_user_id": b.user["user_id"]})
        second = b.begin("CHAT_REQUEST", {"target_user_id": a.user["user_id"]})
        responses = [a.response(first), b.response(second)]
        self.assertEqual(sum(item["type"] == "RESPONSE" for item in responses), 1)
        rejected = next(item for item in responses if item["type"] == "ERROR")
        self.error(rejected, "BUSY")
        self.error(c.call("CHAT_REQUEST", {"target_user_id": a.user["user_id"]}), "BUSY")

    def test_end_then_switch_and_reject_messages_for_old_conversation(self):
        a, b, c = (self.peer(name) for name in ("alice", "bob", "charlie"))
        old = self.start(a, b)
        self.assertEqual(a.call("CHAT_END", {"conversation_id": old})["type"], "RESPONSE")
        for peer in (a, b):
            self.assertEqual(peer.event("CHAT_ENDED")["reason"], "user_ended")
        self.error(b.call("PRIVATE_MESSAGE", {"conversation_id": old, "text": "late"}), "NOT_FOUND")
        new = self.start(a, c)
        self.assertNotEqual(new, old)
        self.assertTrue(b.quiet("CHAT_ENDED"))
        users = b.call("ONLINE_LIST")["payload"]["result"]["users"]
        self.assertEqual({user["username"] for user in users}, {"alice", "charlie"})

    def test_validation_and_unauthorized_conversation_access(self):
        a, b, c = (self.peer(name) for name in ("alice", "bob", "charlie"))
        conversation = self.start(a, b)
        self.error(c.call("PRIVATE_MESSAGE", {"conversation_id": conversation, "text": "attack"}), "FORBIDDEN")
        self.error(c.call("CHAT_END", {"conversation_id": conversation}), "FORBIDDEN")
        self.error(a.call("CHAT_END", {"conversation_id": conversation, "chat_request_id": "cr1"}), "INVALID_REQUEST")
        for text in ("", " \t\n", "é" * 2049):
            self.error(a.call("PRIVATE_MESSAGE", {"conversation_id": conversation, "text": text}), "INVALID_REQUEST")
        self.assertEqual(a.call("PRIVATE_MESSAGE", {"conversation_id": conversation, "text": "é" * 2048})["type"], "RESPONSE")
        self.assertEqual(len(b.event("PRIVATE_MESSAGE")["text"].encode()), 4096)
        anonymous = self.peer()
        for kind in ("CHAT_REQUEST", "CHAT_ACCEPT", "CHAT_REJECT", "CHAT_END", "PRIVATE_MESSAGE"):
            self.error(anonymous.call(kind), "UNAUTHENTICATED")

    def test_reset_and_logout_notify_peer_and_release_chat(self):
        a, b, c = (self.peer(name) for name in ("alice", "bob", "charlie"))
        conversation = self.start(a, b)
        b.socket.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        b.close()
        ended = a.event("CHAT_ENDED")
        self.assertEqual(ended["conversation_id"], conversation)
        self.assertEqual(ended["reason"], "socket_error")
        second = self.start(a, c)
        c.call("LOGOUT")
        c.close()
        ended = a.event("CHAT_ENDED")
        self.assertEqual(ended["conversation_id"], second)
        self.assertEqual(ended["reason"], "logout")
        self.assertTrue(a.quiet("CHAT_ENDED"))

    def test_disconnect_closes_pending_invitation(self):
        a, b = self.peer("alice"), self.peer("bob")
        self.invite(a, b)
        b.close()
        self.assertEqual(a.event("CHAT_REQUEST_CLOSED")["reason"], "connection_closed")
        c = self.peer("charlie")
        self.invite(a, c)
        a.close()
        self.assertEqual(c.event("CHAT_REQUEST_CLOSED")["reason"], "connection_closed")

    def test_terminal_chat_message_switch_and_end(self):
        b, c = self.peer("bob"), self.peer("charlie")
        process = subprocess.Popen([CLIENT, "127.0.0.1", str(self.port)], stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8")
        messages = queue.Queue()
        def read():
            for line in process.stdout:
                if line.startswith("[server] "):
                    messages.put(json.loads(line[9:]))
        reader = threading.Thread(target=read, daemon=True)
        reader.start()
        def send(text):
            process.stdin.write(text + "\n")
            process.stdin.flush()
        def wait(kind):
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline:
                message = messages.get(timeout=max(.01, deadline - time.monotonic()))
                if message["type"] == kind:
                    return message
            self.fail("terminal did not receive " + kind)
        try:
            send("/login alice\nChatapp123!")
            self.assertEqual(wait("RESPONSE")["payload"]["operation"], "LOGIN")
            send("/chat bob")
            invite = b.event("CHAT_REQUESTED")
            b.call("CHAT_ACCEPT", {"chat_request_id": invite["chat_request_id"]})
            b.event("CHAT_STARTED")
            wait("CHAT_STARTED")
            send("/msg Chào Bob từ terminal 👋")
            self.assertEqual(b.event("PRIVATE_MESSAGE")["text"], "Chào Bob từ terminal 👋")
            send("/switch charlie")
            wait("CHAT_ENDED")
            b.event("CHAT_ENDED")
            invite = c.event("CHAT_REQUESTED")
            c.call("CHAT_ACCEPT", {"chat_request_id": invite["chat_request_id"]})
            c.event("CHAT_STARTED")
            wait("CHAT_STARTED")
            send("/end")
            wait("CHAT_ENDED")
            c.event("CHAT_ENDED")
            send("/logout")
            self.assertEqual(process.wait(timeout=5), 0)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait(timeout=5)
            reader.join(timeout=2)
            process.stdin.close()
            process.stdout.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--server", required=True)
    parser.add_argument("--client", required=True)
    parser.add_argument("--seed", required=True)
    args, remaining = parser.parse_known_args()
    SERVER, CLIENT, SEED = map(os.path.abspath, (args.server, args.client, args.seed))
    unittest.main(argv=[__file__] + remaining, verbosity=2)
