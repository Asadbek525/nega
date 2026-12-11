#!/usr/bin/env python3
"""Start a test game for the bot right now: challenge another Lichess bot.

    python3 tools/lichess_challenge.py                  # a bot rated close to ours, 5+3, rated
    python3 tools/lichess_challenge.py --tc 3+2 --casual
    python3 tools/lichess_challenge.py --opponent SomeBot --open
    python3 tools/lichess_challenge.py --dry-run        # only show who would be asked

Left alone, the bot challenges somebody only after fifteen idle minutes (see
tools/lichess/config.yml). This script sends one challenge at once. It only
*starts* the game: the moves are played by the running bot (see
lichess_bot.py), so the bot must be online and not in a game already.

Without --opponent it looks through the bots that are online, keeps those
with an established rating within --range points of ours at the chosen
speed, and asks them one after another, closest rating first, until one
accepts.

The token is the bot's own, found the same way as by lichess_bot.py; it is
sent to lichess.org only and never printed. Standard library only.
"""

from __future__ import annotations

import argparse
import json
import os
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
import webbrowser
from typing import Callable

from lichess_bot import TOKEN_ENV, find_token, token_file

LICHESS = "https://lichess.org"
USER_AGENT = "nega-lichess-tools"
# An opponent must have played this many games at the chosen speed, so that
# its rating means something.
MIN_GAMES = 50
# How many bots to ask before giving up.
MAX_ATTEMPTS = 6


class ApiError(Exception):
    pass


class LichessApi:
    """The few lichess.org endpoints this script needs."""

    def __init__(self, token: str, base: str = LICHESS):
        self._token = token
        self._base = base

    def _request(self, path: str, data: dict[str, str] | None = None) -> str:
        body = urllib.parse.urlencode(data).encode() if data is not None else None
        request = urllib.request.Request(
            self._base + path,
            data=body,
            method="POST" if data is not None else "GET",
            headers={"Authorization": f"Bearer {self._token}", "User-Agent": USER_AGENT,
                     "Accept": "application/json"},
        )  # fmt: skip
        try:
            with urllib.request.urlopen(request, timeout=30) as response:
                return response.read().decode()
        except urllib.error.HTTPError as e:
            detail = e.read().decode(errors="replace")[:200]
            raise ApiError(f"lichess.org answered {e.code} for {path}: {detail}") from None
        except urllib.error.URLError as e:
            raise ApiError(f"cannot reach lichess.org: {e.reason}") from None

    def account(self) -> dict:
        return json.loads(self._request("/api/account"))

    def online_bots(self) -> list[dict]:
        text = self._request("/api/bot/online?nb=300")
        return [json.loads(line) for line in text.splitlines() if line.strip()]

    def status(self, user_ids: list[str]) -> dict[str, dict]:
        """Online / playing state by user id."""
        ids = ",".join(user_ids)
        users = json.loads(self._request(f"/api/users/status?withGameIds=true&ids={ids}"))
        return {u["id"]: u for u in users}

    def create_challenge(self, user: str, *, limit: int, increment: int, rated: bool) -> str:
        """Returns the challenge id, which is also the id of the game if accepted."""
        answer = json.loads(self._request(
            f"/api/challenge/{urllib.parse.quote(user)}",
            {"rated": "true" if rated else "false", "clock.limit": str(limit),
             "clock.increment": str(increment), "variant": "standard", "color": "random"},
        ))  # fmt: skip
        return answer.get("id") or answer["challenge"]["id"]

    def cancel_challenge(self, challenge_id: str) -> None:
        self._request(f"/api/challenge/{challenge_id}/cancel", {})


def parse_tc(text: str) -> tuple[int, int]:
    """'5+3' (minutes + seconds of increment) -> (300, 3)."""
    try:
        minutes, increment = text.split("+")
        limit = round(float(minutes) * 60)
        inc = int(increment)
    except ValueError:
        raise argparse.ArgumentTypeError(f"expected MINUTES+INCREMENT such as 5+3, got {text!r}")
    if limit <= 0 or inc < 0:
        raise argparse.ArgumentTypeError(f"not a time control: {text!r}")
    return limit, inc


def speed(limit: int, increment: int) -> str:
    """Lichess's name for a time control: it estimates a game at 40 moves."""
    estimate = limit + 40 * increment
    if estimate < 30:
        return "ultraBullet"
    if estimate < 180:
        return "bullet"
    if estimate < 480:
        return "blitz"
    if estimate < 1500:
        return "rapid"
    return "classical"


