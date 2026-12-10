#!/usr/bin/env python3
"""Exercise the seed executable against real SQLite files, without pip packages."""

import argparse
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile
import unittest


DEMO_NAMES = {"alice", "bob", "charlie", "david", "eve", "frank", "grace", "heidi", "ivan", "judy"}


class SeedTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="chatapp-accounts-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.db = self.root / "nested" / "accounts.sqlite3"

    def seed(self, path=None, success=True):
        result = subprocess.run([SEED, str(path or self.db)], capture_output=True, text=True,
                                encoding="utf-8", timeout=20)
        if success:
            self.assertEqual(result.returncode, 0, result.stderr)
        else:
            self.assertNotEqual(result.returncode, 0)
        self.assertNotIn("Chatapp123!", result.stdout + result.stderr)
        self.assertNotIn("$argon2id$", result.stdout + result.stderr)
        return result

    def rows(self):
        with sqlite3.connect(self.db) as connection:
            return connection.execute("SELECT id, username, password_hash FROM users ORDER BY username").fetchall()

    def test_initial_seed_and_repeat_preserve_rows(self):
        self.assertIn("Added 10", self.seed().stdout)
        original = self.rows()
        self.assertEqual({row[1] for row in original}, DEMO_NAMES)
        self.assertEqual(len({row[0] for row in original}), 10)
        self.assertEqual(len({row[2] for row in original}), 10)
        for _, _, hashed in original:
            self.assertTrue(hashed.startswith("$argon2id$"))
            self.assertNotIn("Chatapp123!", hashed)
        self.assertIn("Added 0", self.seed().stdout)
        self.assertEqual(self.rows(), original)
        with sqlite3.connect(self.db) as connection:
            self.assertEqual(connection.execute("PRAGMA integrity_check").fetchone()[0], "ok")
            columns = connection.execute("PRAGMA table_info(users)").fetchall()
            self.assertEqual([column[1] for column in columns], ["id", "username", "password_hash"])

    def test_partial_database_only_adds_missing_users(self):
        self.seed()
        before = {username: (identifier, hashed) for identifier, username, hashed in self.rows()}
        with sqlite3.connect(self.db) as connection:
            connection.execute("DELETE FROM users WHERE username = ?", ("judy",))
            connection.execute("INSERT INTO users VALUES (?, ?, ?)",
                               ("custom-id", "custom_user", before["alice"][1]))
        self.assertIn("Added 1", self.seed().stdout)
        after = {username: (identifier, hashed) for identifier, username, hashed in self.rows()}
        self.assertEqual(len(after), 11)
        for username in DEMO_NAMES - {"judy"}:
            self.assertEqual(after[username], before[username])
        self.assertEqual(after["custom_user"], ("custom-id", before["alice"][1]))

    def test_failure_rolls_back_every_insert_and_can_recover(self):
        self.seed()
        with sqlite3.connect(self.db) as connection:
            connection.execute("DELETE FROM users")
            connection.execute("""
                CREATE TRIGGER fail_seed BEFORE INSERT ON users
                WHEN NEW.username = 'eve'
                BEGIN SELECT RAISE(ABORT, 'simulated write failure'); END
            """)
        result = self.seed(success=False)
        self.assertIn("simulated write failure", result.stderr)
        self.assertEqual(self.rows(), [], "earlier inserts were not rolled back")
        with sqlite3.connect(self.db) as connection:
            connection.execute("DROP TRIGGER fail_seed")
        self.assertIn("Added 10", self.seed().stdout)
        self.assertEqual(len(self.rows()), 10)

    def test_database_enforces_username_uniqueness(self):
        self.seed()
        with sqlite3.connect(self.db) as connection:
            with self.assertRaises(sqlite3.IntegrityError):
                connection.execute("INSERT INTO users VALUES (?, ?, ?)",
                                   ("other-id", "alice", self.rows()[0][2]))

    def test_default_path_is_relative_to_working_directory(self):
        result = subprocess.run([SEED], cwd=self.root, capture_output=True, text=True,
                                encoding="utf-8", timeout=20)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue((self.root / "data" / "chatapp.sqlite3").is_file())

    def test_invalid_parent_and_arguments_report_errors(self):
        parent_file = self.root / "not-a-directory"
        parent_file.write_text("keep this file", encoding="utf-8")
        self.seed(parent_file / "accounts.sqlite3", success=False)
        self.assertEqual(parent_file.read_text(encoding="utf-8"), "keep this file")
        result = subprocess.run([SEED, "--unknown"], capture_output=True, text=True, timeout=5)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("usage:", result.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--seed", required=True)
    args, remaining = parser.parse_known_args()
    SEED = os.path.abspath(args.seed)
    unittest.main(argv=[__file__] + remaining, verbosity=2)
