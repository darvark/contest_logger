#!/usr/bin/env python3
"""Prepare versioned release files in the current Git checkout."""

import argparse
import datetime
import re
import subprocess
import sys
from pathlib import Path


VERSION = re.compile(r"(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\Z")
PROJECT = re.compile(
    r"(?ms)(^project\(ContestLogger\s+VERSION\s+)"
    r"([0-9]+\.[0-9]+\.[0-9]+)(\s)"
)
HEADER = "# Changelog\n"
UNRELEASED = re.compile(r"(?m)^## \[Unreleased\][ \t]*\n")
NEXT_RELEASE = re.compile(r"(?m)^## ")


def version_tuple(value):
    match = VERSION.fullmatch(value)
    if not match:
        raise ValueError(f"Invalid release version: {value!r}; expected X.Y.Z")
    return tuple(int(part) for part in match.groups())


def git(*args):
    return subprocess.check_output(["git", *args], text=True).strip()


def prepare(version, notes_path):
    requested = version_tuple(version)
    cmake_path = Path("CMakeLists.txt")
    cmake = cmake_path.read_text(encoding="utf-8")
    matches = list(PROJECT.finditer(cmake))
    if len(matches) != 1:
        raise ValueError("Expected exactly one ContestLogger project version")
    if requested <= version_tuple(matches[0].group(2)):
        raise ValueError("Release version must be newer than the CMake version")

    tags = [tag for tag in git("tag", "--list").splitlines() if VERSION.fullmatch(tag)]
    previous = max(tags, key=version_tuple) if tags else None
    if previous:
        if requested <= version_tuple(previous):
            raise ValueError(f"Release version must be newer than tag {previous}")
        subprocess.run(["git", "merge-base", "--is-ancestor", previous, "HEAD"], check=True)
    commits = git("log", "--format=- %s (%h)", f"{previous}..HEAD" if previous else "HEAD")
    if not commits:
        raise ValueError("No commits since the previous release")

    changelog_path = Path("CHANGELOG.md")
    changelog = changelog_path.read_text(encoding="utf-8")
    if not changelog.startswith(HEADER):
        raise ValueError("CHANGELOG.md must start with '# Changelog'")
    unreleased = list(UNRELEASED.finditer(changelog))
    if len(unreleased) > 1:
        raise ValueError("CHANGELOG.md contains multiple Unreleased sections")
    summary = ""
    if unreleased:
        start = unreleased[0]
        next_release = NEXT_RELEASE.search(changelog, start.end())
        end = next_release.start() if next_release else len(changelog)
        summary = changelog[start.end():end].strip()
    date = datetime.datetime.now(datetime.timezone.utc).date().isoformat()
    details = f"{summary}\n\n### Commits\n\n" if summary else ""
    notes = (
        f"## {version} - {date}\n\n{details}{commits}\n\n"
        "Linux packages use the distribution's Hamlib. Ubuntu 24.04 and "
        "Debian 13 may provide versions with a use-after-free; install Hamlib "
        "4.6.3 or newer, or a distribution-patched version.\n"
    )
    updated_cmake = PROJECT.sub(
        lambda match: match.group(1) + version + match.group(3), cmake, count=1
    )
    cmake_path.write_text(updated_cmake, encoding="utf-8")
    if unreleased:
        updated_changelog = (
            changelog[:start.start()] + "## [Unreleased]\n\n"
            + notes + "\n" + changelog[end:]
        )
    else:
        updated_changelog = HEADER + "\n" + notes + changelog[len(HEADER):]
    changelog_path.write_text(updated_changelog, encoding="utf-8")
    Path(notes_path).write_text(notes, encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("version")
    parser.add_argument("--notes", required=True)
    args = parser.parse_args()
    try:
        prepare(args.version, args.notes)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"Release preparation failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
