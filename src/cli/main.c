/* bosman-editor-cli: the command line alone, with no screens and no SDL2.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "cli.h"

#ifdef _WIN32
#include "files.h"
#endif

int main(int argc, char **argv) {
#ifdef _WIN32
    /* Windows gives argv in the ANSI code page; paths outside it need the wide command line. */
    char **utf8 = utf8_argv(&argc);
    if (utf8)
        argv = utf8;
#endif
    return cli_main(argc, argv);
}
