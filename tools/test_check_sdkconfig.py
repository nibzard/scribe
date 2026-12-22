#!/usr/bin/env python3
"""The tests of `tools/check_sdkconfig.py`.

The tests write small configuration files in a temporary folder. One test reads
the `sdkconfig` file of the build of the device, when it exists.

Run the tests from the root of the repository:

    python3 -m unittest tools/test_check_sdkconfig.py
"""

import os
import pathlib
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import check_sdkconfig  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parent.parent
TOOL = str(ROOT / "tools" / "check_sdkconfig.py")

DEFAULTS = """# The defaults of the test.
CONFIG_ESPTOOLPY_FLASHSIZE="16MB"
CONFIG_LV_USE_FONT_COMPRESSED=y
CONFIG_ESP_HOSTED_SDIO_OPTIMIZATION_RX_STREAMING_MODE=n
CONFIG_BT_NIMBLE_MAX_BONDS=2
CONFIG_ESP_HOSTED_SDIO_CLOCK_FREQ_KHZ=20000
"""
CONFIG = """#
# Automatically generated file. DO NOT EDIT.
#
CONFIG_ESPTOOLPY_FLASHSIZE="16MB"
CONFIG_LV_USE_FONT_COMPRESSED=y
# CONFIG_ESP_HOSTED_SDIO_OPTIMIZATION_RX_STREAMING_MODE is not set
CONFIG_BT_NIMBLE_MAX_BONDS=2
CONFIG_ESP_HOSTED_SDIO_CLOCK_FREQ_KHZ=20000
# CONFIG_BT_ENABLED is not set
"""
OLD_CONFIG = CONFIG.replace("CONFIG_LV_USE_FONT_COMPRESSED=y",
                            "# CONFIG_LV_USE_FONT_COMPRESSED is not set")
WOKWI = """# The defaults of the simulator.
CONFIG_BT_ENABLED=n
"""


class Files:
    """Two configuration files in a temporary folder."""

    def __init__(self, test):
        self.folder = tempfile.TemporaryDirectory()
        test.addCleanup(self.folder.cleanup)
        self.config = self.write("sdkconfig", CONFIG)
        self.defaults = self.write("sdkconfig.defaults", DEFAULTS)

    def write(self, name, text):
        path = os.path.join(self.folder.name, name)
        with open(path, "wb") as target:
            target.write(text.encode())
        return path


class ValuesTest(unittest.TestCase):
    def test_the_four_forms_of_a_value(self):
        values_ = {"CONFIG_A": "y", "CONFIG_B": None, "CONFIG_C": None, "CONFIG_D": None,
                   "CONFIG_E": "0x1F", "CONFIG_F": '"a file"'}
        text = ("# a comment\n\nCONFIG_A=y\nCONFIG_B=n\nCONFIG_C=\n# CONFIG_D is not set\n"
                "CONFIG_E=0x1F\nCONFIG_F=\"a file\"\nCONFIG_G = y # not a form of kconfgen\n")
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "sdkconfig")
            with open(path, "w") as target:
                target.write(text.replace("\n", "\r\n"))
            self.assertEqual(values_, check_sdkconfig.read_values(path))

    def test_a_value_that_is_off_agrees_with_a_value_that_is_off(self):
        for actual, expected, same in [(None, None, True), (None, "y", False), ("y", None, False),
                                       ("y", "y", True), ("y", "n", False), ("n", "n", True),
                                       ("m", "m", True), ("0x1F", "0x1f", True),
                                       ("32768", "0x8000", True), ("0x8000", "0x8001", False),
                                       ('"16MB"', "16MB", True), ("16MB", '"8MB"', False),
                                       ('"a b"', '"a b"', True), ("20000", "20000", True),
                                       ("20", "0x14", True), ("5", "six", False)]:
            with self.subTest(actual=actual, expected=expected):
                self.assertEqual(same, check_sdkconfig.same_value(actual, expected))

    def test_the_line_of_a_value(self):
        self.assertEqual("# CONFIG_A is not set", check_sdkconfig.line_of("CONFIG_A", None))
        self.assertEqual("CONFIG_A=y", check_sdkconfig.line_of("CONFIG_A", "y"))


