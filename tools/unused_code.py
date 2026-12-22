#!/usr/bin/env python3
"""List the functions that the linker drops from the firmware.

Each function of the firmware is in a section of its own. The linker removes
the sections that no code needs, and the map of the link lists them under
"Discarded input sections". A function in that list is dead code in the
firmware: no caller and no callback. A host test can still use it.

Run the commands from the root of the repository, after `idf.py build`:

    python3 tools/unused_code.py build/scribe.map
    python3 tools/unused_code.py build/scribe.map --component scribe_ui
    python3 tools/unused_code.py build/scribe.map --name moveCursorPageSelect
    python3 tools/unused_code.py build/scribe.map --output /tmp/unused

The simulator has its own map: `build-wokwi/scribe.map`. A function that one
configuration drops and the other keeps is code for the simulator.

Without an option, the command prints one line per component, the component
with the most bytes first. `--component` prints the functions of one
component, by object and by size. `--name` prints each function that contains
the text, with its component. `--output` writes one file per component to the
folder, in the format of `--component`.

The C++ compiler puts the functions of its library in each object that uses
them, and the linker keeps one copy. Those copies (`std::`, `fmt::`, and so
on) are not in the lists.

The names come from `c++filt`. Without that program, the command prints the
mangled names.

Exit status: 0 for a list, 1 when the map has no discarded sections or the
option selects nothing, 2 for a wrong command.
"""

import argparse
import collections
import os
import re
import shutil
import subprocess
import sys

# A section of the map on one line: name, address, size, and file.
ON_ONE_LINE = re.compile(r"^(?P<name>\.\S+)\s+0x[0-9a-f]+\s+0x(?P<size>[0-9a-f]+)\s+(?P<path>.+)$")
# The name of a section on one line. The next line has the address, the size, and the file.
NAME_ONLY = re.compile(r"^(?P<name>\.\S+)$")
# The address, the size, and the file of a section of two lines.
ADDRESS_SIZE_FILE = re.compile(r"^0x[0-9a-f]+\s+0x(?P<size>[0-9a-f]+)\s+(?P<path>.+)$")
# A file of the map with a component of ESP-IDF: `esp-idf/`, the component, then its library,
# its CMake folder, or nothing, then the object. The forms are
# `esp-idf/scribe_ui/libscribe_ui.a(screen_ai.cpp.obj)`,
# `esp-idf/mbedtls/mbedtls/library/libmbedcrypto.a(aria.c.obj)`,
# `esp-idf/main/(app_main.cpp.obj)`, `esp-idf/main/app_main.cpp.obj`, and
# `esp-idf/main/CMakeFiles/__idf_main.dir/app_main.cpp.obj`.
COMPONENT_PATH = re.compile(r"esp-idf/(?P<component>[^/\\]+)/(?:.*[/\\])?(?:lib[^/\\()]*\.a)?"
                            r"\(?(?P<object>[^/\\()]+\.(?:obj|o))\)?$")
# A library of the toolchain outside `esp-idf/`. The component is the name of the library:
# `.../no-rtti/libstdc++.a(wlocale-inst.o)`.
TOOLCHAIN_PATH = re.compile(r"(?P<library>lib[^/\\()]+)\.a\((?P<object>[^/\\()]+\.(?:obj|o))\)$")


def split_path(path):
    """Give `(component, object)` of a file of the map, or `None` for a file without a library."""
    component = COMPONENT_PATH.search(path)
    if component:
        return component.group("component"), component.group("object")
    toolchain = TOOLCHAIN_PATH.search(path)
    if toolchain:
        return toolchain.group("library"), toolchain.group("object")
    return None

# The functions that the compiler copies into each object that uses them. The name of the
# function itself starts with one of these, mangled or not.
COPIES = ("std::", "__gnu_cxx", "fmt::", "__cxxabiv1", "nlohmann", "operator_new", "operator_delete",
          "_GLOBAL__", "__cxx_global_var_init", "__static_initialization_and_destruction", "_ZNSt", "_ZNKSt",
          "_ZN9__gnu_cxx", "_ZN3fmt", "_ZSt", "_ZN10__cxxabiv1", "_ZN6nlohmann", "_Znw", "_Zna", "_Zdl",
          "_Zda", "_ZTS", "_ZTI")


def parameter_list_start(name):
    """The position of the parenthesis of the parameter list: the opening parenthesis of the
    last pair. The return type can have parentheses too (`decltype (...)`, `void (*)(int)`)."""
    depth = 0
    for position in range(len(name) - 1, -1, -1):
        character = name[position]
        if character == ")":
            depth += 1
        elif character == "(":
            depth -= 1
            if depth == 0:
                return position
    return -1


