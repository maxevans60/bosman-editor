# Writes a C file that holds files as byte arrays: the fonts of the window app (src/ui/theme.cpp) and the built-in
# schema (src/core/schema.c).
# Usage: cmake -DOUT=<file.c> -DNAMES="name1|name2" -DFILES="path1|path2" -P embed.cmake
# Each file becomes `const unsigned char <name>[]` and `const unsigned int <name>_size`.
string(REPLACE "|" ";" NAMES "${NAMES}")
string(REPLACE "|" ";" FILES "${FILES}")
list(LENGTH NAMES count)
math(EXPR last "${count} - 1")
set(text "/* Made by cmake/embed.cmake. Do not edit. */\n")
foreach(i RANGE ${last})
    list(GET NAMES ${i} name)
    list(GET FILES ${i} path)
    file(READ "${path}" hex HEX)
    string(LENGTH "${hex}" chars)
    math(EXPR size "${chars} / 2")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
    string(REGEX REPLACE "(0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,)" "\\1\n"
           bytes "${bytes}")
    string(APPEND text "const unsigned char ${name}[] = {\n${bytes}};\nconst unsigned int ${name}_size = ${size};\n")
endforeach()
file(WRITE "${OUT}.new" "${text}")
file(RENAME "${OUT}.new" "${OUT}")
