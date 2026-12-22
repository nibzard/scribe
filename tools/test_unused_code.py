#!/usr/bin/env python3
"""The tests of `tools/unused_code.py`.

The tests read a small map that has the three forms of a line of the linker
map. The real map comes from `idf.py build` and is too large for a test.

Run the tests from the root of the repository:

    python3 -m unittest tools/test_unused_code.py
"""

import contextlib
import io
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import unused_code  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parent.parent

# A copy of the start of a map of the link. Each section has its name on one line, then its
# address, its size, and its file. The older form of the linker has the four on one line.
MAP = """Archive member included to satisfy reference by file (symbol)

esp-idf/scribe_services/libscribe_services.a(ai_assist.cpp.obj)
                              (__cxa_pure_virtual)

Discarded input sections

 .text          0x00000000        0x0 CMakeFiles/scribe.elf.dir/project_elf_src_esp32p4.c.obj
 .text.usbHidSendReport
                0x00000000       0x70 esp-idf/scribe_export/libscribe_export.a(usb_hid_device.cpp.obj)
 .text._ZN7Battery10isCriticalEv
                0x00000000       0x2a esp-idf/scribe_services/libscribe_services.a(battery.cpp.obj)
 .rodata.TAG
                0x00000000       0x10 esp-idf/scribe_services/libscribe_services.a(battery.cpp.obj)
 .text._ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE9_M_createERmm
                0x00000000       0x52 esp-idf/scribe_services/libscribe_services.a(ai_assist.cpp.obj)
 .text.saveValue
                0x00000000       0x48 esp-idf/main/(app_main.cpp.obj)
 .text.loadValue 0x00000000      0x3c esp-idf/main/CMakeFiles/__idf_main.dir/app_main.cpp.obj
 .text.empty
                0x00000000       0x00 esp-idf/scribe_storage/libscribe_storage.a(autosave.cpp.obj)

Memory Configuration

Name             Origin             Length             Attributes
"""

MAP_WITHOUT_DISCARDED_SECTIONS = "Archive member included to satisfy reference by file (symbol)\n\nMemory Configuration\n"


class MapTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.map = os.path.join(self.folder.name, "scribe.map")
        with open(self.map, "w") as target:
            target.write(MAP)
        self.empty_map = os.path.join(self.folder.name, "empty.map")
        with open(self.empty_map, "w") as target:
            target.write(MAP_WITHOUT_DISCARDED_SECTIONS)

    def run_tool(self, *arguments):
        result = subprocess.run([sys.executable, str(ROOT / "tools" / "unused_code.py"), *arguments],
                                capture_output=True, text=True)
        return result.returncode, result.stdout, result.stderr


class SectionsTest(unittest.TestCase):
    def test_the_name_and_the_file_are_on_two_lines(self):
        sections = list(unused_code.discarded_sections(MAP))
        self.assertIn((0x70, ".text.usbHidSendReport",
                       "esp-idf/scribe_export/libscribe_export.a(usb_hid_device.cpp.obj)"), sections)

    def test_the_name_and_the_file_are_on_one_line(self):
        sections = list(unused_code.discarded_sections(MAP))
        self.assertIn((0x48, ".text.saveValue", "esp-idf/main/(app_main.cpp.obj)"), sections)

    def test_the_sections_after_the_discarded_ones_are_out(self):
        sections = list(unused_code.discarded_sections(MAP))
        self.assertEqual(8, len(sections))

    def test_a_map_without_discarded_sections_gives_nothing(self):
        self.assertEqual([], list(unused_code.discarded_sections(MAP_WITHOUT_DISCARDED_SECTIONS)))

    def test_the_library_gives_the_component_and_the_object(self):
        forms = {
            "esp-idf/scribe_ui/libscribe_ui.a(screen_ai.cpp.obj)": ("scribe_ui", "screen_ai.cpp.obj"),
            "esp-idf/mbedtls/mbedtls/library/libmbedcrypto.a(aria.c.obj)": ("mbedtls", "aria.c.obj"),
            "esp-idf/lvgl__lvgl/liblvgl__lvgl.a(lv_obj.c.obj)": ("lvgl__lvgl", "lv_obj.c.obj"),
            "esp-idf/main/(app_main.cpp.obj)": ("main", "app_main.cpp.obj"),
            "esp-idf/main/CMakeFiles/__idf_main.dir/app_main.cpp.obj": ("main", "app_main.cpp.obj"),
            "esp-idf/main/app_main.cpp.obj": ("main", "app_main.cpp.obj"),
        }
        for path, expected in forms.items():
            with self.subTest(path=path):
                self.assertEqual(expected, unused_code.split_path(path))

    def test_a_library_of_the_toolchain_gives_its_own_name(self):
        path = "/tools/riscv32-esp-elf/lib/rv32imafc/ilp32f/no-rtti/libstdc++.a(wlocale-inst.o)"
        self.assertEqual(("libstdc++", "wlocale-inst.o"), unused_code.split_path(path))

    def test_a_path_that_is_not_a_library_gives_no_match(self):
        for path in ("esp-idf/scribe_ui", "CMakeFiles/scribe.elf.dir/project_elf_src.c.obj",
                     "/tools/lib/stdc++.a"):
            with self.subTest(path=path):
                self.assertIsNone(unused_code.split_path(path))