def is_copy(name):
    """True for a copy of the C++ library. The readable name has the return type first, thus
    the name of the function is the last word before the parameter list. The spaces inside
    the angle brackets of a template are not separators."""
    start_of_parameters = parameter_list_start(name)
    before_parameters = name[:start_of_parameters] if start_of_parameters >= 0 else name
    before_parameters = before_parameters.replace("operator new", "operator_new")
    before_parameters = before_parameters.replace("operator delete", "operator_delete")
    words = []
    start = 0
    depth = 0
    for position, character in enumerate(before_parameters):
        if character == "<":
            depth += 1
        elif character == ">":
            depth = max(0, depth - 1)
        elif character.isspace() and depth == 0:
            words.append(before_parameters[start:position])
            start = position + 1
    words.append(before_parameters[start:])
    return words[-1].startswith(COPIES)


class Function:
    """A function of the firmware that the linker drops."""

    def __init__(self, size, name, component, object_name):
        self.size = size
        self.name = name
        self.component = component
        self.object_name = object_name


def discarded_sections(map_text):
    """Yield `(size, section, path)` for each section under "Discarded input sections"."""
    start = map_text.find("Discarded input sections")
    if start < 0:
        return
    end = map_text.find("\nMemory Configuration", start)
    pending = None
    for line in map_text[start:end if end >= 0 else None].splitlines()[1:]:
        text = line.strip()
        one_line = ON_ONE_LINE.match(text)
        if one_line:
            yield int(one_line.group("size"), 16), one_line.group("name"), one_line.group("path")
            pending = None
            continue
        if NAME_ONLY.match(text):
            pending = text
            continue
        two_lines = ADDRESS_SIZE_FILE.match(text)
        if two_lines and pending:
            yield int(two_lines.group("size"), 16), pending, two_lines.group("path")
        pending = None


def demangle(names):
    """Give each mangled name its readable name. Without `c++filt`, the names do not change."""
    names = list(names)
    filt = shutil.which("c++filt")
    if not filt or not names:
        return names
    result = subprocess.run([filt], input="\n".join(names), capture_output=True, text=True, check=False)
    readable = result.stdout.splitlines()
    return readable if len(readable) == len(names) else names


def discarded_functions(map_text):
    """The functions that the linker drops, without the copies of the C++ library."""
    sections = [s for s in discarded_sections(map_text) if s[0] > 0 and s[1].startswith(".text.")]
    names = demangle([section[1][len(".text."):] for section in sections])
    functions = []
    for (size, _, path), name in zip(sections, names):
        if is_copy(name):
            continue
        library = split_path(path.strip())
        if not library:
            continue
        functions.append(Function(size, name, library[0], library[1]))
    return functions


def format_component(component, functions):
    """The lines of one component: the total, then the functions by object and by size."""
    lines = ["%s: %d functions, %d bytes" % (component, len(functions), sum(f.size for f in functions))]
    by_object = collections.defaultdict(list)
    for function in functions:
        by_object[function.object_name].append(function)
    for object_name in sorted(by_object):
        lines.append(object_name)
        for function in sorted(by_object[object_name], key=lambda f: (-f.size, f.name)):
            lines.append("%6d %s" % (function.size, function.name))
    return lines


def parse_args(argv):
    parser = argparse.ArgumentParser(description="List the functions that the linker drops from the firmware.")
    parser.add_argument("map", help="the map of the link, for example build/scribe.map")
    parser.add_argument("--component", help="print the functions of this component")
    parser.add_argument("--name", help="print each function that contains this text")
    parser.add_argument("--output", help="write one file per component to this folder")
    return parser.parse_args(argv)


def main(argv=None):
    args = parse_args(sys.argv[1:] if argv is None else argv)
    try:
        with open(args.map, errors="replace") as source:
            map_text = source.read()
    except OSError as error:
        print("Cannot read the map: %s" % error, file=sys.stderr)
        return 2
    functions = discarded_functions(map_text)
    if not functions:
        print("The map has no discarded function: %s" % args.map, file=sys.stderr)
        return 1
    by_component = collections.defaultdict(list)
    for function in functions:
        by_component[function.component].append(function)

    if args.component:
        chosen = by_component.get(args.component)
        if not chosen:
            print("The component is not in the map: %s" % args.component, file=sys.stderr)
            return 1
        print("\n".join(format_component(args.component, chosen)))
    elif args.name:
        lines = ["%6d %-24s %s: %s" % (f.size, f.component, f.object_name, f.name)
                 for f in functions if args.name in f.name]
        if not lines:
            print("No dropped function contains the text: %s" % args.name, file=sys.stderr)
            return 1
        print("\n".join(lines))
    elif args.output:
        os.makedirs(args.output, exist_ok=True)
        for component in by_component:
            path = os.path.join(args.output, component + ".txt")
            with open(path, "w") as target:
                target.write("\n".join(format_component(component, by_component[component])) + "\n")
        print("%d components in %s" % (len(by_component), args.output))
    else:
        order = sorted(by_component, key=lambda c: (-sum(f.size for f in by_component[c]), c))
        for component in order:
            print("%7d bytes %5d functions  %s" % (
                sum(f.size for f in by_component[component]), len(by_component[component]), component))
    return 0


if __name__ == "__main__":
    sys.exit(main())
