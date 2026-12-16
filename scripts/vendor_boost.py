"""Copy Boost.Geometry and its header dependencies from a modular Boost checkout."""

import argparse
import posixpath
import re
import shutil
import subprocess
from pathlib import Path

REVISION = "7b29ce9925907d4aa7c464f17207b49dd1c02d76"
# These modules construct include paths during preprocessing, sometimes based
# on the target compiler. A dependency trace from one machine misses them.
WHOLE = {
    "geometry",
    "config",
    "mpl",
    "preprocessor",
    "function_types",
    "numeric/conversion",
}
INCLUDE = re.compile(rb'^[ \t]*#[ \t]*include[ \t]*[<"]([^>"\n]+)[>"]', re.M)
MACRO = re.compile(rb'^[ \t]*#[ \t]*define[^\n]*[<"](boost/[\w./-]+)[>"]', re.M)


def git(path, *args):
    return subprocess.check_output(["git", "-C", path, *args], text=True).strip()


def collect(root):
    if git(root, "rev-parse", "HEAD") != REVISION:
        raise ValueError(f"Expected Boost checkout at {REVISION}")
    sources = {}
    todo = set()
    owners = {}
    revisions = {}
    for entry in git(root, "ls-tree", "-r", "HEAD", "libs").splitlines():
        mode, kind, sha, rel = entry.split(maxsplit=3)
        if kind != "commit":
            continue
        module = rel.removeprefix("libs/")
        directory = root / rel / "include"
        revisions[module] = sha
        for path in (directory / "boost").rglob("*"):
            if not path.is_file():
                continue
            header = path.relative_to(directory).as_posix()
            if header in sources:
                raise ValueError(f"Duplicate header {header}")
            sources[header] = path
            owners[header] = module
            if module in WHOLE or header.startswith(
                (
                    "boost/math/tools/detail/polynomial_horner",
                    "boost/math/tools/detail/rational_horner",
                )
            ):
                todo.add(header)
    needed = {}
    while todo:
        name = todo.pop()
        if name in needed:
            continue
        if name not in sources:
            raise ValueError(f"Missing {name}, check Boost submodules")
        needed[name] = sources[name]
        data = sources[name].read_bytes()
        for raw in INCLUDE.findall(data) + [
            h for h in MACRO.findall(data) if h.decode() in sources
        ]:
            h = raw.decode()
            if h.startswith("boost/"):
                todo.add(h)
            else:
                local = posixpath.normpath(posixpath.join(posixpath.dirname(name), h))
                if local in sources:
                    todo.add(local)
    modules = {owners[h] for h in needed}
    for module in modules | WHOLE:
        folder = root / "libs" / module
        if (
            module not in modules
            or git(folder, "rev-parse", "HEAD") != revisions[module]
            or git(folder, "status", "--porcelain", "--", "include")
        ):
            raise ValueError(f"Missing, modified or mismatched Boost module {module}")
    print(f"{len(needed)} headers from {len(modules)} Boost modules")
    return needed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument(
        "destination", type=Path, help="Include root for a fresh copy or verification"
    )
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    files = collect(args.source.resolve())
    dest = args.destination
    if args.check:
        current = {
            p.relative_to(dest).as_posix()
            for p in (dest / "boost").rglob("*")
            if p.is_file()
        }
        if current != files.keys():
            raise ValueError(
                f"Different header set: {sorted(current ^ files.keys())[:10]}"
            )
        for name, path in files.items():
            if (dest / name).read_bytes() != path.read_bytes():
                raise ValueError(f"Different content in {name}")
    else:
        (dest / "boost").mkdir(parents=True, exist_ok=False)
        for name, path in files.items():
            (dest / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, dest / name)


if __name__ == "__main__":
    main()
