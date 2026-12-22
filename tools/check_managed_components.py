#!/usr/bin/env python3
"""Check the managed components against their manifests and the local patches.

The repository tracks `managed_components/`. The registry gives each component
a manifest, `CHECKSUMS.json`: the SHA-256 of each file of the component. Four
files of two components have a local patch, `docs/patches/managed-components.patch`.
This tool compares each file of each component with the manifest and with the
table of the patches at the top of this file.

- The hash of a file is in its manifest: the file is as the registry has it.
- The hash of a file is in the table: the file is as the patch made it.
- Each other file is a problem. Three causes are possible: an edit without a
  patch, an update of a component that changed a patched file, and a restore of
  a component without the patch.

The component manager restores a component without the patch. The repository
has the patched files, thus `git restore managed_components/<component>` puts
them back. A tree without git applies the patch to that component, from the
root of the tree:

    git apply --include='managed_components/<component>/*' --ignore-whitespace docs/patches/managed-components.patch

The complete patch refuses to apply when one of the two components has the
patch already. `DOCS.MD` section 3.14 has the procedure after an update of a
component.

To make the patch again after a change of a patched file, `DOCS.MD` section 3.14
has the commands. In short: `a` holds the two components as the registry has
them and `b` holds them with the patch, then:

    git diff --no-index --no-prefix a/managed_components b/managed_components

Put the new SHA-256 of the file in the table below.

A file of a manifest that is not in the checkout is not a problem. The rules of
`.gitignore` keep some files out of the repository, and the firmware builds
without them.

The tool also compares `.component_hash` of each component with
`dependencies.lock`. A different hash means that the folder has another version
than the lock.

Run the commands from the root of the repository:

    python3 tools/check_managed_components.py
    python3 tools/check_managed_components.py --dir managed_components --lock dependencies.lock

A checkout on Windows can have CRLF line ends. The tool hashes a file again
after the change of CRLF to LF.

Exit status: 0 when each file agrees, 1 when a file does not agree, 2 for a
wrong command or a file that the tool could not read.
"""

import argparse
import hashlib
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PATCH = "docs/patches/managed-components.patch"
TOOL = "tools/check_managed_components.py"
DOCS = "DOCS.MD section 3.14"


def restore(component):
    """Return the command that puts the files of a component back from git."""
    return f"git restore managed_components/{component}"


def apply_patch(component):
    """Return the command that applies the patch to one component.

    The pattern of `--include` has the folder of the components: the patch has
    the paths from the root of the repository.
    """
    return ("git apply --include='managed_components/" + component + "/*' --ignore-whitespace "
            + PATCH)


RESTORE = ("Run `idf.py reconfigure`: the component manager restores the component. When the "
           "configuration then stops on the patch, run `git restore managed_components/<component>`.")

# The files that the patch changes. The key is the path from `managed_components/`.
# The value is the SHA-256 of the file with the patch. The test of this tool proves
# that the patch and the two tables agree.
PATCHED_FILES = {
    # `handle()` gives the bus of the driver to the display and to the touch panel.
    "espp__i2c/include/i2c_master.hpp":
        "40c2a2d25b4ef9195d1cddfc9901081803b593842d20a7e49af055a0e3d7ad9a",
    # `lcd_io_handle()` and `lcd_panel_handle()` give the panel to esp_lvgl_port.
    "espp__m5stack-tab5/include/m5stack-tab5.hpp":
        "6999f9dad50fe02fc2148d5ad961b373dfee472ffeee94954c433c4f35463cb8",
    # The clock of the display is 73 MHz for the panel ST7123.
    "espp__m5stack-tab5/src/video.cpp":
        "182986f945ba897af6511d17ee1edc419bf108dba05ab792767b45d2a7893159",
}

# The files that the patch adds.
NEW_FILES = {
    # The interface of the old driver of espp on the new driver of ESP-IDF.
    "espp__m5stack-tab5/include/i2c_compat.hpp":
        "006171144f213f5eb7fe7784837f1dd6f5d73ac70065f16d550781dd18117c46",
}

# The files that the component manager writes in each component.
MANAGER_FILES = ("CHECKSUMS.json", ".component_hash")

# A line with the name of a component in `dependencies.lock`: two spaces, the name, a colon.
LOCK_NAME = re.compile(r"^  (\S.*):\s*$")
# The hash of the component in the lock: four spaces.
LOCK_HASH = re.compile(r"^    component_hash: (\S+)\s*$")
# The type of the source in the lock: six spaces. The registry is `service`.
LOCK_TYPE = re.compile(r"^      type: (\S+)\s*$")

MISSING = object()


class Report:
    """The counts and the problems of one run."""

    def __init__(self):
        self.components = 0
        self.clean = 0
        self.patched = 0
        self.absent = 0
        self.locked = 0
        self.problems = []


def hashes_of(path):
    """Return the SHA-256 of the file, and the SHA-256 after CRLF becomes LF.

    The second value is None when the file has no CRLF.
    """
    with open(path, "rb") as source:
        data = source.read()
    raw = hashlib.sha256(data).hexdigest()
    if b"\r\n" not in data:
        return raw, None
    return raw, hashlib.sha256(data.replace(b"\r\n", b"\n")).hexdigest()


def manifest_of(component_dir):
    """Return {path: hash} from `CHECKSUMS.json`, or None without the file."""
    path = os.path.join(component_dir, "CHECKSUMS.json")
    if not os.path.isfile(path):
        return None
    with open(path, encoding="utf-8") as source:
        document = json.load(source)
    return {entry["path"]: entry["hash"] for entry in document.get("files", [])}


def lock_hashes(path):
    """Return {namespace/name: hash} for the components of the registry in the lock.

    The lock is YAML. This parser reads three lines of each entry and needs no
    module. `idf` is not an entry of the registry.
    """
    hashes = {}
    name = None
    digest = None
    with open(path, encoding="utf-8") as source:
        for line in source:
            line = line.rstrip("\r\n")
            match = LOCK_NAME.match(line)
            if match:
                name = match.group(1)
                digest = None
            elif name:
                hash_match = LOCK_HASH.match(line)
                type_match = LOCK_TYPE.match(line)
                if hash_match:
                    digest = hash_match.group(1)
                elif type_match and type_match.group(1) == "service" and digest:
                    hashes[name] = digest
                    name = None
    return hashes


def check(managed_dir, lock=None, patched=PATCHED_FILES, new_files=NEW_FILES):
    """Compare each file of `managed_dir` with the manifests and the tables.

    `lock` is {namespace/name: hash} from `dependencies.lock`, or None for no
    comparison with the lock. `patched` and `new_files` are {component/path: hash}.
    Return a Report.
    """
    table = dict(patched)
    table.update(new_files)
    report = Report()
    entries = {name.replace("/", "__"): (name, digest) for name, digest in (lock or {}).items()}
    for name in sorted(os.listdir(managed_dir)):
        component_dir = os.path.join(managed_dir, name)
        if not os.path.isdir(component_dir):
            report.problems.append(f"{name} is a file. The folder holds the components only.")
            continue
        report.components += 1
        check_component(name, component_dir, report, table)
        entry = entries.pop(name, MISSING)
        if entry is not MISSING:
            check_lock(name, component_dir, entry, report)
        elif lock is not None:
            report.problems.append(f"{name}: the folder is not in dependencies.lock. The project "
                                   "does not need the component. Remove the folder.")
    for name, (lock_name, _) in sorted(entries.items()):
        report.problems.append(f"{name}: dependencies.lock has {lock_name}, but the folder has no "
                               f"such component. {RESTORE}")
    for key in sorted(table):
        component = key.split("/", 1)[0]
        if not os.path.isdir(os.path.join(managed_dir, component)):
            report.problems.append(f"{key}: the component is not in the folder of the components. "
                                   f"The table of {TOOL} follows dependencies.lock. Update the "
                                   f"table.")
    return report


def check_component(name, component_dir, report, table):
    """Compare the files of one component with its manifest and with the table."""
    registry = manifest_of(component_dir)
    if registry is None:
        # Without the manifest, the tool cannot tell the files of the registry. It reports the
        # manifest and checks the files of the patch only.
        report.problems.append(f"{name} has no CHECKSUMS.json. It is not a component of the "
                               "registry.")
        registry = {}
    seen = set()
    for folder, dirs, files in os.walk(component_dir):
        dirs.sort()
        for file in sorted(files):
            path = os.path.join(folder, file)
            relative = os.path.relpath(path, component_dir).replace(os.sep, "/")
            if relative in MANAGER_FILES:
                continue
            seen.add(relative)
            key = name + "/" + relative
            if key not in table:
                if relative in registry:
                    registry_hash = registry[relative]
                    raw, lf = hashes_of(path)
                    if not same(raw, lf, registry_hash):
                        report.problems.append(difference(key, raw, None))
                    else:
                        report.clean += 1
                elif registry:
                    # `git restore` does not remove a file that git does not track.
                    report.problems.append(f"{key}: the file is not in CHECKSUMS.json and not in "
                                           f"the table of {TOOL}. Neither the registry nor the "
                                           f"patch has it. Remove the file.")
                continue
            raw, lf = hashes_of(path)
            table_hash = table[key]
            registry_hash = registry.get(relative)
            if same(raw, lf, registry_hash):
                report.problems.append(not_applied(key))
            elif same(raw, lf, table_hash):
                report.patched += 1
            else:
                report.problems.append(difference(key, raw, table_hash))
    for relative in sorted(registry):
        if relative in seen or relative in MANAGER_FILES:
            continue
        if name + "/" + relative in table:
            report.problems.append(missing(f"{name}/{relative}"))
        else:
            report.absent += 1
    for key in sorted(table):
        component, relative = key.split("/", 1)
        if component == name and relative not in seen and relative not in registry:
            report.problems.append(missing(key))


def not_applied(key):
    """Return the line for a file of the patch that is as the registry has it."""
    component = key.split("/", 1)[0]
    return (f"{key}: the patch is not applied. The file is as the registry has it. Restore the "
            f"folder of the component from git: `{restore(component)}`.")


def missing(key):
    """Return the line for a file of the patch that is not in the checkout."""
    component = key.split("/", 1)[0]
    return (f"{key}: the file of the patch is missing. Restore the folder of the component from "
            f"git: `{restore(component)}`.")


def same(raw, lf, expected):
    """Tell whether one of the two hashes of a file is the expected hash."""
    return expected is not None and expected in (raw, lf)


def difference(key, raw, table_hash):
    """Return the line for a file that agrees with neither the manifest nor the table."""
    if table_hash:
        return (f"{key}: the file is not as the patch made it. sha256: {raw}. An update of the "
                f"component or an edit changed it. Compare the file with {PATCH}, then change "
                f"the patch and the table of {TOOL}.")
    return (f"{key}: the file differs from CHECKSUMS.json. Put the change in {PATCH} and in "
            f"the table of {TOOL}, or restore the folder with git.")


def check_lock(name, component_dir, entry, report):
    """Compare `.component_hash` of one component with the lock."""
    lock_name, lock_hash = entry
    path = os.path.join(component_dir, ".component_hash")
    if not os.path.isfile(path):
        # The component manager does not write this file again. ESP-IDF stops the configuration
        # on the missing file before this tool runs. Thus a user sees this line from the tool
        # by hand only.
        report.problems.append(f"{name} has no .component_hash. The component manager does not "
                               f"write the file again. Restore the folder of the component from "
                               f"git: `{restore(name)}`.")
        return
    with open(path, encoding="utf-8") as source:
        digest = source.read().strip()
    if digest == lock_hash:
        report.locked += 1
    else:
        report.problems.append(f"{name}: .component_hash is {digest}, but dependencies.lock has "
                               f"{lock_hash} for {lock_name}. The folder has another version than "
                               f"the lock. {RESTORE}")


def count(number, thing):
    """Return `number` and `thing` in the singular or the plural: `1 file`, `2 files`."""
    return f"{number} {thing}" + ("" if number == 1 else "s")


def summary(report, with_lock):
    """Return the line with the counts."""
    have = "has" if report.patched == 1 else "have"
    line = (f"{count(report.components, 'component')}: {report.clean} files are as the registry "
            f"has them, {count(report.patched, 'file')} {have} the local patch, and "
            f"{report.absent} files of the manifests are not in the checkout.")
    if with_lock:
        line += f" {count(report.locked, 'component')} agree{'s' if report.locked == 1 else ''} "
        line += "with dependencies.lock."
    return line


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Check the managed components against their manifests and the local patches.")
    parser.add_argument("--dir", default=os.path.join(ROOT, "managed_components"),
                        help="the folder with the components (default: managed_components of the "
                             "repository)")
    parser.add_argument("--lock", default=None,
                        help="dependencies.lock (default: the file next to the folder)")
    parser.add_argument("--no-lock", action="store_true",
                        help="do not compare the components with dependencies.lock")
    parser.add_argument("--quiet", "-q", action="store_true",
                        help="print the problems and no count")
    args = parser.parse_args(argv)
    if not os.path.isdir(args.dir):
        print(f"{args.dir} is not a folder. Run the command from the root of the repository.",
              file=sys.stderr)
        return 2
    lock = None
    lock_path = args.lock or os.path.join(os.path.dirname(os.path.abspath(args.dir)),
                                          "dependencies.lock")
    try:
        if not args.no_lock and os.path.isfile(lock_path):
            lock = lock_hashes(lock_path)
        report = check(args.dir, lock)
    except (OSError, ValueError, KeyError, TypeError) as error:
        print(f"{TOOL} could not read the components: {error}", file=sys.stderr)
        return 2
    for problem in report.problems:
        print(problem)
    if not args.quiet or not report.problems:
        print(summary(report, lock is not None))
    if report.problems:
        print(f"PROBLEM: {count(len(report.problems), 'problem')} in {args.dir}. See {DOCS} and "
              f"{PATCH}.")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
