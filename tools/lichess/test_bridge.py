"""End-to-end check of the Lichess bridge. Run it with

    python3 tools/lichess_bot.py check

The real lichess-bot main loop plays a whole game with the real Nega binary
and the real tools/lichess/config.yml. Only lichess.org itself is replaced,
by the mock that lichess-bot uses for its own tests (test_bot/lichess.py),
so no token and no network are needed.

This file runs under pytest inside the lichess-bot checkout; it is not part
of the standard-library unittest suite in tools/tests/.
"""

from __future__ import annotations

import datetime
import logging
import queue
import random
import threading
import time
from dataclasses import dataclass
from pathlib import Path

import chess
import pytest
import yaml
from lib import config, lichess_bot
from lib.lichess import MAX_CHAT_MESSAGE_LEN
from lib.timer import Timer, seconds
from test_bot import lichess as mock_lichess

CONFIG_PATH = Path(__file__).resolve().parent / "config.yml"
LONGEST_USERNAME = "x" * 30  # Lichess allows at most 30 characters

# The mocked game stream announces these clocks in its first message.
START_TIME = seconds(10)
INCREMENT = seconds(0.1)


def test_config_is_valid(monkeypatch: pytest.MonkeyPatch) -> None:
    """lichess-bot's own validation accepts the file, and the settings Nega
    depends on are what the engine can actually do."""
    monkeypatch.delenv("LICHESS_BOT_TOKEN", raising=False)
    cfg = config.load_config(str(CONFIG_PATH))

    assert cfg.token == "", "the token must come from the environment, never from this file"
    assert cfg.engine.protocol == "uci"
    assert cfg.engine.ponder is True, "Nega thinks on the opponent's time"
    assert cfg.challenge.variants == ["standard"], "Nega plays standard chess only"
    assert "correspondence" not in cfg.challenge.time_controls
    assert cfg.matchmaking.challenge_variant == "standard"
    # Lichess allows a bot 100 games a day against other bots.
    assert cfg.matchmaking.challenge_timeout * 100 >= 24 * 60, "would challenge bots too often"


def test_greetings_fit_in_a_chat_message() -> None:
    greetings = yaml.safe_load(CONFIG_PATH.read_text())["greeting"]
    for name, text in greetings.items():
        message = text.format(opponent=LONGEST_USERNAME, me=LONGEST_USERNAME)
        assert len(message) <= MAX_CHAT_MESSAGE_LEN, f"greeting.{name} is too long for Lichess chat"
        assert "why" in message or name.startswith("goodbye_"), f"greeting.{name}: explain the name"


@dataclass
class GameReport:
    board: chess.Board
    bot_flagged: bool


def random_opponent(
    move_queue: queue.Queue[chess.Move | None],
    board_queue: queue.Queue[chess.Board],
    clock_queue: queue.Queue[tuple[datetime.timedelta, datetime.timedelta, datetime.timedelta]],
    reports: queue.Queue[GameReport],
) -> None:
    """Plays White with random legal moves and keeps the clocks, as lichess.org
    would. The bot under test is Black."""
    rng = random.Random(2026)
    board = chess.Board()
    wtime = btime = START_TIME
    bot_flagged = False

    while not board.is_game_over():
        if board.turn == chess.WHITE:
            board.push(rng.choice(list(board.legal_moves)))
            board_queue.put(board)
            clock_queue.put((wtime, btime, INCREMENT))
        else:
            timer = Timer()
            # None means lichess-bot reopened the game stream: resend the position.
            while (move := move_queue.get()) is None:
                board_queue.put(board)
                clock_queue.put((wtime, btime, INCREMENT))
            assert move in board.legal_moves, f"illegal move {move} in {board.fen()}"
            board.push(move)
            if len(board.move_stack) > 2:  # Lichess starts the clocks after each side's first move
                btime -= timer.time_since_reset()
                bot_flagged = bot_flagged or btime < seconds(0)
                btime += INCREMENT

    board_queue.put(board)
    clock_queue.put((wtime, btime, INCREMENT))
    reports.put(GameReport(board, bot_flagged))


@pytest.mark.timeout(300)
def test_plays_a_whole_game(tmp_path: Path) -> None:
    """Nega, driven by lichess-bot with the production config, beats a random
    mover by checkmate without an illegal move and without losing on time."""
    raw_config = yaml.safe_load(CONFIG_PATH.read_text())
    raw_config["pgn_directory"] = str(tmp_path)
    raw_config["matchmaking"]["allow_matchmaking"] = False  # the mock has nobody to challenge
    config.insert_default_values(raw_config)
    cfg = config.Configuration(raw_config)

    lichess_bot.logging_configurer(logging.INFO, None, True)
    lichess_bot.disable_restart()

    # Manager queues, because lichess-bot plays the game in a separate process.
    from multiprocessing import Manager

    manager = Manager()
    move_queue = manager.Queue()
    board_queue = manager.Queue()
    clock_queue = manager.Queue()
    li = mock_lichess.Lichess(move_queue, board_queue, clock_queue)

    reports: queue.Queue[GameReport] = queue.Queue()
    opponent = threading.Thread(
        target=random_opponent, args=(move_queue, board_queue, clock_queue, reports), daemon=True
    )
    opponent.start()
    lichess_bot.start(li, li.get_profile(), cfg, logging.INFO, None, True, one_game=True)

    report = reports.get(timeout=30)
    outcome = report.board.outcome()
    assert outcome is not None
    assert outcome.termination == chess.Termination.CHECKMATE, outcome
    assert outcome.winner == chess.BLACK
    assert not report.bot_flagged, "Nega ran out of time"

    time.sleep(0.5)  # the PGN is written by another process
    assert (tmp_path / "b games.pgn").is_file()
