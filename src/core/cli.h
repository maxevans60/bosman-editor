/* The command line, with no screens.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_CLI_H
#define BOSMAN_CLI_H

#ifdef __cplusplus
extern "C" {
#endif

/* Runs the command line. Returns the exit code: 0 done, 1 a file refused or not readable, 2 a wrong command. */
int cli_main(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif
