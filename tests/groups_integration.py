#!/usr/bin/env python3
"""Group membership, offline persistence, authorization and shared activity ordering."""
import argparse
import json
import queue
import sqlite3
import subprocess
import threading
import unittest
from pathlib import Path
from server_case import ChatServerTests


class GroupTests(ChatServerTests):
    def group(self, actor, name="Nhóm học mạng 👋"):
        return self.result(actor.call("GROUP_CREATE", {"name": name}))["group"]

    def invite(self, actor, target, group):
        return self.result(actor.call("GROUP_INVITE", {"group_id": group, "target_user_id": target.user["user_id"]}))["invite_id"]

    def join(self, actor, target, group):
        self.start_chat(actor, target)
        invite = self.invite(actor, target, group)
        return self.result(target.call("GROUP_INVITE_ACCEPT", {"invite_id": invite}))["group"]

    def denied(self, peer, operation, payload, code):
        response = peer.call(operation, payload)
        self.assertEqual(response["type"], "ERROR", response)
        self.assertEqual(response["payload"]["code"], code, response)

    def test_offline_invite_messages_history_and_restart(self):
        a, b = self.peer("alice"), self.peer("bob")
        self.start_chat(a, b)
        group = self.group(a)["group_id"]
        b.close(); self.result(a.call("PING"))
        invite = self.invite(a, b, group)
        self.stop_server(); self.start_server()
        a, b = self.peer("alice"), self.peer("bob")
        pending = self.result(b.call("GROUP_INVITES"))["invites"]
        self.assertEqual(pending[0]["invite_id"], invite)
        self.assertNotIn("last_message", pending[0]["group"])
        self.result(b.call("GROUP_INVITE_ACCEPT", {"invite_id": invite}))
        self.assertEqual(a.event("GROUP_MEMBER_JOINED")["group"]["member_count"], 2)
        b.close()
        sent = self.result(a.call("GROUP_MESSAGE", {"group_id": group, "text": "Tin nhắn khi Bob offline"}))
        event = a.event("GROUP_MESSAGE")
        self.assertEqual(event["message_id"], sent["message_id"])
        self.stop_server(); self.start_server()
        b = self.peer("bob")
        summary = self.result(b.call("GROUP_LIST"))["groups"][0]
        self.assertEqual(summary["last_message"]["text"], "Tin nhắn khi Bob offline")
        self.assertEqual(summary["read_through"], "0")
        page = self.result(b.call("GROUP_HISTORY", {"group_id": group}))
        self.assertEqual(page["messages"][0]["message_id"], sent["message_id"])
        self.assertIsNone(page["next_before"])

    def test_membership_authorization_and_invite_rejection(self):
        a, b, c = self.peer("alice"), self.peer("bob"), self.peer("charlie")
        group = self.group(a)["group_id"]
        for operation in ("GROUP_HISTORY", "GROUP_MEMBERS", "GROUP_MESSAGE", "GROUP_LEAVE", "GROUP_MARK_READ", "GROUP_INVITE"):
            self.denied(b, operation, {"group_id": group, "text": "no", "history_id": "1", "target_user_id": c.user["user_id"]}, "FORBIDDEN")
        self.denied(a, "GROUP_INVITE", {"group_id": group, "target_user_id": b.user["user_id"]}, "NOT_FRIENDS")
        self.start_chat(a, b)
        invitation = self.invite(a, b, group)
        self.denied(c, "GROUP_INVITE_ACCEPT", {"invite_id": invitation}, "FORBIDDEN")
        self.denied(a, "GROUP_INVITE", {"group_id": group, "target_user_id": b.user["user_id"]}, "ALREADY_INVITED")
        self.result(b.call("GROUP_INVITE_REJECT", {"invite_id": invitation}))
        self.assertEqual(a.event("GROUP_INVITE_CLOSED")["reason"], "rejected")
        self.assertEqual(self.result(b.call("GROUP_INVITES"))["invites"], [])
        self.denied(b, "GROUP_INVITE_ACCEPT", {"invite_id": invitation}, "NOT_FOUND")
        self.join(a, b, group)
        self.denied(a, "GROUP_INVITE", {"group_id": group, "target_user_id": b.user["user_id"]}, "ALREADY_MEMBER")

    def test_leave_transfers_owner_cancels_invites_and_revokes_access(self):
        a, b, c = self.peer("alice"), self.peer("bob"), self.peer("charlie")
        group = self.group(a)["group_id"]
        self.join(a, b, group); self.start_chat(a, c)
        invitation = self.invite(a, c, group)
        self.result(a.call("GROUP_LEAVE", {"group_id": group}))
        left = b.event("GROUP_MEMBER_LEFT")
        self.assertEqual(left["group"]["owner_id"], b.user["user_id"])
        self.assertEqual(c.event("GROUP_INVITE_CLOSED")["reason"], "inviter_left")
        self.denied(c, "GROUP_INVITE_ACCEPT", {"invite_id": invitation}, "NOT_FOUND")
        self.denied(a, "GROUP_HISTORY", {"group_id": group}, "FORBIDDEN")
        self.result(b.call("GROUP_MESSAGE", {"group_id": group, "text": "Chỉ thành viên còn lại"}))
        self.assertTrue(a.quiet("GROUP_MESSAGE"))
        self.result(b.call("GROUP_LEAVE", {"group_id": group}))
        self.denied(b, "GROUP_HISTORY", {"group_id": group}, "NOT_FOUND")
        with sqlite3.connect(self.db) as db:
            self.assertEqual(db.execute("SELECT count(*) FROM group_messages").fetchone()[0], 0)
            self.assertEqual(db.execute("SELECT count(*) FROM message_activity").fetchone()[0], 0)
            self.assertEqual(db.execute("PRAGMA foreign_key_check").fetchall(), [])

    def test_history_pagination_read_cursor_and_mixed_recency(self):
        a, b = self.peer("alice"), self.peer("bob")
        group = self.group(a)["group_id"]; self.join(a, b, group)
        first = None
        for index in range(24):
            self.result(a.call("GROUP_MESSAGE", {"group_id": group, "text": f"{index}: " + "🙂" * 1023}))
            event = a.event("GROUP_MESSAGE")
            if first is None: first = event["history_id"]
        private = self.result(a.call("PRIVATE_MESSAGE", {"peer_user_id": b.user["user_id"], "text": "private latest"}))
        private_event = a.event("PRIVATE_MESSAGE")
        summary = self.result(b.call("GROUP_LIST"))["groups"][0]
        conversations = self.result(a.call("FRIEND_LIST"))["conversations"]
        self.assertGreater(int(conversations[b.user["user_id"]]["activity_id"]), int(summary["activity_id"]))
        self.assertEqual(private_event["message_id"], private["message_id"])
        seen, before = [], None
        while True:
            page = self.result(b.call("GROUP_HISTORY", {"group_id": group, **({"before": before} if before else {})}))
            self.assertLessEqual(len(page["messages"]), 20)
            seen = page["messages"] + seen
            before = page["next_before"]
            if before is None: break
        self.assertEqual(len(seen), 24)
        self.assertEqual(seen[0]["history_id"], first)
        latest = seen[-1]["history_id"]
        self.result(b.call("GROUP_MARK_READ", {"group_id": group, "history_id": latest}))
        self.result(b.call("GROUP_MARK_READ", {"group_id": group, "history_id": first}))
        self.assertEqual(self.result(b.call("GROUP_LIST"))["groups"][0]["read_through"], latest)
        other = self.group(a, "Other")["group_id"]
        self.denied(a, "GROUP_MARK_READ", {"group_id": other, "history_id": latest}, "NOT_FOUND")
        for payload in ({"name": " "}, {"name": "x" * 129}, {"name": 2}):
            self.denied(a, "GROUP_CREATE", payload, "INVALID_REQUEST")
        self.denied(a, "GROUP_MESSAGE", {"group_id": group, "text": "x" * 4097}, "INVALID_REQUEST")
        self.denied(a, "GROUP_HISTORY", {"group_id": group, "before": "-1"}, "INVALID_REQUEST")

    def test_authentication_and_group_limit(self):
        guest = self.peer()
        self.denied(guest, "GROUP_LIST", {}, "UNAUTHENTICATED")
        a = self.peer("alice")
        for index in range(16): self.group(a, f"Group {index}")
        self.denied(a, "GROUP_CREATE", {"name": "Too many"}, "LIMIT_EXCEEDED")

    def test_failed_activity_write_rolls_back_message_and_never_emits_event(self):
        a, b = self.peer("alice"), self.peer("bob")
        group = self.group(a)["group_id"]; self.join(a, b, group)
        with sqlite3.connect(self.db) as db:
            db.execute("CREATE TRIGGER fail_group_activity BEFORE INSERT ON message_activity WHEN NEW.group_seq IS NOT NULL BEGIN SELECT RAISE(ABORT,'test'); END")
        self.denied(a, "GROUP_MESSAGE", {"group_id": group, "text": "Must roll back"}, "INTERNAL_ERROR")
        self.assertTrue(a.quiet("GROUP_MESSAGE")); self.assertTrue(b.quiet("GROUP_MESSAGE"))
        self.assertEqual(self.result(a.call("GROUP_HISTORY", {"group_id": group}))["messages"], [])
        with sqlite3.connect(self.db) as db:
            db.execute("DROP TRIGGER fail_group_activity")
        self.result(a.call("GROUP_MESSAGE", {"group_id": group, "text": "Real sender", "sender_id": b.user["user_id"]}))
        self.assertEqual(b.event("GROUP_MESSAGE")["sender"], a.user)

    def test_terminal_group_commands_and_offline_invitation(self):
        a, b = self.peer("alice"), self.peer("bob")
        self.start_chat(a, b); a.close(); b.close()
        cli = subprocess.Popen([self.CLIENT, "127.0.0.1", str(self.port)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, text=True, encoding="utf-8", bufsize=1)
        output = queue.Queue()
        reader = threading.Thread(target=lambda: [output.put(line) for line in cli.stdout], daemon=True); reader.start()
        def command(text):
            cli.stdin.write(text + "\n"); cli.stdin.flush()
        def wait(operation):
            while True:
                line = output.get(timeout=5)
                if "{" not in line: continue
                try: message = json.loads(line[line.index("{"):])
                except json.JSONDecodeError: continue
                if message.get("type") == "ERROR": self.fail(str(message))
                if message.get("payload", {}).get("operation") == operation: return self.result(message)
        try:
            command("/login alice"); command("Chatapp123!"); wait("LOGIN")
            command("/gcreate CLI group 👋"); group = wait("GROUP_CREATE")["group"]["group_id"]
            command("/groups"); self.assertEqual(wait("GROUP_LIST")["groups"][0]["group_id"], group)
            command("/gmembers " + group); self.assertEqual(len(wait("GROUP_MEMBERS")["members"]), 1)
            command("/find @bob"); wait("USER_SEARCH")
            command("/ginvite " + group + " @bob"); invitation = wait("GROUP_INVITE")["invite_id"]
            b = self.peer("bob")
            self.result(b.call("GROUP_INVITE_ACCEPT", {"invite_id": invitation}))
            command("/gmsg " + group + " CLI saved message"); wait("GROUP_MESSAGE")
            command("/ghistory " + group); self.assertEqual(wait("GROUP_HISTORY")["messages"][0]["text"], "CLI saved message")
            second = self.group(b, "Bob group")["group_id"]
            invitation = self.invite(b, a, second)
            command("/ginvites"); self.assertEqual(wait("GROUP_INVITES")["invites"][0]["invite_id"], invitation)
            command("/greject " + invitation); wait("GROUP_INVITE_REJECT")
            invitation = self.invite(b, a, second)
            command("/gaccept " + invitation); wait("GROUP_INVITE_ACCEPT")
            command("/gleave " + group); wait("GROUP_LEAVE")
            command("/logout"); wait("LOGOUT"); self.assertEqual(cli.wait(timeout=5), 0)
        finally:
            if cli.poll() is None: cli.terminate(); cli.wait(timeout=5)
            reader.join(timeout=2); cli.stdin.close(); cli.stdout.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--server", required=True); parser.add_argument("--seed", required=True); parser.add_argument("--client", required=True)
    args, remaining = parser.parse_known_args()
    GroupTests.SERVER, GroupTests.SEED, GroupTests.CLIENT = (str(Path(value).resolve()) for value in (args.server, args.seed, args.client))
    unittest.main(argv=[__file__, *remaining], verbosity=2)
