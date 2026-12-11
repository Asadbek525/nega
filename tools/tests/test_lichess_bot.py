import re
import tempfile
import unittest
from pathlib import Path

import lichess_bot


class TokenTest(unittest.TestCase):
    def test_parse_token_skips_blank_lines_and_comments(self):
        self.assertEqual(lichess_bot.parse_token("# my bot\n\n  lip_abc123  \n"), "lip_abc123")

    def test_parse_token_of_an_empty_file_is_none(self):
        self.assertIsNone(lichess_bot.parse_token(""))
        self.assertIsNone(lichess_bot.parse_token("# nothing here\n\n"))

    def test_environment_wins_over_the_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "token"
            path.write_text("lip_file\n")
            env = {lichess_bot.TOKEN_ENV: "lip_env"}
            self.assertEqual(lichess_bot.find_token(env, path), "lip_env")

    def test_file_is_used_without_the_environment_variable(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "token"
            path.write_text("lip_file\n")
            self.assertEqual(lichess_bot.find_token({}, path), "lip_file")
            self.assertEqual(lichess_bot.find_token({lichess_bot.TOKEN_ENV: "  "}, path), "lip_file")

    def test_no_token_anywhere_is_none(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.assertIsNone(lichess_bot.find_token({}, Path(tmp) / "missing"))


class RunCommandTest(unittest.TestCase):
    def test_uses_the_config_from_the_repository(self):
        command = lichess_bot.run_command(Path("/bridge"), [])
        self.assertEqual(command[1], str(Path("/bridge") / "lichess-bot.py"))
        self.assertEqual(command[2:], ["--config", str(lichess_bot.CONFIG)])
        self.assertTrue(lichess_bot.CONFIG.is_file())

    def test_extra_arguments_are_passed_through(self):
        self.assertEqual(lichess_bot.run_command(Path("/bridge"), ["-v"])[-1], "-v")
        self.assertEqual(lichess_bot.run_command(Path("/bridge"), ["--", "-u"])[-1], "-u")
        self.assertNotIn("--", lichess_bot.run_command(Path("/bridge"), ["--", "-u"]))


class PinningTest(unittest.TestCase):
    def test_lichess_bot_is_pinned_to_a_full_commit_hash(self):
        # A branch or tag name could move; a full hash cannot.
        self.assertRegex(lichess_bot.LICHESS_BOT_COMMIT, r"^[0-9a-f]{40}$")


class ConfigFileTest(unittest.TestCase):
    def test_the_committed_config_holds_no_token(self):
        text = lichess_bot.CONFIG.read_text()
        tokens = re.findall(r"^token:\s*(.*)$", text, flags=re.MULTILINE)
        self.assertEqual(tokens, ['""'])
        self.assertNotIn("lip_", text)  # the prefix of every Lichess personal token


if __name__ == "__main__":
    unittest.main()
