# Bosman Editor

Bosman Editor is a desktop app for CM 01/02 Bosman Edition. It runs beside the game and does not change the game.

It will have two modes:

- Scout mode searches the players, staff and clubs of a save or a database. It only reads.
- Edit mode changes a save or a database and writes the result to a new file or folder. Your original save stays as it is.

This is an early build. Its window has the Scout mode screens, and its command line reads, searches and prints saves and databases. Scout mode ships first as a beta, and Edit mode in a second beta.

## Which game releases it supports

Bosman Editor reads CM 01/02 Bosman Edition 0.8.3 and later.

Each game release from 0.8.3 puts a file called `schema.json` in its game folder. That file tells the app where each value is in a save or a database. The app reads every record through it, so one app version keeps working when a later game release adds data.

Releases before 0.8.3 have no `schema.json`. If you point the app at such a game folder, it tells you to update the game. A save does not record which game release wrote it, so open each save with the `schema.json` of the game you play it with.

A later game release can change the schema version. If the app does not know that version, it refuses the file and sends you to the [releases page](https://github.com/maxevans60/bosman-editor/releases) for a later Bosman Editor. When the schema file names the first app version that reads it, the message names that version too.

## Downloads

There are no downloads yet. The first beta will have a Mac app, a Windows zip and a Linux build on the [releases page](https://github.com/maxevans60/bosman-editor/releases).

## Scout mode

Start `bosman-editor` with no options and the window opens.

1. Choose the game folder, the folder that holds `schema.json`. The app remembers it.
2. Choose a saved game (`.sav`) or a database folder (the folder that holds `index.dat`), then click Open. You can also drop the folder or the file on the window.
3. Choose Players, Staff or Teams in the sidebar. Add filters: a field, a test such as "≥", and a value. The results change as you type.

The results table:

- Click a heading to sort by it: a number column sorts highest first, a text column from A. Click it again to turn the order round, and a third time to stop sorting by it. Hold Shift and click a second heading to sort by both.
- Drag a heading to move its column. The Columns button, or a right-click on a heading, hides or shows columns. The menu at the foot of the sidebar chooses the set: the usual columns, the hidden values or every value.
- Click a row to see its details at the right: the key facts, current ability and potential, and the attributes in four groups (technical, mental, physical and hidden), coloured by band. All values lists every value of the row.
- Tick two rows and click Compare to see them side by side, with the difference of each value. Export CSV in the compare view writes both rows.
- Export CSV writes the rows and the shown columns, in their order, to a CSV file.

The window shows plain labels, such as "Potential" for `potential_ability`. The command line, saved searches and CSV files keep the schema names. Fields with no known meaning, such as `b22` or `unknown_037`, are hidden; the Unknown fields switch shows them.

Saved searches keep what the results show: the kind, the filters, the columns in their order, the sort and the row limit. Click + beside Saved searches to save the search, click a saved search to run it, and click its bin to delete it. The app keeps them in `saved-searches.json` in its settings folder:

| System | Settings folder |
|---|---|
| macOS | `~/Library/Application Support/Bosman Editor` |
| Windows | `%APPDATA%\Bosman Editor` |
| Linux | `$XDG_CONFIG_HOME/bosman-editor`, or `~/.config/bosman-editor` |

The environment variable `BOSMAN_SETTINGS` names another folder, for example to keep the app and its settings on a USB stick. The app never writes over a `saved-searches.json` it cannot read; it says what is wrong instead.

The window refuses a game folder with no `schema.json` (a game before 0.8.3) and a schema file of a later version, with the same messages as the command line.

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
- `old` means the field holds bytes the game left there, not a value. The schema file says which rows hold such bytes: in a save, the finance row of a national team holds only its balance, club, wage bill, highest wage and one more field.

A later game release can add a part to a save, within the same schema version. A save from an earlier release does not hold that part, so the app reads its table as having only the rows of the parts before it, and `--tables` says which part the save does not hold. The app ignores keys of the schema file that it does not know.

Exit codes: 0 when it worked, 1 when a file is refused or cannot be read, 2 for a wrong command.

## Search

`--search` searches the players, the staff or the teams of a save or a database, and prints a table.

```
bosman-editor --schema <game folder> --save Arsenal.sav --search player --where "nation=England" --where "age<=21" --sort -potential_ability --limit 20
bosman-editor --schema <game folder> --save Arsenal.sav --search player --where "left_side>=15" --where "wing_back>=15" --columns default,pace,crossing
bosman-editor --schema <game folder> --save Arsenal.sav --search staff --where "club_job=1" --sort -current_ability --csv managers.csv
bosman-editor --schema <game folder> --save Arsenal.sav --search team --where "nation=Italy" --sort -reputation
bosman-editor --schema <game folder> --save Arsenal.sav --search player --compare 70593 73319
```

| Option | What it does |
|---|---|
| `--search player`, `staff` or `team` | A player is a person with player data. A staff member is a person with non-player data, such as a manager, coach or scout. A person with both is in both searches. A team is a club or a national team |
| `--where <filter>` | A column, an operator and a value. Give `--where` again for each filter. A row must match all of them |
| `--columns <list>` | The columns to print, with commas between them. `default` and `hidden` are sets of columns, and `all` is every column. `+name` adds a column to the default ones |
| `--sort <list>` | The columns to sort by, with commas between them. `-name` sorts highest first |
| `--limit <n>` | Prints the first n rows. The last line still gives the number found |
| `--compare <row> <row>` | Prints two rows side by side, with every column (or the `--columns` you give) and the difference of each number |
| `--csv <file>` | Writes the result or the comparison to a CSV file, in UTF-8 |
| `--list-columns` | Lists the columns of the search with their types |
| `--format tsv` or `csv` | Prints tab-separated or CSV lines in place of the table |
| `--save-search <name>` | Runs the search and keeps it under the name, in place of a search with that name. The window app shows it too |
| `--run-search <name>` | Runs a kept search again. Give `--limit`, `--csv` or `--format` with it if you like |
| `--saved-searches` | Lists the kept searches |
| `--delete-search <name>` | Removes a kept search |
| `--settings <folder>` | The folder of the kept searches. The default is the app's settings folder (see Scout mode) |

Columns:

- `row` is the row of the person or the team. `--dump staff <row>` and `--dump club <row>` print the whole record, and `--compare` takes these rows.
- `name` is the person's name: the common name when there is one, else the first and second names.
- Every field of the record has a column of its name. For a player, that includes the fields of the player data: current and potential ability, the three reputations, the position and side ratings and each attribute. For a staff member, it includes the fields of the non-player data.
- A link prints the name of the record it points to, so `club` and `nation` print names. A link to a record that has no name, such as `prefs`, prints its row. A path follows links: `club.reputation`, `club.division`, `club.nation`, `manager.nation` for a team.
- In a save, the game keeps some attributes relative to the current ability. The schema file says which and how the game turns them into the rating of 1 to 20 that it shows, and the search shows and filters that rating. In a database, the attribute bytes are the ratings themselves, 0 to 20, where 0 means random. The game never shows penalties and throw ins, so for those two the rating is the same rule applied by the app.
- `all` leaves out unknown fields, fields that hold several values (such as a squad), the id, and the link a person follows to the player or non-player data.
- `default` for players: row, name, age, nation, club, current and potential ability, current reputation, value and wage. A database holds no age, so there the default columns show `born`. `hidden` for players and staff: current and potential ability, the hidden attributes (consistency, dirtiness, important matches, injury proneness, natural fitness, one on ones and versatility) and the eight personality values.

Filters:

- The operators are `=`, `!=`, `<`, `<=`, `>`, `>=`, and `~` for "contains". Put the filter in quotes, because the shell reads `<` and `>`.
- A number column takes a number. A text column matches with case and accents ignored, so `name=muller` finds "Müller". A `|` between texts means any of them: `nation=Wales|Scotland`.
- A date is `YYYY-MM-DD` and compares as text: `born>=1990-01-01`.
- A row with no value for a column (a player with no club, for example) matches only `!=`.

Sorting: numbers sort by value and texts by their letters with case and accents ignored. A row with no value comes last, whichever way the column sorts. Rows that are equal in every sort column keep the order of their rows.

Contract and release clause filters, and the scout rating, come in a later build, when the schema file describes the parts that hold them. A wage is the one the staff record holds, and many players there hold 0.

The search only reads. `--csv` takes only a file name that ends in `.csv`, and never the save itself. In a CSV file, a text that starts with `=`, `+`, `-` or `@` gets a `'` in front, so that a spreadsheet does not run it as a formula.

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

`tools/screenshots.py` takes a picture of each Scout screen: it runs the window app with `BOSMAN_UI_TOUR` set, which walks through the screens with a save you give.

The tests need Python 3. Three of them compare the app's output with values that the game itself loaded from a 2008 save and from its Data folder: a sample of records, and the results of 100 searches, 4 CSV files and 4 comparisons. Give those files with `-DBOSMAN_TEST_SAVE=<save>` and `-DBOSMAN_TEST_DATA=<Data folder>`, or the tests skip.

## Licence

Bosman Editor is free software under the GNU General Public License, version 3 or later. See `LICENSE`.

It uses [SDL2](https://www.libsdl.org/) (zlib licence) and [Dear ImGui](https://github.com/ocornut/imgui) (MIT licence, in `third_party/imgui`). The window's fonts and icons are built into the program: [Inter](https://github.com/rsms/inter) and [JetBrains Mono](https://github.com/JetBrains/JetBrainsMono) (SIL Open Font License 1.1, in `third_party/inter` and `third_party/jetbrains-mono`) and [Lucide](https://lucide.dev) icons (ISC licence, in `third_party/lucide`).

Bosman Editor is new work. It holds no code from the game's original editor or from any other CM 01/02 tool.
