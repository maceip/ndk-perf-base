#!/usr/bin/env python3
"""Rename the Android sample, including the JNI class and method descriptors."""

import argparse
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "app"
SOURCE = APP / "src"
RESERVED = set("""
abstract as assert boolean break byte case catch char class const continue default
do double else enum extends false final finally float for fun goto if implements
import in instanceof int interface is long native new null object package private
protected public return short static strictfp super switch synchronized this throw
throws transient true try typeof val var void volatile when while
""".split())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--name", required=True, help="App label and Gradle/CMake project name")
    parser.add_argument("--package", required=True, help="Namespace and application ID")
    parser.add_argument("--dry-run", action="store_true", help="List changes without writing files")
    args = parser.parse_args()
    name, package = args.name, args.package
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9 _.-]*", name) or name != name.strip():
        parser.error("Use a name starting with a letter or digit and containing letters, digits, spaces, _, . or -")
    parts = package.split(".")
    if len(parts) < 2 or any(
        not re.fullmatch(r"[a-z][a-z0-9_]*", part) or part in RESERVED for part in parts
    ):
        parser.error("Use a lowercase reverse-domain package without Java or Kotlin keywords")

    settings = ROOT / "settings.gradle.kts"
    gradle = APP / "build.gradle.kts"
    old_name = re.search(r'^rootProject.name = "([^"]+)"', settings.read_text(), re.M)[1]
    old = re.search(r'^    namespace = "([^"]+)"', gradle.read_text(), re.M)[1]
    old_path, new_path = old.replace(".", "/"), package.replace(".", "/")
    edits = {}
    moves = {}

    def replace(path, before, after):
        text = path.read_text(encoding="utf-8")
        if before not in text:
            parser.error(f"Expected {before!r} in {path.relative_to(ROOT)}. No files changed.")
        if before != after:
            edits[path] = text.replace(before, after)

    replace(settings, f'rootProject.name = "{old_name}"', f'rootProject.name = "{name}"')
    replace(SOURCE / "main/cpp/CMakeLists.txt", f'project("{old_name}"', f'project("{name}"')
    replace(SOURCE / "main/res/values/strings.xml", f' name="app_name">{old_name}<', f' name="app_name">{name}<')
    replace(gradle, f'"{old}"', f'"{package}"')
    replace(SOURCE / "main/cpp/app.cpp", f"{old_path}/DigitCanvas", f"{new_path}/DigitCanvas")
    replace(SOURCE / "main/res/layout/activity_main.xml", f"{old}.DrawingView", f"{package}.DrawingView")

    # Preflight all destinations before changing any source. Moving files individually
    # also supports adding or dropping a package component.
    for variant in ("main", "test", "androidTest"):
        root = SOURCE / variant / "java"
        files = list((root / old_path).glob("*.kt"))
        if not files:
            parser.error(f"No Kotlin sources under {root / old_path}")
        for path in files:
            replace(path, old, package)
            target = root / new_path / path.name
            if target != path:
                if target.exists():
                    parser.error(f"Refusing to overwrite {target}")
                moves[path] = target

    for path, text in edits.items():
        target = moves.get(path, path)
        print(target.relative_to(ROOT))
        if not args.dry_run:
            path.write_text(text, encoding="utf-8")
            if target != path:
                target.parent.mkdir(parents=True, exist_ok=True)
                path.rename(target)


if __name__ == "__main__":
    main()
