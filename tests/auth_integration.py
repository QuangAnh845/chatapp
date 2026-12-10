#!/usr/bin/env python3
"""Authentication over real TCP and the real client terminal."""

import argparse
import json
import os
from pathlib import Path
import pty
import select
import signal
import socket
import struct
import subprocess
import tempfile
import termios
import threading
import time
import unittest

from integration import frame, receive, request


class AuthTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="chatapp-auth-")
        cls.database = Path(cls.temporary.name) / "accounts.sqlite3"
        subprocess.run([SEED, str(cls.database)], check=True, capture_output=True, timeout=20)
        cls.log = []
        cls.server = subprocess.Popen([SERVER, "127.0.0.1", "0", str(cls.database)],
                                      stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                      text=True, encoding="utf-8")
        cls.reader = threading.Thread(target=lambda: cls.log.extend(cls.server.stderr), daemon=True)
        cls.reader.start()
        if not select.select([cls.server.stdout], [], [], 5)[0]:
            cls.server.kill()
            cls.server.wait()
            raise RuntimeError("server startup timeout")
        line = cls.server.stdout.readline().strip()
        if not line.startswith("LISTENING "):
            cls.server.wait(timeout=5)
            raise RuntimeError("server startup failed: " + "".join(cls.log))
        cls.port = int(line.split()[2])

    @classmethod
    def tearDownClass(cls):
        cls.server.terminate()
        try:
            code = cls.server.wait(timeout=10)
        except subprocess.TimeoutExpired:
            cls.server.kill()
            cls.server.wait()
            raise AssertionError("server shutdown timeout")
        finally:
            cls.reader.join(timeout=2)
            cls.server.stdout.close()
            cls.server.stderr.close()
            cls.temporary.cleanup()
        if code:
            raise AssertionError("server failed: " + "".join(cls.log))
        if "Chatapp123!" in "".join(cls.log) or "$argon2id$" in "".join(cls.log):
            raise AssertionError("server logged credentials")

    def connect(self):
        sock = socket.create_connection(("127.0.0.1", self.port), timeout=5)
        self.addCleanup(sock.close)
        self.assertEqual(receive(sock)["type"], "HELLO")
        return sock

    def response(self, sock, identifier):
        while True:
            message = receive(sock)
            if message.get("request_id") == identifier:
                return message

    def login(self, sock, username="alice", password="Chatapp123!", identifier="login"):
        sock.sendall(frame(request("LOGIN", identifier, {"username": username, "password": password})))
        return self.response(sock, identifier)

    def logout(self, sock):
        sock.sendall(frame(request("LOGOUT", "logout")))
        self.assertEqual(self.response(sock, "logout")["type"], "RESPONSE")
        self.assertEqual(sock.recv(1), b"")

    def test_correct_wrong_and_unknown_credentials(self):
        sock = self.connect()
        for username, password in (("alice", "WrongPassword123!"), ("unknown_user", "Chatapp123!")):
            self.assertEqual(self.login(sock, username, password)["payload"]["code"], "INVALID_CREDENTIALS")
        message = self.login(sock)
        self.assertEqual(message["payload"]["result"]["user"]["username"], "alice")
        self.assertNotIn("password", json.dumps(message))
        self.assertEqual(self.login(sock)["payload"]["code"], "ALREADY_AUTHENTICATED")
        self.logout(sock)

    def test_invalid_fields_and_unauthenticated_logout(self):
        sock = self.connect()
        for payload in ({}, {"username": [], "password": "Chatapp123!"},
                        {"username": "bad-name", "password": "Chatapp123!"},
                        {"username": "alice", "password": "short"}):
            sock.sendall(frame(request("LOGIN", "invalid", payload)))
            self.assertEqual(self.response(sock, "invalid")["payload"]["code"], "INVALID_REQUEST")
        sock.sendall(frame(request("LOGOUT", "logout")))
        self.assertEqual(self.response(sock, "logout")["payload"]["code"], "UNAUTHENTICATED")

    def test_duplicate_login_race_and_relogin_after_logout(self):
        first, second = self.connect(), self.connect()
        message = frame(request("LOGIN", "race", {"username": "bob", "password": "Chatapp123!"}))
        first.sendall(message)
        second.sendall(message)
        responses = [self.response(sock, "race") for sock in (first, second)]
        self.assertEqual(sum(message["type"] == "RESPONSE" for message in responses), 1)
        winner = first if responses[0]["type"] == "RESPONSE" else second
        loser = second if winner is first else first
        rejected = responses[1] if winner is first else responses[0]
        self.assertEqual(rejected["payload"]["code"], "ALREADY_ONLINE")
        self.logout(winner)
        self.assertEqual(self.login(loser, "bob")["type"], "RESPONSE")
        self.logout(loser)

    def test_auth_in_progress_and_transport_remains_responsive(self):
        sock = self.connect()
        first = request("LOGIN", "first", {"username": "charlie", "password": "Chatapp123!"})
        sock.sendall(frame(first) + frame({**first, "request_id": "second"}) + frame(request("PING", "ping")))
        responses = {}
        while len(responses) < 3:
            message = receive(sock)
            if "request_id" in message:
                responses[message["request_id"]] = message
        self.assertEqual(responses["second"]["payload"]["code"], "AUTH_IN_PROGRESS")
        self.assertEqual(responses["ping"]["payload"]["result"], {"pong": True})
        self.assertEqual(responses["first"]["type"], "RESPONSE")
        self.logout(sock)

    def test_disconnected_auth_result_does_not_claim_a_new_connection(self):
        stale = self.connect()
        stale.sendall(frame(request("LOGIN", "old", {"username": "david", "password": "Chatapp123!"})))
        stale.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        stale.close()
        fresh = self.connect()
        response = self.login(fresh, "david")
        # A queued result may precede processing the reset; allow the cleanup turn.
        if response["type"] == "ERROR" and response["payload"]["code"] == "ALREADY_ONLINE":
            time.sleep(0.1)
            response = self.login(fresh, "david", identifier="retry")
        self.assertEqual(response["type"], "RESPONSE")
        self.logout(fresh)

    def event(self, sock, kind):
        while True:
            message = receive(sock)
            if message.get("type") == kind:
                return message

    def test_online_snapshots_and_login_logout_events(self):
        alice, bob, charlie, anonymous = (self.connect() for _ in range(4))
        first = self.login(alice)
        self.assertEqual(first["payload"]["result"]["online_users"], [])
        self.assertEqual(first["payload"]["result"]["groups"], [])
        second = self.login(bob, "bob")
        alice_user = first["payload"]["result"]["user"]
        bob_user = second["payload"]["result"]["user"]
        self.assertEqual(second["payload"]["result"]["online_users"], [alice_user])
        self.assertEqual(self.event(alice, "USER_ONLINE")["payload"]["user"], bob_user)
        third = self.login(charlie, "charlie")
        charlie_user = third["payload"]["result"]["user"]
        for sock in (alice, bob):
            self.assertEqual(self.event(sock, "USER_ONLINE")["payload"]["user"], charlie_user)
        self.assertFalse(select.select([anonymous], [], [], 0.1)[0], "anonymous connection received presence")
        anonymous.sendall(frame(request("ONLINE_LIST", "anonymous")))
        self.assertEqual(self.response(anonymous, "anonymous")["payload"]["code"], "UNAUTHENTICATED")
        alice.sendall(frame(request("ONLINE_LIST", "online")))
        self.assertEqual(self.response(alice, "online")["payload"]["result"]["users"], [bob_user, charlie_user])
        self.logout(bob)
        for sock in (alice, charlie):
            offline = self.event(sock, "USER_OFFLINE")
            self.assertEqual(offline["payload"], {"user_id": bob_user["user_id"], "reason": "logout"})
        charlie.close()
        offline = self.event(alice, "USER_OFFLINE")
        self.assertEqual(offline["payload"], {"user_id": charlie_user["user_id"], "reason": "connection_closed"})
        alice.sendall(frame(request("ONLINE_LIST", "empty")))
        self.assertEqual(self.response(alice, "empty")["payload"]["result"]["users"], [])
        self.logout(alice)

    def test_reset_removes_online_user_and_releases_account(self):
        observer, peer = self.connect(), self.connect()
        self.login(observer, "grace")
        peer_login = self.login(peer, "heidi")
        self.event(observer, "USER_ONLINE")
        peer.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        peer.close()
        offline = self.event(observer, "USER_OFFLINE")
        self.assertEqual(offline["payload"]["user_id"], peer_login["payload"]["result"]["user"]["user_id"])
        self.assertEqual(offline["payload"]["reason"], "socket_error")
        replacement = self.connect()
        self.assertEqual(self.login(replacement, "heidi")["type"], "RESPONSE")
        self.logout(replacement)
        self.logout(observer)

    def test_logout_ignores_pipelined_commands_after_it(self):
        sock = self.connect()
        self.login(sock, "ivan")
        sock.sendall(frame(request("LOGOUT", "bye")) +
                     frame(request("LOGIN", "after", {"username": "judy", "password": "Chatapp123!"})))
        self.assertEqual(self.response(sock, "bye")["type"], "RESPONSE")
        self.assertEqual(sock.recv(1), b"")
        fresh = self.connect()
        self.assertEqual(self.login(fresh, "judy")["type"], "RESPONSE")
        self.logout(fresh)

    def start_terminal(self, port=None):
        master, slave = pty.openpty()
        process = subprocess.Popen([CLIENT, "127.0.0.1", str(port or self.port)], stdin=slave,
                                   stdout=slave, stderr=slave, start_new_session=True)

        def cleanup():
            if process.poll() is None:
                process.kill()
                process.wait(timeout=5)
            os.close(master)
            os.close(slave)

        self.addCleanup(cleanup)
        return process, master, slave

    def terminal_until(self, master, needle):
        output = b""
        deadline = time.monotonic() + 5
        while needle not in output and time.monotonic() < deadline:
            if select.select([master], [], [], 0.1)[0]:
                output += os.read(master, 65536)
        self.assertIn(needle, output)
        return output

    def test_cli_hides_password_and_logs_out_cleanly(self):
        process, master, slave = self.start_terminal()
        self.terminal_until(master, b"Commands:")
        os.write(master, b"/login eve\n")
        self.terminal_until(master, b"Password (input hidden):")
        self.assertFalse(termios.tcgetattr(slave)[3] & termios.ECHO)
        os.write(master, b"Chatapp123!\n")
        output = self.terminal_until(master, b'"operation":"LOGIN"')
        self.assertNotIn(b"Chatapp123!", output)
        self.assertTrue(termios.tcgetattr(slave)[3] & termios.ECHO)
        os.write(master, b"/logout\n")
        self.assertEqual(process.wait(timeout=5), 0)

    def test_cli_restores_echo_when_interrupted_at_password_prompt(self):
        process, master, slave = self.start_terminal()
        self.terminal_until(master, b"Commands:")
        os.write(master, b"/login frank\n")
        self.terminal_until(master, b"Password (input hidden):")
        process.send_signal(signal.SIGINT)
        self.assertEqual(process.wait(timeout=5), 0)
        self.assertTrue(termios.tcgetattr(slave)[3] & termios.ECHO)

    def test_cli_restores_echo_when_server_disconnects_at_password_prompt(self):
        with socket.socket() as listener:
            listener.bind(("127.0.0.1", 0))
            listener.listen(1)
            listener.settimeout(5)
            process, master, slave = self.start_terminal(listener.getsockname()[1])
            peer, _ = listener.accept()
            with peer:
                self.terminal_until(master, b"Commands:")
                os.write(master, b"/login alice\n")
                self.terminal_until(master, b"Password (input hidden):")
                peer.shutdown(socket.SHUT_RDWR)
            self.assertEqual(process.wait(timeout=5), 1)
            self.assertTrue(termios.tcgetattr(slave)[3] & termios.ECHO)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--server", required=True)
    parser.add_argument("--client", required=True)
    parser.add_argument("--seed", required=True)
    args, remaining = parser.parse_known_args()
    SERVER, CLIENT, SEED = map(os.path.abspath, (args.server, args.client, args.seed))
    unittest.main(argv=[__file__] + remaining, verbosity=2)