class DifferencesTest(unittest.TestCase):
    def setUp(self):
        self.files = Files(self)

    def test_the_same_values_give_no_line(self):
        lines, count = check_sdkconfig.check(self.files.config, [self.files.defaults])
        self.assertEqual([], lines)
        self.assertEqual(5, count)

    def test_a_value_that_is_off_in_an_old_file_gives_a_line(self):
        old = self.files.write("sdkconfig.old", OLD_CONFIG)
        lines, _ = check_sdkconfig.check(old, [self.files.defaults])
        self.assertEqual(["  # CONFIG_LV_USE_FONT_COMPRESSED is not set in sdkconfig, "
                          "CONFIG_LV_USE_FONT_COMPRESSED=y in the defaults."], lines)

    def test_a_symbol_that_the_configuration_does_not_have_is_not_a_difference(self):
        # The simulator turns the Bluetooth off. ESP-IDF does not write the symbols that
        # depend on it.
        text = CONFIG.replace("CONFIG_BT_NIMBLE_MAX_BONDS=2\n", "")
        config = self.files.write("sdkconfig.wokwi", text)
        lines, _ = check_sdkconfig.check(config, [self.files.defaults])
        self.assertEqual([], lines)

    def test_a_later_file_replaces_a_value_of_an_earlier_file(self):
        defaults = self.files.write("sdkconfig.defaults.bt", "CONFIG_BT_ENABLED=y\n")
        wokwi = self.files.write("sdkconfig.wokwi", WOKWI)
        lines, count = check_sdkconfig.check(self.files.config, [defaults, wokwi])
        self.assertEqual([], lines)
        self.assertEqual(1, count)
        lines, _ = check_sdkconfig.check(self.files.config, [defaults])
        self.assertEqual(["  # CONFIG_BT_ENABLED is not set in sdkconfig, CONFIG_BT_ENABLED=y "
                          "in the defaults."], lines)

    def test_a_path_that_starts_with_a_hash_is_not_read(self):
        lines, count = check_sdkconfig.check(self.files.config, ["#sdkconfig.defaults",
                                                                 self.files.defaults])
        self.assertEqual([], lines)
        self.assertEqual(5, count)

    def test_a_file_that_does_not_exist_is_an_error(self):
        with self.assertRaises(OSError):
            check_sdkconfig.check(self.files.config, ["/no/such/sdkconfig.defaults"])


class CommandLineTest(unittest.TestCase):
    def run_tool(self, *arguments):
        return subprocess.run([sys.executable, TOOL, *arguments], capture_output=True, text=True)

    def setUp(self):
        self.files = Files(self)

    def test_a_file_that_agrees_exits_with_zero(self):
        result = self.run_tool(self.files.config, self.files.defaults)
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)
        self.assertEqual("sdkconfig agrees with the defaults (5 values).\n", result.stdout)

    def test_an_old_file_exits_with_one_and_names_the_values(self):
        old = self.files.write("sdkconfig.old", OLD_CONFIG)
        result = self.run_tool(old, self.files.defaults)
        self.assertEqual(1, result.returncode)
        self.assertIn(f"{old} has 1 values that are not the values of the defaults "
                      f"({self.files.defaults}). An old sdkconfig file wins over the defaults:",
                      result.stdout)
        self.assertIn("  # CONFIG_LV_USE_FONT_COMPRESSED is not set in sdkconfig, "
                      "CONFIG_LV_USE_FONT_COMPRESSED=y in the defaults.", result.stdout)
        self.assertIn("Delete sdkconfig and run the build again", result.stdout)
        self.assertIn("SCRIBE_SKIP_SDKCONFIG_CHECK", result.stdout)

    def test_the_tool_prints_the_differences_only_with_the_quiet_option(self):
        old = self.files.write("sdkconfig.old", OLD_CONFIG)
        result = self.run_tool(old, self.files.defaults, "--quiet")
        self.assertEqual(1, result.returncode)
        self.assertNotIn("agrees with the defaults", result.stdout)
        result = self.run_tool(self.files.config, self.files.defaults, "--quiet")
        self.assertEqual("", result.stdout)

    def test_a_file_that_does_not_exist_is_a_wrong_command(self):
        result = self.run_tool(os.path.join(self.files.folder.name, "no-sdkconfig"),
                               self.files.defaults)
        self.assertEqual(2, result.returncode)
        self.assertIn("could not read a file", result.stderr)

    def test_files_with_crlf_line_ends_agree(self):
        config = self.files.write("sdkconfig.crlf", CONFIG.replace("\n", "\r\n"))
        defaults = self.files.write("sdkconfig.defaults.crlf", DEFAULTS.replace("\n", "\r\n"))
        result = self.run_tool(config, defaults)
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)


@unittest.skipUnless(os.path.isfile(ROOT / "sdkconfig"), "the build of the device has no sdkconfig")
class RepositoryTest(unittest.TestCase):
    def test_the_sdkconfig_of_the_device_agrees_with_the_defaults(self):
        result = subprocess.run([sys.executable, TOOL], cwd=str(ROOT), capture_output=True,
                                text=True)
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
