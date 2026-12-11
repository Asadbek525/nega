#!/usr/bin/env python3
"""Run Nega as a Lichess BOT through the lichess-bot bridge.

    python3 tools/lichess_bot.py setup    # fetch lichess-bot, install it, build Nega into it
    python3 tools/lichess_bot.py check    # play a whole game against a mocked lichess.org
    python3 tools/lichess_bot.py run      # go online and play (needs a token)

lichess-bot (https://github.com/lichess-bot-devs/lichess-bot) talks to the
Lichess Bot API and drives a UCI engine. It is not vendored into this
repository: `setup` checks out one pinned commit next to the engine build
cache ($NEGA_CACHE or ~/.cache/nega), creates a virtual environment for it
and copies a Release build of Nega into its engines/ directory. The bot's
behaviour is configured in tools/lichess/config.yml.

The Lichess API token is read from the LICHESS_BOT_TOKEN environment
variable, or from the file ~/.config/nega/lichess-token (override the path
with $NEGA_LICHESS_TOKEN_FILE). It is never written to the repository.

Arguments after `run` go to lichess-bot itself, e.g. `run -v` for verbose
output. `run -u` upgrades the account to a BOT account first, which Lichess
cannot undo.
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

import build_engine

REPO = Path(__file__).resolve().parent.parent
CONFIG = REPO / "tools" / "lichess" / "config.yml"
BRIDGE_TEST = REPO / "tools" / "lichess" / "test_bridge.py"

LICHESS_BOT_URL = "https://github.com/lichess-bot-devs/lichess-bot.git"
# Pinned so that an upstream change cannot alter the bot's behaviour unnoticed.
# To update: change the commit, then run `setup` and `check`.
LICHESS_BOT_COMMIT = "83e0906ec424ff4cbd2a7f13a1f939c3794216a3"  # version 2026.12.9.1
MIN_PYTHON = (3, 11)  # lichess-bot's requirement
CHECK_REQUIREMENTS = ["pytest~=9.2", "pytest-timeout~=2.4"]

TOKEN_ENV = "LICHESS_BOT_TOKEN"
TOKEN_FILE_ENV = "NEGA_LICHESS_TOKEN_FILE"


def bridge_dir() -> Path:
    return build_engine.cache_dir() / "lichess-bot"


def checkout_dir() -> Path:
    return bridge_dir() / "src"


def venv_python() -> Path:
    bin_dir = "Scripts" if os.name == "nt" else "bin"
    return bridge_dir() / "venv" / bin_dir / "python"


def installed_engine() -> Path:
    return checkout_dir() / "engines" / "nega"


def token_file() -> Path:
    default = Path.home() / ".config" / "nega" / "lichess-token"
    return Path(os.environ.get(TOKEN_FILE_ENV, default))


def parse_token(text: str) -> str | None:
    """The token in the contents of a token file: the first line that is not
    blank or a # comment. None if there is none."""
    for line in text.splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            return line
    return None


def find_token(env: dict[str, str], path: Path) -> str | None:
    """The environment variable wins over the file."""
    token = env.get(TOKEN_ENV, "").strip()
    if token:
        return token
    try:
        return parse_token(path.read_text())
    except FileNotFoundError:
        return None


def run_command(directory: Path, extra_args: list[str]) -> list[str]:
    """The lichess-bot command line. `extra_args` are passed through; a
    leading "--" (used to separate them from our own options) is dropped."""
    if extra_args[:1] == ["--"]:
        extra_args = extra_args[1:]
    return [
        str(venv_python()),
        str(directory / "lichess-bot.py"),
        "--config",
        str(CONFIG),
        *extra_args,
    ]


def _git(*args: str) -> str:
    return subprocess.run(
        ["git", "-C", str(checkout_dir()), *args], check=True, capture_output=True, text=True
    ).stdout.strip()


def bridge_commit() -> str | None:
    """The lichess-bot commit that is checked out, None if there is none yet."""
    result = subprocess.run(
        ["git", "-C", str(checkout_dir()), "rev-parse", "--verify", "--quiet", "HEAD"],
        capture_output=True,
        text=True,
    )
    return result.stdout.strip() if result.returncode == 0 else None


def _fetch_bridge() -> None:
    src = checkout_dir()
    if not (src / ".git").exists():
        src.mkdir(parents=True, exist_ok=True)
        _git("init", "--quiet")
        _git("remote", "add", "origin", LICHESS_BOT_URL)
    if bridge_commit() == LICHESS_BOT_COMMIT:
        return
    print(f"fetching lichess-bot {LICHESS_BOT_COMMIT[:7]} ...", file=sys.stderr)
    _git("fetch", "--quiet", "--depth", "1", "origin", LICHESS_BOT_COMMIT)
    _git("checkout", "--quiet", "--detach", "FETCH_HEAD")


