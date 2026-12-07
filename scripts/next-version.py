import re
import subprocess
from pathlib import Path


def parse_version(text):
    if not re.fullmatch(r"(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)", text):
        return None
    return tuple(map(int, text.split(".")))


def next_version(current, tags):
    version = parse_version(current)
    if version is None:
        raise ValueError("VERSION.txt must use MAJOR.MINOR.PATCH")
    published = (parse_version(tag[1:]) for tag in tags if tag.startswith("v"))
    newest_tag = max((tag for tag in published if tag is not None), default=version)
    major, minor, patch = max(version, newest_tag)
    if patch >= 9:
        return major, minor + 1, 0
    return major, minor, patch + 1


def main():
    root = Path(__file__).resolve().parents[1]
    current = (root / "VERSION.txt").read_text(encoding="utf-8").strip()
    tags = subprocess.check_output(
        ["git", "tag", "--list", "v*"], cwd=root, text=True
    ).splitlines()
    print(".".join(map(str, next_version(current, tags))))


if __name__ == "__main__":
    main()