def candidates(bots: list[dict], *, me: str, perf: str, rating: int, window: int) -> list[dict]:
    """Bots worth asking, closest rating first: not us, not closed or marked
    for cheating, with an established rating at this speed within `window`
    points of `rating`."""
    found = []
    for bot in bots:
        stats = bot.get("perfs", {}).get(perf, {})
        if bot.get("id") == me or bot.get("disabled") or bot.get("tosViolation"):
            continue
        if stats.get("prov") or stats.get("games", 0) < MIN_GAMES or "rating" not in stats:
            continue
        if abs(stats["rating"] - rating) > window:
            continue
        found.append({"id": bot["id"], "name": bot.get("username", bot["id"]),
                      "rating": stats["rating"]})  # fmt: skip
    return sorted(found, key=lambda b: (abs(b["rating"] - rating), b["id"]))


def challenge(
    api: LichessApi,
    *,
    opponent: str | None,
    limit: int,
    increment: int,
    rated: bool,
    window: int,
    dry_run: bool = False,
    wait: float = 20.0,
    sleep: Callable[[float], None] = time.sleep,
    log: Callable[[str], None] = print,
) -> str | None:
    """Sends challenges until one is accepted. Returns the game's URL, or
    None if no game was started (the reason has been logged). With dry_run
    nothing is sent: the bots that would be asked are logged and "" returned."""
    account = api.account()
    me, name = account["id"], account.get("username", account["id"])
    if account.get("title") != "BOT":
        # Fair play: an engine may only ever play on a labelled BOT account.
        log(f"{name} is not a BOT account. Nothing was sent.")
        return None

    mine = api.status([me]).get(me, {})
    if not mine.get("online"):
        log(f"{name} is offline: the bot is not running, so nobody would play the game.")
        return None
    if mine.get("playing"):
        log(f"{name} is in a game already: {LICHESS}/{mine.get('playingId', '')}")
        if not dry_run:
            return None

    perf = speed(limit, increment)
    if opponent:
        targets = [{"id": opponent.lower(), "name": opponent, "rating": None}]
    else:
        rating = account.get("perfs", {}).get(perf, {}).get("rating", 1500)
        targets = candidates(api.online_bots(), me=me, perf=perf, rating=rating, window=window)
        if not targets:
            log(f"No online bot with an established {perf} rating within {window} of {rating}. "
                "Try a larger --range.")  # fmt: skip
            return None
        # Skip the ones that are busy: they could not answer anyway.
        busy = api.status([t["id"] for t in targets[:100]])
        targets = [t for t in targets if not busy.get(t["id"], {}).get("playing")]
        log(f"{name} ({perf} {rating}): {len(targets)} free bots within {window} points.")

    kind = "rated" if rated else "casual"
    for target in targets[:MAX_ATTEMPTS]:
        described = target["name"] + (f" ({target['rating']})" if target["rating"] else "")
        if dry_run:
            log(f"  would challenge {described} to a {kind} {limit // 60}+{increment} game")
            continue
        try:
            challenge_id = api.create_challenge(target["id"], limit=limit, increment=increment,
                                                rated=rated)  # fmt: skip
        except ApiError as e:
            log(f"  {described}: could not be challenged ({e})")
            continue
        log(f"  {described}: challenged to a {kind} {limit // 60}+{increment} game, waiting ...")

        waited = 0.0
        while waited < wait:
            sleep(2.0)
            waited += 2.0
            if api.status([me]).get(me, {}).get("playingId") == challenge_id:
                url = f"{LICHESS}/{challenge_id}"
                log(f"Game started: {url}")
                return url
        try:
            api.cancel_challenge(challenge_id)
        except ApiError:
            pass  # already declined or expired
        log(f"  {described}: no answer, challenge withdrawn.")

    if dry_run:
        return ""
    log("Nobody accepted. Nothing is pending.")
    return None


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=__doc__.split("\n\n")[0], formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--opponent", help="challenge this account instead of picking a bot")
    parser.add_argument("--tc", type=parse_tc, default="5+3", metavar="MIN+INC",
                        help="time control, minutes+increment (default 5+3)")  # fmt: skip
    parser.add_argument("--casual", action="store_true", help="unrated game (default: rated)")
    parser.add_argument("--range", type=int, default=100, dest="window", metavar="POINTS",
                        help="how far the opponent's rating may be from ours (default 100)")  # fmt: skip
    parser.add_argument("--open", action="store_true", help="open the game in the browser")
    parser.add_argument("--dry-run", action="store_true",
                        help="send nothing, only show which bots would be asked")  # fmt: skip
    return parser.parse_args(argv)


def main() -> None:
    args = parse_args(sys.argv[1:])
    token = find_token(dict(os.environ), token_file())
    if token is None:
        sys.exit(f"error: no Lichess token. Set {TOKEN_ENV} or put it in {token_file()}.")
    limit, increment = args.tc
    try:
        url = challenge(LichessApi(token), opponent=args.opponent, limit=limit,
                        increment=increment, rated=not args.casual, window=args.window,
                        dry_run=args.dry_run)  # fmt: skip
    except ApiError as e:
        sys.exit(f"error: {e}")
    if url is None:
        sys.exit(1)
    if args.open:
        webbrowser.open(url)


if __name__ == "__main__":
    main()