def _install_requirements() -> None:
    python = venv_python()
    if not python.exists():
        print("creating the virtual environment ...", file=sys.stderr)
        subprocess.run([sys.executable, "-m", "venv", str(bridge_dir() / "venv")], check=True)
    print("installing lichess-bot's requirements ...", file=sys.stderr)
    subprocess.run(
        [
            str(python),
            "-m",
            "pip",
            "install",
            "--quiet",
            "--disable-pip-version-check",
            "-r",
            str(checkout_dir() / "requirements.txt"),
            *CHECK_REQUIREMENTS,
        ],
        check=True,
    )


def _install_engine(ref: str) -> build_engine.EngineBuild:
    engine = build_engine.build(ref, quiet=True)
    target = installed_engine()
    target.parent.mkdir(parents=True, exist_ok=True)
    partial = target.with_suffix(".partial")
    shutil.copy2(engine.path, partial)
    partial.replace(target)  # atomic, so a running bot never starts a half-copied binary
    return engine


def _require_setup() -> None:
    if not venv_python().exists() or not installed_engine().exists():
        sys.exit("error: not set up yet; run `python3 tools/lichess_bot.py setup` first")
    if bridge_commit() != LICHESS_BOT_COMMIT:
        sys.exit("error: the pinned lichess-bot commit has changed; run `setup` again")


def cmd_setup(args: argparse.Namespace) -> None:
    if sys.version_info < MIN_PYTHON:
        sys.exit(f"error: lichess-bot needs Python {MIN_PYTHON[0]}.{MIN_PYTHON[1]} or newer")
    _fetch_bridge()
    _install_requirements()
    engine = _install_engine(args.engine)
    print(f"lichess-bot {LICHESS_BOT_COMMIT[:7]} with Nega {engine.label}: {checkout_dir()}")


def cmd_check(args: argparse.Namespace) -> None:
    _require_setup()
    # pytest runs inside the checkout so that lichess-bot's modules and its
    # mocked lichess.org (test_bot/) can be imported.
    result = subprocess.run(
        [
            str(venv_python()),
            "-m",
            "pytest",
            str(BRIDGE_TEST),
            "--rootdir",
            str(BRIDGE_TEST.parent),
            "-p",
            "no:cacheprovider",
            *(["-s", "-v"] if args.verbose else ["-q"]),
        ],
        cwd=checkout_dir(),
        env={**os.environ, "PYTHONDONTWRITEBYTECODE": "1"},
    )
    sys.exit(result.returncode)


def cmd_run(args: argparse.Namespace) -> None:
    _require_setup()
    token = find_token(dict(os.environ), token_file())
    if token is None:
        sys.exit(
            f"error: no Lichess token. Set ${TOKEN_ENV} or put the token in {token_file()}\n"
            "Create one (scope: bot:play) at "
            "https://lichess.org/account/oauth/token/create?scopes[]=bot:play&description=nega"
        )
    directory = checkout_dir()
    os.chdir(directory)
    command = run_command(directory, args.bridge_args)
    # Replace this process, so Ctrl-C and service managers signal lichess-bot directly.
    os.execve(command[0], command, {**os.environ, TOKEN_ENV: token, "PYTHONUNBUFFERED": "1"})


def parse_args(argv: list[str]) -> argparse.Namespace:
    """Arguments that `run` does not know are collected in `bridge_args` for
    lichess-bot; for the other commands they are an error."""
    parser = argparse.ArgumentParser(
        description=__doc__.split("\n\n")[0],
        epilog=f"Configuration: {CONFIG.relative_to(REPO)}",
    )
    commands = parser.add_subparsers(dest="command", required=True)

    setup = commands.add_parser("setup", help="fetch lichess-bot, install it, build Nega into it")
    setup.add_argument(
        "--engine",
        default="HEAD",
        metavar="REF",
        help=f"git revision of Nega to play with, or {build_engine.WORKTREE} (default: HEAD)",
    )
    setup.set_defaults(func=cmd_setup)

    check = commands.add_parser("check", help="play a whole game against a mocked lichess.org")
    check.add_argument("-v", "--verbose", action="store_true", help="show lichess-bot's log")
    check.set_defaults(func=cmd_check)

    run = commands.add_parser(
        "run",
        help="go online and play (needs a token)",
        epilog="Any other argument is passed to lichess-bot, e.g. -v, -u or --logfile FILE.",
    )
    run.set_defaults(func=cmd_run)

    args, unknown = parser.parse_known_args(argv)
    if unknown and args.command != "run":
        parser.error(f"unrecognized arguments: {' '.join(unknown)}")
    args.bridge_args = unknown
    return args


def main() -> None:
    args = parse_args(sys.argv[1:])
    args.func(args)


if __name__ == "__main__":
    main()
