#!/usr/bin/env python3
"""Build the Nega engine at any git revision and cache the binary.

    python3 tools/build_engine.py v0.2.0     # a tag, branch or commit
    python3 tools/build_engine.py WORKTREE   # the working tree, uncommitted edits included

Committed revisions are exported with `git archive` into a temporary
directory (the working tree is never touched), built in Release mode and
cached by commit hash, so comparing against an old version only costs a
build the first time. WORKTREE is rebuilt incrementally every time.

The cache lives in $NEGA_CACHE, or ~/.cache/nega if that is not set.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
from dataclasses import dataclass
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
WORKTREE = "WORKTREE"


@dataclass(frozen=True)
class EngineBuild:
    ref: str  # what the user asked for
    sha: str | None  # resolved commit, None for WORKTREE
    path: Path  # the binary

    @property
    def label(self) -> str:
        """Short human-readable name, e.g. 'v0.2.0' or 'HEAD@1a2b3c4'."""
        if self.sha is None:
            return WORKTREE
        short = self.sha[:7]
        return self.ref if self.ref.startswith(short) else f"{self.ref}@{short}"


def cache_dir() -> Path:
    return Path(os.environ.get("NEGA_CACHE", Path.home() / ".cache" / "nega"))


def worktree_build_dir(repo: Path = REPO) -> Path:
    """Where WORKTREE is built. One directory per checkout: CMake refuses to
    reuse a build directory that was configured from another source path."""
    tag = hashlib.sha256(str(repo).encode()).hexdigest()[:12]
    return cache_dir() / "worktree-builds" / tag


def _git(*args: str) -> str:
    return subprocess.run(
        ["git", "-C", str(REPO), *args], check=True, capture_output=True, text=True
    ).stdout.strip()


def resolve(ref: str) -> str:
    try:
        return _git("rev-parse", "--verify", f"{ref}^{{commit}}")
    except subprocess.CalledProcessError:
        sys.exit(f"error: '{ref}' is not a git revision")


def _cmake_build(source: Path, build: Path, quiet: bool) -> Path:
    out = subprocess.DEVNULL if quiet else None
    subprocess.run(
        ["cmake", "-S", str(source), "-B", str(build), "-DCMAKE_BUILD_TYPE=Release"],
        check=True,
        stdout=out,
    )
    jobs = str(os.cpu_count() or 4)
    subprocess.run(
        ["cmake", "--build", str(build), "--target", "nega", "-j", jobs], check=True, stdout=out
    )
    return build / "nega"


def build(ref: str, quiet: bool = True) -> EngineBuild:
    """Returns the path of a Release binary for `ref`, building it if needed."""
    if ref == WORKTREE:
        binary = _cmake_build(REPO / "engine", worktree_build_dir(), quiet)
        return EngineBuild(ref, None, binary)

    sha = resolve(ref)
    target = cache_dir() / "engines" / sha / "nega"
    if target.exists():
        return EngineBuild(ref, sha, target)

    if not quiet:
        print(f"building {ref} ({sha[:7]}) ...", file=sys.stderr)
    with tempfile.TemporaryDirectory(prefix="nega-build-") as tmp:
        tmp_path = Path(tmp)
        archive = tmp_path / "src.tar"
        subprocess.run(
            ["git", "-C", str(REPO), "archive", "--format=tar", "-o", str(archive), sha, "engine"],
            check=True,
        )
        with tarfile.open(archive) as tar:
            tar.extractall(tmp_path / "src", filter="data")
        binary = _cmake_build(tmp_path / "src" / "engine", tmp_path / "build", quiet)
        target.parent.mkdir(parents=True, exist_ok=True)
        partial = target.with_suffix(".partial")
        shutil.copy2(binary, partial)
        partial.replace(target)  # atomic: a crash never leaves a half-copied binary
    return EngineBuild(ref, sha, target)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("refs", nargs="+", help=f"git revisions, or {WORKTREE}")
    parser.add_argument("-v", "--verbose", action="store_true", help="show compiler output")
    args = parser.parse_args()
    for ref in args.refs:
        print(build(ref, quiet=not args.verbose).path)


if __name__ == "__main__":
    main()
