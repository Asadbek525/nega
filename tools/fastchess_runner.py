"""Running fastchess: locating the binary, building the command line,
streaming its progress and keeping its files out of the repository."""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
from datetime import datetime
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
DEFAULT_BOOK = REPO / "tools" / "books" / "nega-8ply.epd"
MATCHES_DIR = REPO / "matches"  # git-ignored

# Lines of fastchess output worth echoing while a match runs.
_PROGRESS_PREFIXES = ("Results of", "Elo:", "LLR:", "Games:", "Ptnml", "LOS:", "SPRT")


def find_fastchess(explicit: str | None) -> str:
    candidate = explicit or os.environ.get("FASTCHESS") or shutil.which("fastchess")
    if not candidate or not Path(candidate).exists():
        sys.exit(
            "error: fastchess not found. Build it from https://github.com/Disservin/fastchess "
            "and put it on PATH, set $FASTCHESS, or pass --fastchess."
        )
    return candidate


def default_jobs() -> int:
    return max(1, (os.cpu_count() or 2) - 2)


def new_run_dir(name: str, explicit: Path | None) -> Path:
    if explicit is not None:
        run_dir = explicit
    else:
        stamp = datetime.now().strftime("%Y%m%d-%H%M%S")
        safe = "".join(c if c.isalnum() or c in "-_." else "_" for c in name)
        run_dir = MATCHES_DIR / f"{stamp}-{safe}"
    run_dir.mkdir(parents=True, exist_ok=False)
    return run_dir


def common_args(
    *, book: Path, rounds: int, concurrency: int, seed: int, pgn: str = "games.pgn"
) -> list[str]:
    """Options shared by every match: paired openings, PGN and log output.
    Periodic autosave is off; fastchess still writes config.json into its
    working directory at the end, which is why it runs inside the run dir."""
    return [
        "-openings", f"file={book}", "format=epd", "order=random",
        "-srand", str(seed),
        "-repeat",
        "-rounds", str(rounds),
        "-concurrency", str(concurrency),
        "-pgnout", f"file={pgn}",
        "-log", "file=fastchess.log", "level=warn",
        "-autosaveinterval", "0",
        "-ratinginterval", "20",
    ]  # fmt: skip


def run(command: list[str], run_dir: Path, echo: bool = True) -> int:
    """Runs fastchess inside run_dir, saving its full output to
    fastchess.out and echoing the periodic rating reports."""
    (run_dir / "command.txt").write_text(" ".join(command) + "\n")
    with open(run_dir / "fastchess.out", "w") as out:
        proc = subprocess.Popen(
            command, cwd=run_dir, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True
        )
        assert proc.stdout is not None
        try:
            for line in proc.stdout:
                out.write(line)
                if echo and line.lstrip().startswith(_PROGRESS_PREFIXES):
                    print("  " + line.strip(), flush=True)
        except KeyboardInterrupt:
            proc.terminate()  # fastchess finishes writing the PGN and exits
            print("\ninterrupted; analysing the games played so far", file=sys.stderr)
        return proc.wait()


def fastchess_summary(run_dir: Path) -> list[str]:
    """fastchess's own final report lines, for cross-checking."""
    path = run_dir / "fastchess.out"
    if not path.exists():
        return []
    lines = path.read_text(errors="replace").splitlines()
    starts = [i for i, line in enumerate(lines) if line.startswith("Results of")]
    if not starts:
        return []
    block = []
    for line in lines[starts[-1] + 1 :]:
        if line.startswith("---"):
            break
        block.append(line.strip())
    return block
