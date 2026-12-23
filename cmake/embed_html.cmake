# Usage: cmake -DINPUT_FILE=<path> -DOUTPUT_FILE=<path> -DSYMBOL_NAME=<name> -P embed_html.cmake
file(READ "${INPUT_FILE}" HEX_CONTENT HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," BYTE_LIST "${HEX_CONTENT}")
set(HEADER_CONTENT "// Auto-generated from ${INPUT_FILE}\n#pragma once\n#include <string>\nnamespace luaw {\nstatic const unsigned char ${SYMBOL_NAME}_bytes[] = {\n${BYTE_LIST}0x00\n};\nstatic const char *${SYMBOL_NAME} = reinterpret_cast<const char *>(${SYMBOL_NAME}_bytes);\n} // namespace luaw\n")
file(WRITE "${OUTPUT_FILE}" "${HEADER_CONTENT}")
