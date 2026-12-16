"""Print the bundled Markdown tutorial."""

import sys
from importlib.resources import files


def main() -> None:
    tutorial = files("notshapely").joinpath("tutorial.md")
    sys.stdout.buffer.write(tutorial.read_bytes())


if __name__ == "__main__":
    main()
