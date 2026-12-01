"""A minimal synchronous UCI client, enough for scripted analysis."""

from __future__ import annotations

import subprocess
from dataclasses import dataclass, field

MATE_SCORE = 100_000  # centipawn stand-in for "mate", far above any real eval


@dataclass
class PvLine:
    multipv: int
    depth: int
    score_cp: int  # from the side to move's point of view; mates are +-MATE_SCORE
    moves: list[str] = field(default_factory=list)


class UciEngine:
    def __init__(self, command: list[str], options: dict[str, object] | None = None):
        self._proc = subprocess.Popen(
            command,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
            bufsize=1,
        )
        self.send("uci")
        self._wait_for("uciok")
        for name, value in (options or {}).items():
            self.set_option(name, value)
        self.ready()

    def send(self, line: str) -> None:
        assert self._proc.stdin is not None
        self._proc.stdin.write(line + "\n")
        self._proc.stdin.flush()

    def _readline(self) -> str:
        assert self._proc.stdout is not None
        line = self._proc.stdout.readline()
        if not line:
            raise RuntimeError("engine exited unexpectedly")
        return line.rstrip("\n")

    def _wait_for(self, prefix: str) -> list[str]:
        lines = []
        while True:
            line = self._readline()
            lines.append(line)
            if line.startswith(prefix):
                return lines

    def ready(self) -> None:
        self.send("isready")
        self._wait_for("readyok")

    def set_option(self, name: str, value: object) -> None:
        if isinstance(value, bool):
            value = "true" if value else "false"
        self.send(f"setoption name {name} value {value}")

    def new_game(self) -> None:
        self.send("ucinewgame")
        self.ready()

    def set_position(self, fen: str | None = None, moves: list[str] | None = None) -> None:
        base = f"fen {fen}" if fen else "startpos"
        tail = f" moves {' '.join(moves)}" if moves else ""
        self.send(f"position {base}{tail}")

    def go_depth(self, depth: int) -> tuple[str, list[PvLine]]:
        """Searches to a fixed depth. Returns the best move and the deepest
        line for every multipv index, best first."""
        self.send(f"go depth {depth}")
        lines: dict[int, PvLine] = {}
        output = self._wait_for("bestmove")
        for line in output[:-1]:
            parsed = parse_info(line)
            if parsed is not None:
                lines[parsed.multipv] = parsed
        best = output[-1].split()[1]
        return best, [lines[k] for k in sorted(lines)]

    def fen(self) -> str:
        """FEN of the current position, via the non-standard 'd' command
        (supported by Stockfish and Nega)."""
        self.send("d")
        self.send("isready")
        fen = None
        for line in self._wait_for("readyok"):
            if line.startswith("Fen:") or line.startswith("FEN:"):
                fen = line.split(":", 1)[1].strip()
        if fen is None:
            raise RuntimeError("engine did not print a FEN for 'd'")
        return fen

    def quit(self) -> None:
        try:
            self.send("quit")
            self._proc.wait(timeout=5)
        except (BrokenPipeError, subprocess.TimeoutExpired):
            self._proc.kill()

    def __enter__(self) -> UciEngine:
        return self

    def __exit__(self, *exc: object) -> None:
        self.quit()


def parse_info(line: str) -> PvLine | None:
    """Parses an 'info ... score ... pv ...' line; None for other lines."""
    tokens = line.split()
    if not tokens or tokens[0] != "info" or "pv" not in tokens or "score" not in tokens:
        return None
    if "lowerbound" in tokens or "upperbound" in tokens:
        return None
    depth = int(tokens[tokens.index("depth") + 1]) if "depth" in tokens else 0
    multipv = int(tokens[tokens.index("multipv") + 1]) if "multipv" in tokens else 1
    i = tokens.index("score")
    kind, value = tokens[i + 1], int(tokens[i + 2])
    if kind == "mate":
        score = MATE_SCORE - abs(value) if value > 0 else -MATE_SCORE + abs(value)
    else:
        score = value
    moves = tokens[tokens.index("pv") + 1 :]
    return PvLine(multipv, depth, score, moves)
