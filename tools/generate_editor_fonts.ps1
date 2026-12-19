# Generate the fonts of the editor and of the user interface.
#
# The generation is in generate_editor_fonts.js, next to this script. The script needs
# Node.js and npm. The sizes and the characters are in that file.

& node (Join-Path $PSScriptRoot "generate_editor_fonts.js")
exit $LASTEXITCODE
