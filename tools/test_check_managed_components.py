#!/usr/bin/env python3
"""The tests of `tools/check_managed_components.py`.

Most tests build small components in a temporary folder: a manifest, the files,
and the lock. Other tests read the components of the repository: the check of
the tree, the lock, the proof that the patch and the tables of the tool agree,
and the commands that the problem lines give.

Run the tests from the root of the repository:

    python3 -m unittest tools/test_check_managed_components.py
"""

import hashlib
import json
import os
import pathlib
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import check_managed_components as components  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parent.parent
TOOL = str(ROOT / "tools" / "check_managed_components.py")
PATCH = ROOT / "docs" / "patches" / "managed-components.patch"

# A component with a patched file and a new file, and a component without a patch.
LIB = "one\ntwo\n"
LIB_PATCHED = "one\ntwo with the patch\n"
NEW = "a new file\n"
SOURCE = "int main(void) { return 0; }\n"
OTHER = "# configuration\n"
PATCHED_FILES = {"box__lib/include/lib.hpp": hashlib.sha256(LIB_PATCHED.encode()).hexdigest()}
NEW_FILES = {"box__lib/include/new.hpp": hashlib.sha256(NEW.encode()).hexdigest()}
LIB_FILES = {"include/lib.hpp": LIB_PATCHED, "include/new.hpp": NEW, "src/lib.cpp": SOURCE}
OTHER_FILES = {"Kconfig": OTHER}
# The files of the registry: the manifests have their hashes. A file of the registry that no
# test writes (`docs/manual.pdf`) is a file that the rules of `.gitignore` keep out.
REGISTRY = {"box__lib": {"include/lib.hpp": LIB, "src/lib.cpp": SOURCE, "docs/manual.pdf": "a manual\n"},
            "box__other": {"Kconfig": OTHER},
            "espp__i2c": {"include/i2c_master.hpp": "the file of the registry\n"}}
LOCK = {"box/lib": "1" * 64, "box/other": "2" * 64}
LOCK_LIB = {"box/lib": LOCK["box/lib"]}

# The two patched components of the repository.
I2C = "espp__i2c"
TAB5 = "espp__m5stack-tab5"
TABLE = dict(components.PATCHED_FILES, **components.NEW_FILES)


def digest(text):
    return hashlib.sha256(text.encode()).hexdigest()


