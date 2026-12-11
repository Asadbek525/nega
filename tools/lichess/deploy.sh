#!/usr/bin/env bash
# Deploys NegaBot to a Linux x86-64 server as a systemd user unit.
#
#   DEPLOY_HOST=user@server tools/lichess/deploy.sh [git-revision]
#
# Nothing is compiled or installed on the server; it needs only Python 3.11+,
# rsync and systemd (with lingering enabled, so the unit runs without a login).
# The engine is the static Linux binary that CI built for the revision
# (default: HEAD), lichess-bot is the pinned checkout from the local cache, and
# its Python dependencies are downloaded here for the server's Python version.
# All of it is copied to ~/nega-bot. The token stays on the server, in
# ~/nega-bot/.env (LICHESS_BOT_TOKEN=..., chmod 600), which is created by hand.
#
# A restart waits for the game in progress to finish, so this can take a while.
set -euo pipefail
HOST="${DEPLOY_HOST:?set DEPLOY_HOST=user@server}"
REF="${1:-HEAD}"
ARTIFACT=nega-linux-x86-64-v2

cd "$(dirname "$0")/../.."
SHA="$(git rev-parse --verify "$REF^{commit}")"
CACHE="${NEGA_CACHE:-$HOME/.cache/nega}"
BRIDGE="$CACHE/lichess-bot"

# The bot's settings travel with the engine they were written for: an
# option the deployed engine does not know would stop it from starting. So
# the working tree must agree with the revision, and the files that go to
# the server are taken from the revision, not from the working tree (which
# may change while this script waits for a game to finish).
if ! git diff --quiet "$SHA" -- tools/lichess/config.yml tools/lichess/nega-bot.service; then
  echo "tools/lichess/config.yml or nega-bot.service differ from ${SHA:0:7}:" \
    "commit or stash the changes, or deploy the revision they belong to. Nothing was changed." >&2
  exit 1
fi
SETTINGS="$(mktemp -d)"
trap 'rm -rf "$SETTINGS"' EXIT
git show "$SHA:tools/lichess/config.yml" > "$SETTINGS/config.yml"
git show "$SHA:tools/lichess/nega-bot.service" > "$SETTINGS/nega-bot.service"

# The same revision must pass the offline end-to-end check before it goes online.
python3 tools/lichess_bot.py setup --engine "$SHA" >/dev/null
python3 tools/lichess_bot.py check

BINARY="$CACHE/linux-engines/$SHA/nega"
if [ ! -f "$BINARY" ]; then
  RUN="$(gh run list --workflow ci.yml --commit "$SHA" --status success --limit 1 \
    --json databaseId --jq '.[0].databaseId // empty')"
  if [ -z "$RUN" ]; then
    echo "No successful CI run for ${SHA:0:7} yet: push it and wait for CI. Nothing was changed." >&2
    exit 1
  fi
  gh run download "$RUN" --name "$ARTIFACT" --dir "$(dirname "$BINARY")"
fi
chmod +x "$BINARY"

PYVER="$(ssh "$HOST" 'python3 -c "import sys; print(\"%d.%d\" % sys.version_info[:2])"')"
if [ "$(printf '%s\n' 3.11 "$PYVER" | sort -V | head -1)" != 3.11 ]; then
  echo "Server Python is $PYVER, lichess-bot needs 3.11+. Nothing was changed." >&2
  exit 1
fi
SITE="$BRIDGE/site-packages-linux-py$PYVER"
"$BRIDGE/venv/bin/python" -m pip install --quiet --disable-pip-version-check --upgrade \
  --target "$SITE" --platform manylinux2014_x86_64 --python-version "$PYVER" \
  --implementation cp --only-binary=:all: -r "$BRIDGE/src/requirements.txt"

ssh "$HOST" 'mkdir -p ~/nega-bot/lichess-bot/engines ~/.config/systemd/user'
rsync -a --delete --exclude .git --exclude __pycache__ --exclude .pytest_cache \
  --exclude /engines/nega --exclude /game_records --exclude /lichess_bot_auto_logs \
  "$BRIDGE/src/" "$HOST":nega-bot/lichess-bot/
rsync -a --delete --exclude __pycache__ "$SITE/" "$HOST":nega-bot/site-packages/
scp -q "$SETTINGS/config.yml" "$HOST":nega-bot/config.yml
scp -q "$SETTINGS/nega-bot.service" "$HOST":.config/systemd/user/
scp -q "$BINARY" "$HOST":nega-bot/lichess-bot/engines/nega.new

ssh "$HOST" "echo ${SHA} > ~/nega-bot/REVISION"
ssh "$HOST" 'set -e
  if [ ! -f ~/nega-bot/.env ]; then
    echo "Create ~/nega-bot/.env with LICHESS_BOT_TOKEN=... (chmod 600), then run this again." >&2
    exit 1
  fi
  systemctl --user daemon-reload
  systemctl --user stop nega-bot   # waits for the game in progress
  mv ~/nega-bot/lichess-bot/engines/nega.new ~/nega-bot/lichess-bot/engines/nega
  systemctl --user enable --now nega-bot >/dev/null
  sleep 8
  systemctl --user is-active nega-bot
  journalctl --user -u nega-bot -n 8 --no-pager -o cat'
