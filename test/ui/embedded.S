/* The files that the firmware embeds, for the host tests of the screens: the fonts that
 * TinyTTF can load and the strings of the user interface. The build of the firmware makes the
 * same names from assets/ (see the files CMakeLists.txt of scribe_ui and of scribe_utils).
 * The assembler finds the files through the include paths of the rule. */

	.section .rodata

	.global _binary_montserrat_ttf_start
_binary_montserrat_ttf_start:
	.incbin "montserrat.ttf"
	.global _binary_montserrat_ttf_end
_binary_montserrat_ttf_end:

	.global _binary_dejavu_ttf_start
_binary_dejavu_ttf_start:
	.incbin "dejavu.ttf"
	.global _binary_dejavu_ttf_end
_binary_dejavu_ttf_end:

	.global _binary_ubuntu_ttf_start
_binary_ubuntu_ttf_start:
	.incbin "ubuntu.ttf"
	.global _binary_ubuntu_ttf_end
_binary_ubuntu_ttf_end:

	.global _binary_en_json_start
_binary_en_json_start:
	.incbin "en.json"
	.global _binary_en_json_end
_binary_en_json_end:
	.byte 0

	.section .note.GNU-stack,"",%progbits
