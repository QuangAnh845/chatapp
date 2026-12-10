"""Real TCP server harness shared by friendship and history integration tests."""
import select
import sqlite3
import subprocess
import tempfile
import unittest
from pathlib import Path
from peer import Peer

class ChatServerTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="chatapp-history-")
        self.db = str(Path(self.temporary.name) / "chatapp.sqlite3")
        subprocess.run([self.SEED, self.db], check=True, capture_output=True, timeout=20)
        self.peers = []
        self.start_server()

    def start_server(self):
        self.server = subprocess.Popen([self.SERVER, "127.0.0.1", "0", self.db], stdout=subprocess.PIPE,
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
        friends = self.result(a.call("FRIEND_LIST"))["users"]
        if b.user not in friends:
            invitation = self.result(a.call("FRIEND_REQUEST", {"target_user_id": b.user["user_id"]}))["friend_request_id"]
            b.event("FRIEND_REQUESTED")
            self.result(b.call("FRIEND_RESPOND", {"friend_request_id": invitation, "accept": True}))
            a.event("FRIEND_ACCEPTED")
            b.event("FRIEND_ACCEPTED")
        return b.user["user_id"]

    def result(self, response):
        self.assertEqual(response["type"], "RESPONSE", response)
        return response["payload"]["result"]

    def send(self, a, b, conversation, text):
        result = self.result(a.call("PRIVATE_MESSAGE", {"peer_user_id": b.user["user_id"], "text": text}))
        for peer in (a, b):
            self.assertEqual(peer.event("PRIVATE_MESSAGE")["message_id"], result["message_id"])
        return result["message_id"]

    def history(self, actor, peer, **extra):
        return self.result(actor.call("CHAT_HISTORY", {"peer_user_id": peer.user["user_id"], **extra}))
