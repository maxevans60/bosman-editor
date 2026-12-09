# Bosman Editor

Bosman Editor is a desktop app for CM 01/02 Bosman Edition. It runs beside the game and does not change the game.

It will have two modes:

- Scout mode searches the players, staff and clubs of a save or a database. It only reads.
- Edit mode changes a save or a database and writes the result to a new file or folder. Your original save stays as it is.

This is an early build. It opens a window and reads saves and databases from the command line. Scout mode comes in the first beta, and Edit mode in a second beta.

## Which game releases it supports

Bosman Editor reads CM 01/02 Bosman Edition 0.8.3 and later.

Each game release from 0.8.3 puts a file called `schema.json` in its game folder. That file tells the app where each value is in a save or a database. The app reads every record through it, so one app version keeps working when a later game release adds data.

Releases before 0.8.3 have no `schema.json`. If you point the app at such a game folder, it tells you to update the game. A save does not record which game release wrote it, so open each save with the `schema.json` of the game you play it with.

A later game release can change the schema version. If the app does not know that version, it refuses the file and sends you to the [releases page](https://github.com/maxevans60/bosman-editor/releases) for a later Bosman Editor. When the schema file names the first app version that reads it, the message names that version too.

## Downloads

There are no downloads yet. The first beta will have a Mac app, a Windows zip and a Linux build on the [releases page](https://github.com/maxevans60/bosman-editor/releases).

## Command line

The command line reads a save or a database and prints its records. It never writes to them.

```
bosman-editor --schema <schema.json or game folder> --save <file.sav> --tables
bosman-editor --schema <game folder> --save <file.sav> --dump club 12 --dump staff 3051
bosman-editor --schema <game folder> --database <game folder>/Data --dump nation 37
```

| Option | What it does |
|---|---|
| `--schema` | The game's `schema.json`, or the game folder that holds it |
| `--save` | A saved game (`.sav`) |
| `--database` | A database folder, the folder that holds `index.dat` |
| `--tables` | Lists each table with its number of rows |
| `--parts` | Lists the parts inside a save |
| `--dump <table> <row>` | Prints one row field by field. Rows count from 0 |
| `--format tsv` | Prints `field`, a tab and the value on each line, after a `# table row` line |
| `--version` | Prints the app version and the schema version it reads |
| `--help` | Prints the options |

On Windows, `bosman-editor-cli.exe` is the command line alone. On a Mac or Linux, `bosman-editor-cli` does the same with no SDL2.

Values in the output:

- Numbers print in decimal. A field that holds several values prints them with a space between them.
- Text is converted from the game's Windows-1252 to UTF-8. A tab prints as `\t`, line ends as `\r` and `\n`, a backslash as `\\` and other control bytes as `\xHH`.
- A date prints as `YYYY-MM-DD`, or `none` when it is empty. A day that its year does not have prints as `day=D year=Y`.
- A link to another record prints its row. `none` means no record. `out:N` means the value N is outside the rows of the target table, which some game files hold.

Exit codes: 0 when it worked, 1 when a file is refused or cannot be read, 2 for a wrong command.

## Building

You need CMake 3.16 or later, a C11 compiler, a C++17 compiler and SDL2. To build the command line alone, with no SDL2 or C++, add `-DBOSMAN_UI=OFF`.

For a quick build on a Mac with Homebrew:

```
brew install cmake sdl2
cmake -S . -B build/mac
cmake --build build/mac
ctest --test-dir build/mac
```

Homebrew's SDL2 needs the newest macOS, so a build to share uses `tools/mac/build.sh` with an SDL2 built from its source release for macOS 11 and later. For Windows, `tools/windows/build.sh` cross-compiles with mingw-w64 and the SDL2 mingw development release. For Linux, `tools/linux/build.sh` builds and tests in an Ubuntu 22.04 container. Each script explains its options at the top.

The tests need Python 3. Two of them compare the app's output with values that the game itself loaded from a 2008 save and from its Data folder. Give those files with `-DBOSMAN_TEST_SAVE=<save>` and `-DBOSMAN_TEST_DATA=<Data folder>`, or the two tests skip.

## Licence

Bosman Editor is free software under the GNU General Public License, version 3 or later. See `LICENSE`.

It uses [SDL2](https://www.libsdl.org/) (zlib licence) and [Dear ImGui](https://github.com/ocornut/imgui) (MIT licence, in `third_party/imgui`).

Bosman Editor is new work. It holds no code from the game's original editor or from any other CM 01/02 tool.