class FunctionsTest(unittest.TestCase):
    def test_only_functions_with_bytes_are_in_the_list(self):
        functions = unused_code.discarded_functions(MAP)
        # The empty function, the data section, and the copy of the library are out.
        self.assertEqual(4, len(functions))
        by_object = {function.object_name: function for function in functions}
        self.assertEqual({"usb_hid_device.cpp.obj", "battery.cpp.obj", "app_main.cpp.obj"}, set(by_object))
        self.assertEqual(112, by_object["usb_hid_device.cpp.obj"].size)
        self.assertEqual("scribe_export", by_object["usb_hid_device.cpp.obj"].component)
        self.assertEqual("main", by_object["app_main.cpp.obj"].component)

    def test_a_function_keeps_its_mangled_name_without_the_demangler(self):
        functions = unused_code.discarded_functions(MAP)
        names = [function.name for function in functions]
        self.assertTrue("usbHidSendReport" in names)
        self.assertTrue(any("isCritical" in name for name in names))
        self.assertFalse(any("basic_string" in name or "_ZNSt" in name for name in names))


class ParameterListTest(unittest.TestCase):
    def test_the_parameter_list_is_the_last_pair_of_parentheses(self):
        # The name gives the text that comes before the parameter list, or nothing when the
        # name has no parenthesis.
        names = {
            "Battery::isCritical() const": "Battery::isCritical",
            "void (*)(int) Tab::bar(long)": "void (*)(int) Tab::bar",
            "void Tab::operator()()": "void Tab::operator()",
            "void foo(void (*)(int))": "void foo",
            "decltype ((({parm#2}.base)())) std::operator-<int>(int, int)":
                "decltype ((({parm#2}.base)())) std::operator-<int>",
            "usbHidSendReport": "",
        }
        for name, before in names.items():
            with self.subTest(name=name):
                start = unused_code.parameter_list_start(name)
                self.assertEqual(before, name[:start] if start >= 0 else "")


class CopiesTest(unittest.TestCase):
    def test_the_copies_of_the_library_are_out(self):
        copies = [
            "std::__cxx11::basic_string<char, std::char_traits<char>, std::allocator<char> >::_M_replace_aux(unsigned int, unsigned int, unsigned int, char)",
            "void std::_Construct<int*, int>(int*, int&&)",
            "short* std::__copy_move_a<false, __gnu_cxx::__normal_iterator<short const*, std::vector<short, std::allocator<short> > >, short*>(__gnu_cxx::__normal_iterator<short const*, std::vector<short> >, short*)",
            "fmt::v11::format_facet<std::locale> const& std::use_facet<fmt::v11::format_facet<std::locale> >(std::locale const&)",
            "decltype ((({parm#2}.base)())-(({parm#1}.base)())) std::operator-<__gnu_cxx::__normal_iterator<char*, std::__cxx11::basic_string<char, std::char_traits<char>, std::allocator<char> > >, __gnu_cxx::__normal_iterator<char*, std::__cxx11::basic_string<char> > >>(__gnu_cxx::__normal_iterator<char const*, std::__cxx11::basic_string<char> >, __gnu_cxx::__normal_iterator<char const*, std::__cxx11::basic_string<char> >)",
            "bool std::operator==<char, char_traits<char>, allocator<char> >(basic_string<char> const&, char const*)",
            "void* operator new(unsigned int)",
            "void operator delete(void*, unsigned int)",
            "__static_initialization_and_destruction_0(int, int)",
            "_GLOBAL__sub_I_battery.cpp",
            "_ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE9_M_createERmm",
            "_ZNKSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE7compareEPKc",
            "_ZN3fmt3v116detail9dragonbox15umul128_upper64Eyy",
            "_Znwm",
        ]
        for name in copies:
            with self.subTest(name=name):
                self.assertTrue(unused_code.is_copy(name))

    def test_the_functions_of_the_firmware_stay(self):
        own = [
            "usbHidSendReport",
            "Battery::isCritical() const",
            "WiFiManager::getIPAddress[abi:cxx11]() const",
            "std::vector<short, std::allocator<short> > AudioManager::play(std::vector<short, std::allocator<short> > const&, bool)",
            "std::__cxx11::basic_string<char, std::char_traits<char>, std::allocator<char> > ProjectLibrary::makeName(char const*) const",
            "bool ProjectInfo::operator<(ProjectInfo const&) const",
            "scribe::TransferBudget::write(__sFILE*, char const*, unsigned int)::{lambda(unsigned int, unsigned int)#1}::operator()(unsigned int, unsigned int)",
            "utf8::isSpace(unsigned long)",
        ]
        for name in own:
            with self.subTest(name=name):
                self.assertFalse(unused_code.is_copy(name))


