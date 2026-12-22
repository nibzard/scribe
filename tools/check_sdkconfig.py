#!/usr/bin/env python3
"""Compare `sdkconfig` with the files of `SDKCONFIG_DEFAULTS`.

ESP-IDF reads `sdkconfig.defaults` and the other files of `SDKCONFIG_DEFAULTS`
at each configuration, and `sdkconfig` after them. A value in an old
`sdkconfig` file wins over each change of the defaults: after `git pull`, a
build can use values that the repository does not have. The configuration of
this project runs this tool and stops when a value differs.

Run the commands from the root of the repository:

    python3 tools/check_sdkconfig.py
    python3 tools/check_sdkconfig.py build-wokwi/sdkconfig sdkconfig.defaults sdkconfig.wokwi

The first path is the `sdkconfig` file of the build. The other paths are the
files of the defaults, in their order: a value in a later file replaces a value
in an earlier file. Without arguments, the command reads `sdkconfig` and
`sdkconfig.defaults`. A file of the defaults that does not exist is not read:
ESP-IDF ignores it too.

For each value of the defaults, the command looks for the same value in
`sdkconfig`. A number is the same number in the decimal form and in the
hexadecimal form. A value that is off (`CONFIG_X=n`) agrees with a line
`# CONFIG_X is not set`.

A symbol that `sdkconfig` does not have is not a problem. ESP-IDF reads the
defaults at each configuration and gives their value to each new symbol. A
symbol can also be absent because a dependency is off: the simulator turns the
Bluetooth off, and its symbols for the Bluetooth are not in the file.

The configuration accepts a `sdkconfig` with other values when the environment
variable `SCRIBE_SKIP_SDKCONFIG_CHECK` has a value. Use it for a test with
menuconfig: the values of `menuconfig` are in `sdkconfig` only.

Exit status: 0 when each value agrees, 1 when a value differs, 2 for a wrong
command or a file that the tool could not read.
"""

import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# A value: `CONFIG_X=value`.
VALUE = re.compile(r"^\s*(CONFIG_[A-Za-z0-9_]+)=(.*)$")
# A value that is off: `# CONFIG_X is not set`.
NOT_SET = re.compile(r"^#\s*(CONFIG_[A-Za-z0-9_]+) is not set\s*$")


def read_values(path):
    """Return {name: raw value} from a configuration file."""
    with open(path, encoding="utf-8", errors="replace") as source:
        return read_values_text(source.read())


def read_values_text(text):
    """Return {name: raw value} from the text of a configuration file.

    A value `None` is a symbol that is off: `CONFIG_X=n`, `CONFIG_X=`, or a line
    `# CONFIG_X is not set`.
    """
    values = {}
    for line in text.splitlines():
        match = VALUE.match(line)
        if match:
            value = match.group(2).strip()
            values[match.group(1)] = value if value and value != "n" else None
        else:
            match = NOT_SET.match(line)
            if match:
                values[match.group(1)] = None
    return values


def number(text):
    """Return the number of a decimal or a hexadecimal value, or None."""
    try:
        return int(text, 16) if text.lower().startswith("0x") else int(text, 10)
    except ValueError:
        return None


def unquote(text):
    """Return the text without its quotes."""
    if len(text) >= 2 and text[0] == text[-1] and text[0] in "\"'":
        return text[1:-1]
    return text


def same_value(actual, expected):
    """Tell whether the value in `sdkconfig` is the value of the defaults."""
    if expected is None or actual is None or expected in ("y", "n", "m") or actual in ("y", "n", "m"):
        return actual == expected
    if unquote(actual) == unquote(expected):
        return True
    left = number(unquote(actual))
    right = number(unquote(expected))
    return left is not None and left == right


def line_of(name, value):
    """Return the line of a value as the files have it."""
    return f"# {name} is not set" if value is None else f"{name}={value}"


def differences(config, defaults):
    """Return the lines for the values of the defaults that are not in the configuration.

    `config` and `defaults` are {name: raw value} in the form of `read_values`. A
    symbol that the configuration does not have is not a difference.
    """
    lines = []
    for name, expected in defaults.items():
        if name not in config or same_value(config[name], expected):
            continue
        lines.append(f"  {line_of(name, config[name])} in sdkconfig, "
                     f"{line_of(name, expected)} in the defaults.")
    return lines


def check(sdkconfig, defaults_paths):
    """Return (the lines of the differences, the count of the values of the defaults).

    Raise OSError when `sdkconfig` or a file of the defaults does not exist.
    """
    config = read_values(sdkconfig)
    defaults = {}
    for path in defaults_paths:
        if path.startswith("#"):
            continue
        defaults.update(read_values(path))
    return differences(config, defaults), len(defaults)


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Compare sdkconfig with the files of SDKCONFIG_DEFAULTS.")
    parser.add_argument("paths", nargs="*",
                        help="sdkconfig and the files of the defaults (default: sdkconfig and "
                             "sdkconfig.defaults of the repository)")
    parser.add_argument("--quiet", "-q", action="store_true", help="print the differences only")
    args = parser.parse_args(argv)
    paths = args.paths or [os.path.join(ROOT, "sdkconfig"), os.path.join(ROOT, "sdkconfig.defaults")]
    try:
        lines, count = check(paths[0], paths[1:])
    except OSError as error:
        print(f"tools/check_sdkconfig.py could not read a file: {error}", file=sys.stderr)
        print("The command reads the sdkconfig file of the build and the files of the defaults.",
              file=sys.stderr)
        return 2
    if lines:
        print(f"{paths[0]} has {len(lines)} values that are not the values of the defaults "
              f"({', '.join(path for path in paths[1:] if not path.startswith('#'))}). An old "
              f"sdkconfig file wins over the defaults:")
        print("\n".join(lines))
        print("Delete sdkconfig and run the build again: the build makes the file from the "
              "defaults.")
        print("A value that you want to keep goes in sdkconfig.defaults. Put the line in the "
              "file, delete sdkconfig, and run the build again.")
        print("To build with the file as it is, set SCRIBE_SKIP_SDKCONFIG_CHECK to 1 for the "
              "command.")
        return 1
    if not args.quiet:
        print(f"sdkconfig agrees with the defaults ({count} values).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
