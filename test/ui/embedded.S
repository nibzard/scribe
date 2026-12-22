/* The strings of the user interface, for the host tests of the screens, with the names of the
 * build of the firmware (see the file CMakeLists.txt of scribe_utils). The assembler finds the
 * file through the include paths of the rule. */

	.section .rodata

	.global _binary_en_json_start
_binary_en_json_start:
	.incbin "en.json"
	.global _binary_en_json_end
_binary_en_json_end:
	.byte 0

	.section .note.GNU-stack,"",%progbits
