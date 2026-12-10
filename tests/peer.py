#!/usr/bin/env python3
"""Shared framed TCP peer for integration tests."""
import select
import socket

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
