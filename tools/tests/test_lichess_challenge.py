import argparse
import unittest

import lichess_challenge as lc


def bot(name, rating, games=500, **extra):
    return {"id": name.lower(), "username": name,
            "perfs": {"blitz": {"rating": rating, "games": games, **extra}}}  # fmt: skip


class FakeApi:
    """Stands in for lichess.org: `accepts` are the bots that take the game."""

    def __init__(self, *, title="BOT", online=True, playing=False, bots=(), accepts=(), busy=()):
        self.title, self.online, self.playing = title, online, playing
        self.bots, self.accepts, self.busy = list(bots), set(accepts), set(busy)
        self.sent, self.cancelled, self.game = [], [], None

    def account(self):
        return {"id": "negabot", "username": "NegaBot", "title": self.title,
                "perfs": {"blitz": {"rating": 2300}}}  # fmt: skip

    def online_bots(self):
        return self.bots

    def status(self, user_ids):
        out = {}
        for uid in user_ids:
            if uid == "negabot":
                out[uid] = {"id": uid, "online": self.online}
                if self.playing or self.game:
                    out[uid] |= {"playing": True, "playingId": self.game or "oldgame"}
            else:
                out[uid] = {"id": uid, "online": True, "playing": uid in self.busy}
        return out

    def create_challenge(self, user, *, limit, increment, rated):
        self.sent.append((user, limit, increment, rated))
        challenge_id = f"game{len(self.sent)}"
        if user in self.accepts:
            self.game = challenge_id
        return challenge_id

    def cancel_challenge(self, challenge_id):
        self.cancelled.append(challenge_id)


def run(api, **kwargs):
    log = []
    options = {"opponent": None, "limit": 300, "increment": 3, "rated": True, "window": 100}
    url = lc.challenge(api, **(options | kwargs), sleep=lambda s: None, log=log.append)
    return url, "\n".join(log)


class TimeControl(unittest.TestCase):
    def test_parse(self):
        self.assertEqual(lc.parse_tc("5+3"), (300, 3))
        self.assertEqual(lc.parse_tc("0.5+0"), (30, 0))
        for bad in ("5", "5+x", "0+0", "3+-1", ""):
            with self.assertRaises(argparse.ArgumentTypeError):
                lc.parse_tc(bad)

    def test_speed_names_follow_lichess(self):
        self.assertEqual(lc.speed(60, 0), "bullet")
        self.assertEqual(lc.speed(180, 0), "blitz")
        self.assertEqual(lc.speed(300, 3), "blitz")
        self.assertEqual(lc.speed(600, 0), "rapid")
        self.assertEqual(lc.speed(900, 10), "rapid")
        self.assertEqual(lc.speed(1800, 0), "classical")

    def test_default_arguments(self):
        args = lc.parse_args([])
        self.assertEqual(args.tc, (300, 3))
        self.assertFalse(args.casual)
        self.assertEqual(args.window, 100)


class Candidates(unittest.TestCase):
    def test_closest_rating_first_and_unsuitable_bots_dropped(self):
        bots = [
            bot("Far", 2500),
            bot("Near", 2310),
            bot("Nearer", 2295),
            bot("NegaBot", 2300),  # ourselves
            bot("Newcomer", 2300, games=10),
            bot("Provisional", 2300, prov=True),
            bot("Closed", 2300) | {"disabled": True},
            bot("Cheater", 2300) | {"tosViolation": True},
            {"id": "norating", "username": "NoRating", "perfs": {}},
        ]
        found = lc.candidates(bots, me="negabot", perf="blitz", rating=2300, window=100)
        self.assertEqual([b["name"] for b in found], ["Nearer", "Near"])


class Challenge(unittest.TestCase):
    def test_asks_the_next_bot_when_one_does_not_answer(self):
        api = FakeApi(bots=[bot("Silent", 2301), bot("Willing", 2320)], accepts={"willing"})
        url, log = run(api)
        self.assertEqual(url, "https://lichess.org/game2")
        self.assertEqual([s[0] for s in api.sent], ["silent", "willing"])
        self.assertEqual(api.cancelled, ["game1"])  # nothing is left pending
        self.assertEqual(api.sent[1][1:], (300, 3, True))
        self.assertIn("Game started", log)

    def test_busy_bots_are_not_asked(self):
        api = FakeApi(bots=[bot("Busy", 2301), bot("Free", 2320)], accepts={"free"},
                      busy={"busy"})  # fmt: skip
        url, _ = run(api)
        self.assertEqual([s[0] for s in api.sent], ["free"])
        self.assertIsNotNone(url)

    def test_named_opponent_and_casual(self):
        api = FakeApi(accepts={"somebot"})
        url, _ = run(api, opponent="SomeBot", rated=False, limit=180, increment=2)
        self.assertEqual(api.sent, [("somebot", 180, 2, False)])
        self.assertEqual(url, "https://lichess.org/game1")

    def test_nothing_is_sent_unless_the_bot_can_play(self):
        cases = {
            "not a BOT account": FakeApi(title=None, bots=[bot("X", 2300)]),
            "offline": FakeApi(online=False, bots=[bot("X", 2300)]),
            "in a game already": FakeApi(playing=True, bots=[bot("X", 2300)]),
            "No online bot": FakeApi(bots=[bot("TooStrong", 2900)]),
        }
        for message, api in cases.items():
            url, log = run(api)
            self.assertIsNone(url, message)
            self.assertEqual(api.sent, [], message)
            self.assertIn(message, log)

    def test_dry_run_sends_nothing(self):
        api = FakeApi(bots=[bot("Willing", 2320)], accepts={"willing"})
        url, log = run(api, dry_run=True)
        self.assertEqual(url, "")
        self.assertEqual(api.sent, [])
        self.assertIn("would challenge Willing (2320)", log)

    def test_gives_up_after_a_few_attempts(self):
        api = FakeApi(bots=[bot(f"Bot{i}", 2300 + i) for i in range(20)])
        url, log = run(api)
        self.assertIsNone(url)
        self.assertEqual(len(api.sent), lc.MAX_ATTEMPTS)
        self.assertEqual(len(api.cancelled), lc.MAX_ATTEMPTS)
        self.assertIn("Nobody accepted", log)


if __name__ == "__main__":
    unittest.main()
