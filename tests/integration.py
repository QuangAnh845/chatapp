#!/usr/bin/env python3
"""Real TCP tests; standard library only. Starts and cleans up its own processes."""

import argparse
import concurrent.futures
import json
import os
import queue
import select
import socket
import struct
import subprocess
import threading
import time
import tempfile
import unittest


def frame(message):
    data = json.dumps(message, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    return struct.pack("!I", len(data)) + data


def request(kind="PING", request_id="r1", payload=None):
    return {"version": 1, "type": kind, "request_id": request_id,
            "payload": {} if payload is None else payload}


def exact(sock, size):
    result = b""
    while len(result) < size:
        chunk = sock.recv(size - len(result))
        if not chunk:
            raise EOFError("peer closed before full frame")
        result += chunk
    return result


def receive(sock):
    length, = struct.unpack("!I", exact(sock, 4))
    if not 1 <= length <= 65536:
        raise AssertionError(f"invalid response frame length {length}")
    return json.loads(exact(sock, length))


class TransportTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server_log = []
        cls.temporary = tempfile.TemporaryDirectory(prefix="chatapp-transport-")
        cls.server = subprocess.Popen(
            [SERVER, "127.0.0.1", "0", os.path.join(cls.temporary.name, "accounts.sqlite3")], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            text=True, encoding="utf-8")
        cls.log_reader = threading.Thread(
            target=lambda: cls.server_log.extend(cls.server.stderr), daemon=True)
        cls.log_reader.start()
        try:
            readable, _, _ = select.select([cls.server.stdout], [], [], 5)
            if not readable:
                raise RuntimeError("server startup timed out")
            line = cls.server.stdout.readline().strip()
            if not line.startswith("LISTENING "):
                raise RuntimeError(f"server did not start: {line}")
            cls.port = int(line.split()[2])
        except BaseException:
            cls.server.kill()
            cls.server.wait(timeout=5)
            raise

    @classmethod
    def tearDownClass(cls):
        cls.server.terminate()
        try:
            code = cls.server.wait(timeout=5)
        except subprocess.TimeoutExpired:
            cls.server.kill()
            cls.server.wait(timeout=5)
            raise AssertionError("server did not stop cleanly")
        finally:
            cls.log_reader.join(timeout=2)
            cls.server.stdout.close()
            cls.server.stderr.close()
            cls.temporary.cleanup()
        if code != 0:
            raise AssertionError(f"server exit {code}: {''.join(cls.server_log)}")

    def connect(self):
        sock = socket.create_connection(("127.0.0.1", self.port), timeout=5)
        self.addCleanup(sock.close)
        hello = receive(sock)
        self.assertEqual(hello["type"], "HELLO")
        self.assertTrue({"PING", "ECHO", "LOGIN", "LOGOUT"}.issubset(hello["payload"]["implemented_operations"]))
        return sock

    def test_fragmented_and_coalesced_requests(self):
        sock = self.connect()
        payload = {"text": "Xin chào 👋\nĐây là frame bị tách."}
        data = frame(request("ECHO", "fragmented", payload))
        for byte in data:
            sock.sendall(bytes([byte]))
        self.assertEqual(receive(sock)["payload"]["result"], payload)
        sock.sendall(b"".join(frame(request(request_id=f"batch-{i}")) for i in range(100)))
        for i in range(100):
            response = receive(sock)
            self.assertEqual(response["request_id"], f"batch-{i}")
            self.assertEqual(response["payload"]["result"], {"pong": True})

    def test_errors_do_not_poison_valid_frames(self):
        sock = self.connect()
        invalid_utf8 = b'{"text":"\xff"}'
        invalid_json = b"{oops"
        sock.sendall(struct.pack("!I", len(invalid_utf8)) + invalid_utf8 +
                     struct.pack("!I", len(invalid_json)) + invalid_json +
                     frame(request(payload=[])) + frame(request("PONG", "future")) +
                     frame(request("DOES_NOT_EXIST", "unknown")) + frame(request()))
        for code in ("INVALID_JSON", "INVALID_JSON", "INVALID_REQUEST", "NOT_IMPLEMENTED", "UNKNOWN_TYPE"):
            self.assertEqual(receive(sock)["payload"]["code"], code)
        self.assertEqual(receive(sock)["type"], "RESPONSE")

    def test_invalid_frame_lengths_disconnect(self):
        for length in (0, 65537, 0xFFFFFFFF):
            sock = self.connect()
            sock.sendall(struct.pack("!I", length))
            self.assertEqual(sock.recv(1), b"")
            sock.close()
        survivor = self.connect()
        survivor.sendall(frame(request()))
        self.assertEqual(receive(survivor)["type"], "RESPONSE")

    def test_deep_json_and_numeric_overflow(self):
        sock = self.connect()
        for data in (b"[" * 1000 + b"0" + b"]" * 1000, b'{"value":1e9999}'):
            sock.sendall(struct.pack("!I", len(data)) + data)
            self.assertEqual(receive(sock)["payload"]["code"], "INVALID_JSON")
        sock.sendall(frame(request()))
        self.assertEqual(receive(sock)["type"], "RESPONSE")

    def test_truncated_frame_disconnect_does_not_crash_server(self):
        sock = self.connect()
        sock.sendall(struct.pack("!I", 100) + b"partial")
        sock.shutdown(socket.SHUT_WR)
        self.assertEqual(sock.recv(1), b"")
        survivor = self.connect()
        survivor.sendall(frame(request()))
        self.assertEqual(receive(survivor)["type"], "RESPONSE")

    def test_half_close_flushes_responses(self):
        sock = self.connect()
        sock.sendall(frame(request()))
        sock.shutdown(socket.SHUT_WR)
        self.assertEqual(receive(sock)["payload"]["result"], {"pong": True})
        self.assertEqual(sock.recv(1), b"")

    def test_large_unicode_echo(self):
        sock = self.connect()
        payload = {"text": "Tiếng Việt 👋 " * 2000}
        sock.sendall(frame(request("ECHO", payload=payload)))
        self.assertEqual(receive(sock)["payload"]["result"], payload)

    def test_echo_nesting_boundary_never_emits_an_invalid_response(self):
        sock = self.connect()
        for depth in range(28, 35):
            payload = {"value": 0}
            for _ in range(depth):
                payload = {"nested": payload}
            sock.sendall(frame(request("ECHO", payload=payload)))
            response = receive(sock)
            if response["type"] == "RESPONSE":
                # Match the protocol's parser depth: root container starts at 0;
                # scalar values and object keys one level below count as well.
                def maximum_depth(value, current=0):
                    if isinstance(value, dict):
                        return max([current] + [maximum_depth(v, current + 1) for v in value.values()])
                    if isinstance(value, list):
                        return max([current] + [maximum_depth(v, current + 1) for v in value])
                    return current

                self.assertLessEqual(maximum_depth(response), 32)
                self.assertEqual(response["payload"]["result"], payload)
            else:
                self.assertIn(response["payload"]["code"], ("INVALID_JSON", "INVALID_REQUEST"))
        sock.sendall(frame(request()))
        self.assertEqual(receive(sock)["type"], "RESPONSE")

    def test_response_size_limit(self):
        sock = self.connect()
        message = request("ECHO", payload={"text": ""})
        base_length = len(frame(message)) - 4
        message["payload"]["text"] = "x" * (65536 - base_length)
        self.assertEqual(len(frame(message)), 65540)
        sock.sendall(frame(message))
        self.assertEqual(receive(sock)["payload"]["code"], "RESPONSE_TOO_LARGE")
        sock.sendall(frame(request()))
        self.assertEqual(receive(sock)["type"], "RESPONSE")

    def test_twenty_clients(self):
        clients = [self.connect() for _ in range(20)]

        def exchange(item):
            index, sock = item
            for i in range(25):
                identifier = f"client-{index}-{i}"
                sock.sendall(frame(request("ECHO", identifier, {"text": identifier})))
                response = receive(sock)
                if response["request_id"] != identifier:
                    raise AssertionError("response routed to the wrong client")
                if response["payload"]["result"] != {"text": identifier}:
                    raise AssertionError("echo payload mismatch")

        with concurrent.futures.ThreadPoolExecutor(max_workers=20) as pool:
            list(pool.map(exchange, enumerate(clients)))

    def test_slow_reader_does_not_block_another_client(self):
        slow = self.connect()
        slow.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1024)
        slow.settimeout(0.1)
        large = frame(request("ECHO", payload={"text": "x" * 60000}))
        for _ in range(100):
            try:
                slow.sendall(large)
            except (OSError, TimeoutError):
                break
        healthy = self.connect()
        healthy.sendall(frame(request()))
        self.assertEqual(receive(healthy)["payload"]["result"], {"pong": True})

    def test_cli_receives_echo_and_exits(self):
        process = subprocess.Popen(
            [CLIENT, "127.0.0.1", str(self.port)], stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8")
        lines = queue.Queue()

        def read_lines():
            for line in process.stdout:
                lines.put(line)

        reader = threading.Thread(target=read_lines, daemon=True)
        reader.start()
        try:
            process.stdin.write("/echo Xin chào từ CLI 👋\n")
            process.stdin.flush()
            deadline = time.monotonic() + 5
            found = False
            while time.monotonic() < deadline:
                try:
                    line = lines.get(timeout=max(0.01, deadline - time.monotonic()))
                except queue.Empty:
                    break
                if line.startswith("[server] "):
                    message = json.loads(line[len("[server] "):])
                    if message["type"] == "RESPONSE":
                        self.assertEqual(message["payload"]["result"], {"text": "Xin chào từ CLI 👋"})
                        found = True
                        break
            self.assertTrue(found, "CLI did not receive echo")
            process.stdin.write("/quit\n")
            process.stdin.flush()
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
    args, remaining = parser.parse_known_args()
    SERVER = os.path.abspath(args.server)
    CLIENT = os.path.abspath(args.client)
    unittest.main(argv=[__file__] + remaining, verbosity=2)
