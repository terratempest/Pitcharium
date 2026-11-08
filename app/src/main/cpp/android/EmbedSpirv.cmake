# Converts a SPIR-V binary into a C++ header with a uint32_t array.
# Usage: cmake -DINPUT=x.spv -DOUTPUT=x.h -DSYMBOL=name -P EmbedSpirv.cmake
file(READ "${INPUT}" SPV_HEX HEX)
string(LENGTH "${SPV_HEX}" HEX_LENGTH)
math(EXPR WORD_COUNT "${HEX_LENGTH} / 8")
set(WORDS "")
set(INDEX 0)
while(INDEX LESS HEX_LENGTH)
    # SPIR-V is little-endian: bytes b0 b1 b2 b3 -> 0xb3b2b1b0
    string(SUBSTRING "${SPV_HEX}" ${INDEX} 2 B0)
    math(EXPR I1 "${INDEX} + 2")
    math(EXPR I2 "${INDEX} + 4")
    math(EXPR I3 "${INDEX} + 6")
    string(SUBSTRING "${SPV_HEX}" ${I1} 2 B1)
    string(SUBSTRING "${SPV_HEX}" ${I2} 2 B2)
    string(SUBSTRING "${SPV_HEX}" ${I3} 2 B3)
    string(APPEND WORDS "0x${B3}${B2}${B1}${B0},")
    math(EXPR INDEX "${INDEX} + 8")
endwhile()
file(WRITE "${OUTPUT}"
"// Generated from ${INPUT}. Do not edit.\n#pragma once\n#include <cstdint>\n#include <cstddef>\n"
"inline constexpr uint32_t ${SYMBOL}[] = {${WORDS}};\n"
"inline constexpr size_t ${SYMBOL}_size = sizeof(${SYMBOL});\n")
