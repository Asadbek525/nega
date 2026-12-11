import unittest

from match import option_args


class OptionArgs(unittest.TestCase):
    def test_uci_options_become_fastchess_arguments(self):
        self.assertEqual(option_args(["Threads=4"]), ["option.Threads=4"])
        self.assertEqual(
            option_args(["Move Overhead = 100", "Hash=64"]),
            ["option.Move Overhead=100", "option.Hash=64"],
        )
        self.assertEqual(option_args([]), [])

    def test_malformed_options_are_rejected(self):
        for bad in ("Threads", "=4", "Threads=", " = "):
            with self.assertRaises(ValueError):
                option_args([bad])


if __name__ == "__main__":
    unittest.main()