class FormatTest(unittest.TestCase):
    def test_the_functions_are_by_object_and_by_size(self):
        functions = [unused_code.Function(10, "b", "scribe_ui", "b.cpp.obj"),
                     unused_code.Function(30, "c", "scribe_ui", "a.cpp.obj"),
                     unused_code.Function(20, "a", "scribe_ui", "a.cpp.obj")]
        self.assertEqual(["scribe_ui: 3 functions, 60 bytes", "a.cpp.obj", "    30 c", "    20 a", "b.cpp.obj", "    10 b"],
                         unused_code.format_component("scribe_ui", functions))


class CommandTest(MapTest):
    def test_the_summary_has_one_line_per_component(self):
        code, out, err = self.run_tool(self.map)
        self.assertEqual(0, code, err)
        self.assertEqual(["    132 bytes     2 functions  main",
                          "    112 bytes     1 functions  scribe_export",
                          "     42 bytes     1 functions  scribe_services"], out.splitlines())

    def test_one_component(self):
        code, out, err = self.run_tool(self.map, "--component", "scribe_export")
        self.assertEqual(0, code, err)
        self.assertEqual(["scribe_export: 1 functions, 112 bytes", "usb_hid_device.cpp.obj", "   112 usbHidSendReport"],
                         out.splitlines())

    def test_an_unknown_component_fails(self):
        code, out, err = self.run_tool(self.map, "--component", "scribe_nothing")
        self.assertEqual(1, code)
        self.assertEqual("", out)
        self.assertIn("scribe_nothing", err)

    def test_a_name_in_any_component(self):
        code, out, err = self.run_tool(self.map, "--name", "Value")
        self.assertEqual(0, code, err)
        self.assertIn("saveValue", out)
        self.assertIn("loadValue", out)
        self.assertNotIn("usbHidSendReport", out)

    def test_a_name_that_no_function_has_fails(self):
        code, out, err = self.run_tool(self.map, "--name", "nothing")
        self.assertEqual(1, code)
        self.assertEqual("", out)

    def test_the_output_folder_has_one_file_per_component(self):
        folder = os.path.join(self.folder.name, "out")
        code, out, err = self.run_tool(self.map, "--output", folder)
        self.assertEqual(0, code, err)
        self.assertEqual({"main.txt", "scribe_export.txt", "scribe_services.txt"},
                         {name for name in os.listdir(folder)})
        with open(os.path.join(folder, "scribe_services.txt")) as source:
            lines = source.read().splitlines()
        self.assertTrue(lines[0].startswith("scribe_services: 1 functions, 42 bytes"))
        self.assertEqual("battery.cpp.obj", lines[1])

    def test_a_map_without_discarded_sections_fails(self):
        code, out, err = self.run_tool(self.empty_map)
        self.assertEqual(1, code)
        self.assertEqual("", out)

    def test_a_map_that_does_not_exist_fails(self):
        code, out, err = self.run_tool(os.path.join(self.folder.name, "missing.map"))
        self.assertEqual(2, code)
        self.assertEqual("", out)

    def test_the_help_names_the_options(self):
        code, out, err = self.run_tool("--help")
        self.assertEqual(0, code)
        for option in ("--component", "--name", "--output"):
            self.assertIn(option, out)


if __name__ == "__main__":
    unittest.main()