def write(path, text):
    """Write the text to the file. Make the folders of the file."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as target:
        target.write(text.encode())


def crlf(files):
    """Return the same files, or the same text, with CRLF line ends."""
    if isinstance(files, str):
        return files.replace("\n", "\r\n")
    return {path: text.replace("\n", "\r\n") for path, text in files.items()}


def lock_text(entries):
    """Return the text of a `dependencies.lock` with the components and ESP-IDF."""
    lines = ["dependencies:"]
    for name, component_hash in entries.items():
        lines += [f"  {name}:", f"    component_hash: {component_hash}", "    source:",
                  "      type: service", "      registry_url: https://components.espressif.com",
                  "    version: 1.0.0"]
    lines += ["  idf:", "    component_hash: null", "    source:", "      type: idf",
              "    version: 5.5.2"]
    return "\n".join(lines) + "\n"


class Tree:
    """A folder in the form of the root of the repository: `managed_components/` and the lock."""

    def __init__(self, folder):
        self.root = folder
        self.folder = os.path.join(folder, "managed_components")
        os.makedirs(self.folder)
        self.manifests = {}

    def add(self, name, files, component_hash=None, manifest=True):
        """Add a component. `files` is {path: text}. Return the paths of the manifest."""
        folder = os.path.join(self.folder, name)
        for path, text in files.items():
            write(os.path.join(folder, path), text)
        if component_hash:
            write(os.path.join(folder, ".component_hash"), component_hash + "\n")
        paths = {}
        if manifest:
            # The manifest has the hashes of the files of the registry, with LF.
            paths = {path: digest(text) for path, text in REGISTRY[name].items()}
            document = {"version": "1.0", "algorithm": "sha256",
                        "files": [{"path": path, "hash": path_hash} for path, path_hash in paths.items()]}
            write(os.path.join(folder, "CHECKSUMS.json"), json.dumps(document))
        self.manifests[name] = paths
        return paths

    def remove(self, name, path):
        os.remove(os.path.join(self.folder, name, path))

    def lock(self, entries):
        write(os.path.join(self.root, "dependencies.lock"), lock_text(entries))

    def check(self, lock=LOCK_LIB):
        """Return the report. `lock` is None for no comparison with the lock."""
        return components.check(self.folder, dict(lock) if lock else None, PATCHED_FILES, NEW_FILES)


class TreeCase(unittest.TestCase):
    """A temporary tree for each test."""

    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.tree = Tree(self.folder.name)


class TreeTest(TreeCase):
    """The files of the components."""

    def test_the_tree_of_the_repository_has_no_problem(self):
        self.tree.add("box__lib", LIB_FILES, LOCK["box/lib"])
        self.tree.add("box__other", OTHER_FILES, LOCK["box/other"])
        report = self.tree.check(LOCK)
        self.assertEqual([], report.problems)
        self.assertEqual((2, 2, 2, 1, 2), (report.components, report.clean, report.patched,
                                          report.absent, report.locked))

    def test_a_file_of_the_patch_that_is_as_the_registry_has_it_is_a_problem(self):
        self.tree.add("box__lib", dict(LIB_FILES, **{"include/lib.hpp": LIB}), LOCK["box/lib"])
        self.tree.add("box__other", OTHER_FILES, LOCK["box/other"])
        report = self.tree.check(LOCK)
        self.assertEqual(1, len(report.problems))
        self.assertIn("box__lib/include/lib.hpp: the patch is not applied. The file is as the "
                      "registry has it.", report.problems[0])
        self.assertIn("`" + components.restore("box__lib") + "`.", report.problems[0])
        self.assertEqual(1, report.patched)
        self.assertEqual(2, report.clean)

    def test_a_missing_file_of_the_patch_is_a_problem(self):
        self.tree.add("box__lib", {path: text for path, text in LIB_FILES.items()
                                   if path != "include/new.hpp"}, LOCK["box/lib"])
        report = self.tree.check()
        # The new file is not in the manifest. The patched file is in the manifest.
        self.assertEqual(["box__lib/include/new.hpp: the file of the patch is missing. Restore "
                          "the folder of the component from git: `"
                          + components.restore("box__lib") + "`."], report.problems)
        os.remove(os.path.join(self.tree.folder, "box__lib", "include", "lib.hpp"))
        report = self.tree.check()
        self.assertEqual(2, len(report.problems))
        self.assertTrue(all("the file of the patch is missing" in problem
                            for problem in report.problems))

    def test_an_edit_in_a_patched_file_is_a_problem(self):
        edited = "one\ntwo with another change\n"
        self.tree.add("box__lib", dict(LIB_FILES, **{"include/lib.hpp": edited}), LOCK["box/lib"])
        report = self.tree.check()
        self.assertEqual(1, len(report.problems))
        self.assertIn("box__lib/include/lib.hpp: the file is not as the patch made it. sha256: "
                      + digest(edited) + ".", report.problems[0])
        self.assertIn(components.PATCH, report.problems[0])

    def test_an_edit_in_a_file_of_the_registry_is_a_problem(self):
        self.tree.add("box__lib", dict(LIB_FILES, **{"src/lib.cpp": "int changed;\n"}),
                      LOCK["box/lib"])
        report = self.tree.check()
        self.assertEqual(1, len(report.problems))
        self.assertIn("box__lib/src/lib.cpp: the file differs from CHECKSUMS.json.",
                      report.problems[0])

    def test_a_file_that_the_registry_does_not_have_is_a_problem(self):
        self.tree.add("box__lib", dict(LIB_FILES, **{"stray.txt": "stray\n"}), LOCK["box/lib"])
        report = self.tree.check()
        self.assertEqual(1, len(report.problems))
        self.assertIn("box__lib/stray.txt: the file is not in CHECKSUMS.json and not in the table",
                      report.problems[0])

    def test_a_file_of_the_manifest_that_is_not_in_the_checkout_is_only_counted(self):
        # `docs/manual.pdf` is in the manifest of `box__lib`. No test writes it.
        self.tree.add("box__lib", LIB_FILES, LOCK["box/lib"])
        report = self.tree.check()
        self.assertEqual([], report.problems)
        self.assertEqual(1, report.absent)

    def test_crlf_line_ends_do_not_make_a_difference(self):
        self.tree.add("box__lib", crlf(LIB_FILES), LOCK["box/lib"])
        self.tree.add("box__other", crlf(OTHER_FILES), LOCK["box/other"])
        report = self.tree.check(LOCK)
        self.assertEqual([], report.problems)
        self.assertEqual(2, report.patched)
        self.assertEqual(2, report.clean)
        # The file of the registry with CRLF, where the patch must be.
        files = crlf(LIB_FILES)
        files["include/lib.hpp"] = crlf(LIB)
        self.tree.add("box__lib", files, LOCK["box/lib"])
        report = self.tree.check(LOCK)
        self.assertEqual(1, len(report.problems))
        self.assertIn("the patch is not applied", report.problems[0])

    def test_a_folder_without_a_manifest_is_a_problem(self):
        self.tree.add("box__lib", LIB_FILES, LOCK["box/lib"])
        os.remove(os.path.join(self.tree.folder, "box__lib", "CHECKSUMS.json"))
        report = self.tree.check()
        # The tool cannot tell the other files. It reports the manifest only.
        self.assertEqual(["box__lib has no CHECKSUMS.json. It is not a component of the registry."],
                         report.problems)
        self.assertEqual(2, report.patched)

    def test_a_file_in_the_folder_of_the_components_is_a_problem(self):
        self.tree.add("box__lib", LIB_FILES, LOCK["box/lib"])
        write(os.path.join(self.tree.folder, "notes.txt"), "notes\n")
        report = self.tree.check()
        self.assertIn("notes.txt is a file. The folder holds the components only.",
                      report.problems)

    def test_a_file_of_the_tables_of_a_component_that_is_not_in_the_folder_is_a_problem(self):
        self.tree.add("box__lib", LIB_FILES, LOCK["box/lib"])
        report = components.check(self.tree.folder, None, PATCHED_FILES,
                                  dict(NEW_FILES, **{"box__gone/include/gone.hpp": "0" * 64}))
        self.assertEqual(["box__gone/include/gone.hpp: the component is not in the folder of the "
                          "components. The table of " + components.TOOL + " follows "
                          "dependencies.lock. Update the table."], report.problems)


class LockTest(TreeCase):
    """The comparison with `dependencies.lock`."""

    def test_another_hash_than_the_lock_is_a_problem(self):
        self.tree.add("box__lib", LIB_FILES, "3" * 64)
        report = self.tree.check()
        self.assertEqual(1, len(report.problems))
        self.assertEqual(["box__lib: .component_hash is " + "3" * 64 + ", but dependencies.lock has "
                          + "1" * 64 + " for box/lib. The folder has another version than the lock. "
                          + components.RESTORE], report.problems)

    def test_a_component_without_its_hash_is_a_problem(self):
        self.tree.add("box__lib", LIB_FILES)
        report = self.tree.check()
        self.assertEqual(1, len(report.problems))
        self.assertIn("box__lib has no .component_hash. The component manager does not write the "
                      "file again. Restore the folder of the component from git: "
                      f"`{components.restore('box__lib')}`.", report.problems[0])

    def test_a_component_of_the_lock_without_a_folder_is_a_problem(self):
        self.tree.add("box__lib", LIB_FILES, LOCK["box/lib"])
        report = self.tree.check(LOCK)
        self.assertEqual(["box__other: dependencies.lock has box/other, but the folder has no "
                          "such component. " + components.RESTORE], report.problems)

    def test_a_component_that_is_not_in_the_lock_is_a_problem(self):
        self.tree.add("box__lib", LIB_FILES, LOCK["box/lib"])
        self.tree.add("box__other", OTHER_FILES, LOCK["box/other"])
        report = self.tree.check(LOCK_LIB)
        self.assertEqual(["box__other: the folder is not in dependencies.lock. The project does "
                          "not need the component. Remove the folder."], report.problems)

    def test_without_a_lock_the_tool_compares_no_hash(self):
        self.tree.add("box__lib", LIB_FILES, "3" * 64)
        report = self.tree.check(None)
        self.assertEqual([], report.problems)
        self.assertEqual(0, report.locked)

    def test_the_parser_reads_the_registry_and_not_esp_idf(self):
        self.tree.lock(LOCK)
        self.assertEqual(LOCK, components.lock_hashes(os.path.join(self.tree.root,
                                                                   "dependencies.lock")))


class RepositoryTest(unittest.TestCase):
    """The tree of the repository."""

    def test_the_tree_passes(self):
        result = subprocess.run([sys.executable, TOOL], capture_output=True, text=True)
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)
        self.assertIn("4 files have the local patch", result.stdout)
        self.assertRegex(result.stdout, r"\d+ components agree with dependencies\.lock\.")

    def test_the_lock_of_the_repository_has_the_34_components(self):
        hashes = components.lock_hashes(str(ROOT / "dependencies.lock"))
        self.assertEqual(34, len(hashes))
        self.assertNotIn("idf", hashes)
        self.assertTrue(all(len(component_hash) == 64 for component_hash in hashes.values()))

    def test_a_folder_that_does_not_exist_is_a_wrong_command(self):
        result = subprocess.run([sys.executable, TOOL, "--dir", os.path.join(ROOT, "no-such-folder")],
                                capture_output=True, text=True)
        self.assertEqual(2, result.returncode)
        self.assertIn("is not a folder", result.stderr)


class PatchTest(unittest.TestCase):
    """A copy of the two patched components of the repository, in a temporary folder."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = pathlib.Path(folder.name)
        self.managed = self.root / "managed_components"
        for name in (I2C, TAB5):
            shutil.copytree(ROOT / "managed_components" / name, self.managed / name)
        # The commands of the tool name the patch with its path from the root of the repository.
        shutil.copytree(ROOT / "docs" / "patches", self.root / "docs" / "patches")

    def hashes(self, key):
        """Return the two hashes of a file: as it is, and after CRLF becomes LF."""
        name, path = key.split("/", 1)
        return components.hashes_of(self.managed / name / path)

    def check(self):
        """Run the tool on the copy. The copy has no `dependencies.lock`."""
        return subprocess.run([sys.executable, TOOL, "--dir", str(self.managed), "--no-lock"],
                              capture_output=True, text=True)

    def git(self, *arguments):
        """Run git in the copy. Fail the test when git stops with an error."""
        result = subprocess.run(["git", *arguments], cwd=self.root, capture_output=True, text=True)
        self.assertEqual(0, result.returncode, result.stderr)
        return result

    def command(self, text):
        """Run a command of the tool, as the tool prints it, in the copy."""
        self.git(*shlex.split(text)[1:])

    def reverse(self, component=None):
        """Put the files of one component, or of the two, as the registry has them.

        The component manager gives these files after a restore.
        """
        arguments = ["apply", "-p1", "--ignore-whitespace", "-R"]
        if component:
            arguments.append(f"--include=managed_components/{component}/*")
        self.git(*arguments, components.PATCH)

    def assert_patched(self, component):
        for key, table_hash in TABLE.items():
            if key.startswith(component + "/"):
                self.assertIn(table_hash, self.hashes(key), key)

    def test_the_patch_and_the_tables_agree(self):
        # The patch in the reverse direction gives the files of the registry. The patch then
        # gives the files of the tables.
        for key, table_hash in TABLE.items():
            self.assertIn(table_hash, self.hashes(key), key)
        # A checkout with CRLF needs `--ignore-whitespace` when the line ends differ.
        self.reverse()
        for key in components.PATCHED_FILES:
            name, path = key.split("/", 1)
            manifest = components.manifest_of(ROOT / "managed_components" / name)
            self.assertIn(manifest[path], self.hashes(key), key)
        new_file = self.managed / TAB5 / "include" / "i2c_compat.hpp"
        self.assertFalse(new_file.exists())
        # The patch makes no file outside the two components.
        self.command(components.apply_patch(I2C))
        self.command(components.apply_patch(TAB5))
        self.assert_patched(I2C)
        self.assert_patched(TAB5)
        self.assertEqual(["espp__i2c", "espp__m5stack-tab5"], sorted(os.listdir(self.managed)))
        result = self.check()
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)

    def test_the_complete_patch_does_not_apply_after_a_restore_of_one_component(self):
        # `git apply` refuses the complete patch when the other component has the patch
        # already. Thus the commands apply the patch to one component.
        self.reverse(I2C)
        complete = subprocess.run(["git", "apply", "--ignore-whitespace", components.PATCH],
                                  cwd=self.root, capture_output=True, text=True)
        self.assertEqual(1, complete.returncode, complete.stdout)
        self.assertIn("espp__m5stack-tab5/include/i2c_compat.hpp: already exists", complete.stderr)
        self.command(components.apply_patch(I2C))
        self.assert_patched(I2C)
        result = self.check()
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)
        self.assertIn("4 files have the local patch", result.stdout)

    def test_a_folder_with_the_files_of_the_registry_does_not_pass(self):
        # The tables of the tool have the real names. A file with the same name and another
        # content is a file "that is not as the patch made it".
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        tree = Tree(folder.name)
        tree.add(I2C, {"include/i2c_master.hpp": "the file of the registry\n"})
        result = subprocess.run([sys.executable, TOOL, "--dir", tree.folder, "--no-lock"],
                                capture_output=True, text=True)
        self.assertEqual(1, result.returncode)
        self.assertIn("espp__i2c/include/i2c_master.hpp: the patch is not applied.",
                      result.stdout)
        self.assertIn("PROBLEM: 4 problems", result.stdout)

    def test_the_command_of_the_problem_line_puts_the_patch_back(self):
        # The repository tracks the patched files. After a restore of a component without the
        # patch, the line of the tool gives the command that puts them back.
        self.git("init", "--quiet")
        self.git("add", "--all")
        self.git("-c", "user.name=test", "-c", "user.email=test@localhost",
                 "commit", "--quiet", "-m", "the components")
        lines = {I2C: [f"espp__i2c/include/i2c_master.hpp: the patch is not applied. The file is "
                       "as the registry has it. Restore the folder of the component from git: "
                       f"`{components.restore(I2C)}`."],
                 TAB5: [f"espp__m5stack-tab5/include/m5stack-tab5.hpp: the patch is not applied. "
                        "The file is as the registry has it. Restore the folder of the component "
                        f"from git: `{components.restore(TAB5)}`.",
                        f"espp__m5stack-tab5/src/video.cpp: the patch is not applied. The file is "
                        "as the registry has it. Restore the folder of the component from git: "
                        f"`{components.restore(TAB5)}`.",
                        f"espp__m5stack-tab5/include/i2c_compat.hpp: the file of the patch is "
                        "missing. Restore the folder of the component from git: "
                        f"`{components.restore(TAB5)}`."]}
        for component, expected in lines.items():
            with self.subTest(component=component):
                # The two components have the patch at the start of each part.
                self.git("restore", "managed_components")
                # The component manager restored the component without the patch.
                self.reverse(component)
                result = self.check()
                self.assertEqual(1, result.returncode, result.stdout + result.stderr)
                for line in expected:
                    self.assertIn(line + "\n", result.stdout)
                self.assertIn(f"PROBLEM: {components.count(len(expected), 'problem')} in",
                              result.stdout)
                self.assertIn("See " + components.DOCS, result.stdout)
                self.command(components.restore(component))
                self.assert_patched(component)
                result = self.check()
                self.assertEqual(0, result.returncode, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
