# Bosman Editor

Bosman Editor is a desktop app for CM 01/02 Bosman Edition. It runs beside the game and does not change the game.

It has two modes:

- Scout mode searches the players, staff and clubs of a save or a database. It only reads.
- Edit mode changes a save or a database and writes the result to a new file or folder. Your original save stays as it is.

Version 0.3.0 adds the whole database check, delete, create and person names to Edit mode. Edit mode needs Bosman Edition 0.8.4 or later. Delete and create need Bosman Edition 0.8.10 or later: with an older game the app refuses them and says which game release they need.

## Which game releases it supports

Bosman Editor reads CM 01/02 Bosman Edition 0.8.3 and later.

Each game release from 0.8.3 puts a file called `schema.json` in its game folder. That file tells the app where each value is in a save or a database. The app reads every record through it, so one app version keeps working when a later game release adds data.

Releases before 0.8.3 have no `schema.json`. If you point the app at such a game, it tells you to update the game. A save does not record which game release wrote it, so open each save with the `schema.json` of the game you play it with.

The app also holds the `schema.json` of release 0.8.4, byte for byte. It uses that file only when you choose no game, for example when it finds no game on this computer, and it says so in the window. A game's own `schema.json` always comes first. Delete and create need the `schema.json` of game 0.8.10 or later, so they need the game itself.

A later game release can change the schema version. If the app does not know that version, it refuses the file and sends you to the [releases page](https://github.com/maxevans60/bosman-editor/releases) for a later Bosman Editor. When the schema file names the first app version that reads it, the message names that version too.

## Downloads

Each version is on the [releases page](https://github.com/maxevans60/bosman-editor/releases), with a file for each system. `SHA256SUMS` on the same page holds the checksum of each file.

| System | File | To start it |
|---|---|---|
| macOS 11 and later, Apple silicon and Intel | `Bosman-Editor-<version>-mac.dmg` | Open the file and drag Bosman Editor to Applications. Apple has notarised the app |
| 64-bit Windows 10 and later | `Bosman-Editor-<version>-windows-x64.zip` | Unzip the file and start `bosman-editor.exe` in its folder. The app is not signed yet: if Windows SmartScreen stops it, click More info, then Run anyway |
| x86-64 Linux with glibc 2.35 or later | `Bosman-Editor-<version>-x86_64.AppImage` | Make the file executable (`chmod +x`) and start it |

The app installs nothing else and never changes the game. It keeps its settings in the folder that Scout mode names.

On Windows, `bosman-editor-cli.exe` in the same folder is the command line. On a Mac, the command line is the program inside the app: `"/Applications/Bosman Editor.app/Contents/MacOS/bosman-editor" --help`. On Linux, the AppImage takes the options of the command line.

## Open a save

1. Update the game to Bosman Edition 0.8.3 or later.
2. Start Bosman Editor. It looks for the game and shows what it found under the Game field:

| System | Where the app looks |
|---|---|
| macOS | The game app in `/Applications` and `~/Applications`. The app reads `schema.json` inside it |
| Windows | The folder where the game's installer put the game, then `C:\Program Files` |
| Linux | A game AppImage in your home folder, `~/Applications`, `~/Downloads`, `~/Desktop` or `/opt`. The app reads `schema.json` out of the AppImage and runs nothing in it |

   If the game is somewhere else, click Browse and choose the game app, the game's AppImage or the game folder. If the app finds no game, it says "Using the built-in schema of Bosman Edition 0.8.4".
3. Choose your saved game (`.sav`) and click Open. The game keeps its saves in `~/Library/Application Support/cm0102` (macOS), `%APPDATA%\cm0102` (Windows) and `~/.local/share/cm0102` (Linux).

Scout mode below says what the window does next.

## Scout mode

Start `bosman-editor` with no options and the window opens.

1. Check the game under the Game field: the app finds it by itself, or you choose it. The app remembers it.
2. Choose a saved game (`.sav`) or a database folder (the folder that holds `index.dat`), then click Open. You can also drop the folder or the file on the window.
3. Choose Players, Staff or Teams in the sidebar. Add filters: a field, a test such as "≥", and a value. The results change as you type.

The results table:

- Click a heading to sort by it: a number column sorts highest first, a text column from A. Click it again to turn the order round, and a third time to stop sorting by it. Hold Shift and click a second heading to sort by both.
- Drag a heading to move its column. The Columns button, or a right-click on a heading, hides or shows columns. The menu at the foot of the sidebar chooses the set: the usual columns, the hidden values or every value.
- Click a row to see its details at the right: the key facts, current ability and potential, and the attributes in four groups (technical, mental, physical and hidden), coloured by band. All values lists every value of the row.
- Tick two rows and click Compare to see them side by side, with the difference of each value. Export CSV in the compare view writes both rows.
- Export CSV writes the rows and the shown columns, in their order, to a CSV file.
- Export list writes the players of the rows to a scout list that the game's Short List loads (see Scout lists). It opens in the game's search folder.

The window shows plain labels, such as "Potential" for `potential_ability`. The command line, saved searches and CSV files keep the schema names. Fields with no known meaning, such as `b22` or `unknown_037`, are hidden; the Unknown fields switch shows them.

Saved searches keep what the results show: the kind, the filters, the columns in their order, the sort and the row limit. Click + beside Saved searches to save the search, click a saved search to run it, and click its bin to delete it. The app keeps them in `saved-searches.json` in its settings folder:

| System | Settings folder |
|---|---|
| macOS | `~/Library/Application Support/Bosman Editor` |
| Windows | `%APPDATA%\Bosman Editor` |
| Linux | `$XDG_CONFIG_HOME/bosman-editor`, or `~/.config/bosman-editor` |

The environment variable `BOSMAN_SETTINGS` names another folder, for example to keep the app and its settings on a USB stick. The app never writes over a `saved-searches.json` it cannot read; it says what is wrong instead.

The environment variable `BOSMAN_GAME_PLACES` names the folders where the app looks for the game, in place of the places above, with `:` between them (`;` on Windows).

The window refuses a game with no `schema.json` (a game before 0.8.3) and a schema file of a later version, with the same messages as the command line.

## Command line

The command line reads a save or a database and prints its records. Only `--set` and `--move` (see Edit a save and Edit a database) write, and they write a new file or folder.

```
bosman-editor --save <file.sav> --tables
bosman-editor --schema <game> --save <file.sav> --tables
bosman-editor --schema <game folder> --save <file.sav> --dump club 12 --dump staff 3051
bosman-editor --schema <game folder> --database <game folder>/Data --dump nation 37
```

| Option | What it does |
|---|---|
| `--schema` | The game (its folder, its Mac app or its Linux AppImage) or its `schema.json`, or `built-in`. With no `--schema`, the app finds the game as the window does, and with no game it uses the built-in schema of 0.8.4. It says which on the error output |
| `--find-game` | Prints the game that the app finds by itself |
| `--save` | A saved game (`.sav`) |
| `--database` | A database folder, the folder that holds `index.dat` |
| `--tables` | Lists each table with its number of rows |
| `--parts` | Lists the parts inside a save |
| `--dump <table> <row>` | Prints one row field by field. Rows count from 0 |
| `--format tsv` | Prints `field`, a tab and the value on each line, after a `# table row` line |
| `--version` | Prints the app version and the schema version it reads |
| `--help` | Prints the options |

On Windows, `bosman-editor-cli.exe` is the command line alone. A build from source on a Mac or Linux also makes `bosman-editor-cli`, the command line with no SDL2. In the downloads, the window program runs the command line when you give it options (see Downloads).

Values in the output:

- Numbers print in decimal. A field that holds several values prints them with a space between them.
- Text is converted from the game's Windows-1252 to UTF-8. A tab prints as `\t`, line ends as `\r` and `\n`, a backslash as `\\` and other control bytes as `\xHH`.
- A date prints as `YYYY-MM-DD`, or `none` when it is empty. A day that its year does not have prints as `day=D year=Y`.
- A link to another record prints its row. `none` means no record. `out:N` means the value N is outside the rows of the target table, which some game files hold.
- `old` means the field holds bytes the game left there, not a value. The schema file says which rows hold such bytes: in a save, the finance row of a national team holds only its balance, club, wage bill, highest wage and one more field.

A later game release can add a part to a save, within the same schema version. A save from an earlier release does not hold that part, so the app reads its table as having only the rows of the parts before it, and `--tables` says which part the save does not hold. The app ignores keys of the schema file that it does not know.

Exit codes: 0 when it worked, 1 when a file is refused or cannot be read, 2 for a wrong command.

From game release 0.8.4, each save holds the schema version of the game that wrote it. The app refuses a save of a schema version it does not read, and sends you to the releases page for a later Bosman Editor. A save from 0.8.3 or earlier has no such mark, so the app reads it with the schema file you give.

## Edit mode in the window

1. Open a save or a database, as in Scout mode. Edits need the `schema.json` of game release 0.8.4 or later.
2. Click Edit in the top bar. The chip beside the file name says that Edit mode writes a new file (or a new folder for a database).
3. Find the player, staff member or club and click the row. The panel at the right is now an edit form. A player has the tabs Ability, Attributes, Positions, Contract and Club. A staff member and a club have the tabs that suit them.
4. Type the new values. A changed value shows the old one struck through, and goes in the Changes list in the sidebar. A value the field does not take turns red, and the tooltip of each field gives its range. A field with a lock is one the game does not use there, and the tooltip says why.
5. To move a player, click Move to another club on his Contract tab, find the club by name and click it. Keep him here takes the move back.
6. Click Check to run every check. The status bar says whether the changes pass, or which change is refused and why. Check writes nothing.
7. Click Write new save (Write new database for a database). The box shows the name of the new file, which you can change, and the checks. Click Write. The box then shows where the new file is, and Open the new save opens it.

With a database open, the toolbar also has Check database and Create, and the coloured band of the details panel has a plus (create a copy), a pencil (names, for a person) and a bin (delete). The sections below say what each does.

The details panel takes the colour of the club. The Sound switch in the top bar turns the click sounds off, and the app keeps that choice. Motion and sound stop when the system asks for reduced motion.

The window uses the same code as the command line below, with the same ranges and checks. It refuses what the command line refuses, with the same words, and writes the same bytes for the same changes. A refused change writes nothing. The Changes list takes back one change with its x, or all of them with the bin. Opening another file drops the changes that are not written.

A ratings field such as finishing takes the rating you see in the game, 1 to 20, as `--set` does. Moves work in a save only.

## Edit a save

```
bosman-editor --schema <game> --save Arsenal.sav --set player 43052 finishing=17 --set player 43052 pace=15
bosman-editor --schema <game> --save Arsenal.sav --set contract.dat/contracts 49089 wage=60000 --out "Arsenal 2.sav"
bosman-editor --schema <game> --list-edits
```

| Option | What it does |
|---|---|
| `--set <table> <row> <field>=<value>` | Changes one field of one row. Give `--set` again for each change. The table and row are those of `--tables` and `--dump` |
| `--out <file>` | The new file. Without it, the app writes `<save> (edited).sav` next to the save, or `(edited 2)` and so on when that name is taken |
| `--move <player row> <club row>` | Moves a player to another club (see Move a player) |
| `--list-edits` | Lists the fields that `--set` changes, with the values the game accepts |
| `--check` | Runs every check of the `--set` and `--move` changes, and writes nothing |
| `--edit-fields player\|staff\|team <row>` | Lists the fields that the window shows for one search row, with their ranges and values |

What it does:

- It never changes the save it reads, and never writes over a file. The edited save is a new file, which the game lists with your other saves.
- It checks every value before it writes anything. If one change is refused, it writes no file and says why.
- It changes players (abilities, reputations, attributes and positions), the value and mental values of staff, the abilities and reputations of non-players, clubs (reputation and training facilities), finance balances and contracts (wage, fees, bonuses and end date).
- Ranges are those the game itself keeps to in a save. For example, ability is 1 to 200, and the current ability can never be above the potential. A contract ends at most 10 years after it starts, and a release clause fee needs a release clause in the contract.
- An attribute that the game works out from the current ability, such as finishing or passing, takes the rating you see in the game, 1 to 20. The app works out the value that gives it. Some ratings are out of reach for a given ability: at ability 200 the lowest rating is 4. The app then refuses the change and gives the ratings it can reach. Changes of ability come first, so a rating in the same command fits the new ability.
- A change of a contract's wage or end date also changes the copy in the person's staff record.
- The new save holds the part `bosman_edited.dat` with the app version and the number of times Bosman Editor changed the save. From game release 0.8.4 the game says in its error box and display report that the save is edited, so a fault report shows it.
- Edits need the `schema.json` of game release 0.8.4 or later.

A player's row in the `player` table is the `player` link of the person's `staff` row: `--dump staff <row>` prints it.

### Move a player

```
bosman-editor --schema <game> --save Arsenal.sav --move 1297 215
bosman-editor --schema <game> --save Arsenal.sav --move 1297 215 --move 4467 215 --set contract.dat/contracts 1146 wage=30000
```

`--move <player row> <club row>` moves a player to another club. The player row is the row a player search shows (his `staff` row), and the club row is the row a team search shows. Give `--move` again for each player. Moves and `--set` changes go into one new file, and the moves come first.

A move takes the player out of every club squad and first team that holds him, and puts him in the first free place of the new club's squad. It changes his contract and his staff record to the new club, takes him off the transfer and loan lists. His squad status, fluency, wage and contract dates stay as they are, and so do national team squads and the rest of the save.

The app refuses a move, and writes no file, in these cases:

- The new club's squad holds the player already. The game would list him twice, and the next match would stop with the `match_man..cpp 1225` box.
- He plays for the new club already, or its squad is full (50 places).
- The club is a national team or has no nation.
- He is not a player, or he is also his club's manager, assistant manager or a coach.
- He has no club, no contract, two contracts, or a loan.
- The game has an offer, a decision or a promise of squad status open for him. Move him once the game has settled it.
- His staff record and his contract name different clubs, and he is not a reserve at his club's linked side.

A transfer that the game has agreed but not yet made is in a part of the save that the schema file does not describe, so the app cannot see it. The game still makes such a transfer on its date. A move leaves the date he joined his club as it was, because the schema file gives no game date for a save.

## Edit a database

`--set` with `--database` edits a database before a new game. The edited database goes to a new folder in `Databases` of the game's user folder, and the game lists it as a custom database on Choose Season.

```
bosman-editor --schema <game> --database <game folder>/Data --set player 27665 finishing=20 --set staff 32699 wage=45000
bosman-editor --schema <game> --database "<Databases>/May 2026" --set club 867 reputation=9800
```

| Option | What it does |
|---|---|
| `--set <table> <row> <field>=<value>` | As for a save. The rows are those of `--tables` and `--dump` with `--database` |
| `--out <folder>` | The new folder. It must not exist yet |

Without `--out`, the new folder is `<database> (edited)`, or `(edited 2)` and so on when that name is taken. It goes beside the database when the database is a folder of `Databases` (or one or two folders below one). Otherwise it goes in `Databases` of the game's user folder: `~/Library/Application Support/cm0102/Databases` on a Mac, `%APPDATA%\cm0102\Databases` on Windows, `~/.local/share/cm0102/Databases` on Linux. Start a new game and choose the folder on Choose Season, or put `database = folder:<folder name>` in `settings.txt`.

What it does:

- It never changes the database it reads. The new folder holds a copy of each `.dat` file of the database, with the changes, and `bosman_edited.txt`, which lists them. The game does not read that file.
- It checks every value before it writes anything. If one change is refused, it writes no folder and says why.
- A database holds the values that a new game starts from, and some of them have other ranges than in a save. `--list-edits` lists them under "In a database".
- A player's current and potential ability take 1 to 200, his three reputations 1 to 200, and each attribute and position 1 to 20. A new game multiplies the reputations by 50, so 150 is 7500 in the game. A database holds the attribute rating itself, so 15 is 15 in the game. A 0 in a database means that the new game draws the value at random, and the app does not write 0.
- A player whose potential ability is random (0 or below in the database) cannot get a new current ability alone. Give `potential_ability` as well, so that the app can check that the current ability is not above it.
- A non-player's abilities and reputations take the same ranges as a player's.
- A staff record takes the eight mental values (1 to 20), and the wage and contract end that a new game makes the person's contract from. The wage and the contract end need a person with a club. A new game keeps a player's wage only up to 750 times his current reputation in the database (15 times it in the game), and works out a wage of its own above that, so the app refuses a higher wage. A new game also works out every person's value again, so the app does not edit the value in a database. The contract end must be on or after the day he joined his club, and in the database's year or up to 8 years after it. A new game keeps only an end in that window and gives a random end in place of another. The database's year is the latest year in which at least 1 % of its people with a club joined their club. For the 3.9.68 data it is 2002, so an end from 2002 to 2010 is taken.
- A club takes the reputation (1 to 10000) and the training facilities (1 to 20). The app does not edit a national team, because in a database its row holds no reputation.
- A new game keeps some of these values as the database gives them: a player's current ability, current and world reputation, mental values, wage and contract end, a non-player's abilities, and a club's reputation and training facilities. It works on the others. It rates finishing, heading and the other attributes that a save keeps relative to the ability against the current ability, so the game shows another rating than the database holds for most players, edited or not. It sets a player's best position to 20, can lower a potential ability, and moves home reputations and the reputations of non-players. An edit of these values still changes what the new game starts from.
- A new game keeps only the people of the nations it loads, and leaves out some players of small clubs. An edited person that it leaves out is not in the game.
- `--move` works in a save only. To move a player, start the new game and move him in a save of it.

## Check and fix a database

`--check-database` reads a whole database and lists every fault it finds. `--fix-database` writes a copy of the database to a new folder with the faults it can mend mended. The database you give stays as it is.

```
bosman-editor --schema <game> --check-database "<Databases>/May 2026"
bosman-editor --schema <game> --fix-database "<Databases>/May 2026" --out "<Databases>/May 2026 (fixed)"
```

| Option | What it does |
|---|---|
| `--check-database <folder>` | Lists each fault of the database, then the count. Exit code 0 when it finds no fault, 3 when it finds some |
| `--fix-database <folder>` | Writes the new folder and lists the faults left to fix by hand |
| `--out <folder>` | The new folder of `--fix-database`. It must not exist yet |
| `--format tsv` | One fault a line with tabs: kind, table, row, field, value, the value the fix writes (`-` for a fault to fix by hand), and the words |

Without `--out`, the new folder is `<database> (fixed)`, in the place where `--set` puts `<database> (edited)`.

The check reads every table through the game's `schema.json`, and every link that the schema names. It finds these faults:

| Kind | Fault | The fix |
|---|---|---|
| `index_count` | `index.dat` lists more records for a table than its file holds before the next table of the file or the end of the file, or fewer than none. The game stops loading there | Sets the count to the records the file holds |
| `link` | A field that links to a row of another table holds a row past the end of that table, so it points to nothing | Sets the link to -1, no record. Other fields stay as they are |
| `name_nation` | The nation of a name row is past the end of the nation table | Sets it to -1, no nation |
| `index` | `index.dat` lists a file that is not in the folder, an offset outside its file, a table id twice, a table id or format that the schema does not describe, or no records for a table that records link into | None. Fix it by hand |
| `index_header` | The header of `index.dat` lists more than 127 reserve nation competitions, more than its file holds, or manager rows outside 0 to 16 | None |
| `id` | The id of a row is not its row number, in a table that other records link to (people, clubs, names and others). The game finds a row by its place | None |

These are not faults, and the check does not list them:

- A link of -1 or any other number below 0. The game reads each of them as no record.
- More records in a file than `index.dat` lists, part of a record at the end of a file, or bytes between two tables of one file. The game reads only the records that `index.dat` lists.
- An id that is not its row in a table that no record links to, for example the career history (`staff_history`) of the Update Team databases.
- A name count that is not the number of people with the name, or a count of 0. The game uses the count as the weight of its random picks of names for new people, so a name with the count 0 is never picked. The original data does not keep the count equal to the number of people with the name. A note gives the number of names that people use and that have the count 0.

The original 3.9.68 data has 329 faults of its own: non-player records whose first staff link points past the staff table. The game's load reads each of them as no record. The Update Team databases have some of the same faults.

The Update Team databases keep `staff.dat` in the form that the game keeps in memory (format 2, with the preferences as table id 22), which the schema of game 0.8.4 does not describe. The check reads them in that form and says so in a note. The other commands of the app do not read these databases yet.

The fixed folder holds a copy of each `.dat` file of the database, with the fixes, and `bosman_fixed.txt`, which lists them. The app checks the new folder before it gives it its name: it must have no fault left that the fix mends.

## Delete people and clubs

Delete takes a person or a club out of a database. In the window, open the database in Edit mode, click the row and click the bin on the details panel. The box lists what the delete takes, or says why the app refuses it. Click Delete: the delete goes into the Changes list, and Write new database writes it with the other changes.

```
bosman-editor --schema <game> --database "<Databases>/May 2026" --delete staff 1234 --delete club 4608
bosman-editor --schema <game> --database "<Databases>/May 2026" --delete club 4608 --check
```

| Option | What it does |
|---|---|
| `--delete staff <row>` | Deletes a person: his staff row, his player or non-player row and his career history rows |
| `--delete club <row>` | Deletes a club. Its people stay in the database with no club |
| `--out <folder>` | The new folder. It must not exist yet. Without it, the folder is named as for `--set` |
| `--check` | Runs every check and lists what the delete takes. It writes nothing |

Give `--delete` again for each row. The rows are those of the database you give. A delete does not go in one run with `--set`, `--move` or `--create`: write one, then the other on the new folder.

What it does:

- Every row after a deleted row moves up one, and every link to it in every file moves with it. A link to a deleted row becomes -1, no record, so the people of a deleted club have no club.
- Each name of the deleted person loses one from the count of its name row. The name rows stay.
- The app runs the whole database check before the write, and writes nothing if the new folder would have a fault that the database did not have.
- It refuses national teams and the manager rows of the index header.
- The game finds some clubs by their name when it loads a database. If no other club has that name, the load stops with an error box. The app reads the list of these names from the game's `schema.json` and refuses such a delete, for example of Southampton. Grimsby Town deletes.

Delete needs Bosman Edition 0.8.10 or later, because older games do not list these names in `schema.json`. With an older game the app refuses every delete and says which game release it needs.

## Create people and clubs

Create adds a player, a staff member or a club to a database, from a blank form or as a copy of a row. In the window, click Create in the toolbar and choose what to create, or click the plus on the details panel of a person or club. Fill in the box and click Create. The new row goes into the Changes list, and Write new database writes it.

```
bosman-editor --schema <game> --database "<Databases>/May 2026" --create player --set staff new first_name=Cesc --set staff new second_name=Fàbregas --set staff new born=1987-05-04 --set staff new nation=<nation row> --set staff new club=<club row> --set player new midfielder=20 --set player new current_ability=112 --set player new potential_ability=178
bosman-editor --schema <game> --database "<Databases>/May 2026" --create club --from 4608 --set club new name="Bosman Town" --set club new short_name="Bosman Town" --set club <row> division=none
```

| Option | What it does |
|---|---|
| `--create player`, `--create staff`, `--create club` | A new player, staff member (a non-player) or club |
| `--from <row>` | A copy of a staff row (a person) or a club row. Fields you do not give keep the values of the copy |
| `--set <table> new <field>=<value>` | A value of the new row. The table of a person is `staff`, `player` or `non_player`, and of a club `club` |
| `--out <folder>`, `--check` | As for `--set` |

A new person takes `first_name`, `second_name`, `common_name`, `born`, `nation`, `club`, `club_job` and `date_joined`, and every field of `--list-edits`. `club` is a club row, `none` for a free agent, or `new` for the club of the last `--create club`. The blank form of a player needs `born`, `nation`, `club`, `current_ability`, `potential_ability` and a position at 15 or more, such as `midfielder=20`. A new club takes `name`, `short_name`, `nation`, `division`, `last_division` and `stadium`, and its blank form needs `name`, `nation`, `division`, `stadium` and `reputation`. Give `--create` again for each new row.

What it does:

- A new person joins the first free place of his club's list. Without `date_joined` and `contract_end`, he joins on 1 July of the first season and his contract ends on 30 June two years after the database's year. A staff member at a club needs a `club_job`. His names go into the name tables as for Person names below.
- A new club goes after the last club, and the national teams move up one row. Each division keeps its count of clubs, so first move a club of the division to another league with `--set club <row> division=<club_comp row>`, or out of the leagues with `division=none` (in the window, the Division field on the club's Club tab). A copy of a club keeps the division of the club it copies, so the same rule applies. The American Major League takes no new club.
- The app runs the whole database check before the write, as for delete.

Create needs Bosman Edition 0.8.10 or later. An older game can keep old club names in its language files when a database has clubs both added and deleted. With an older game the app refuses every create and says which game release it needs.

## Person names

`--set staff <row> first_name=<name>`, `second_name=<name>` and `common_name=<name>` change the names of a person in a database. In the window, click the pencil on the details panel of a person, type the names and click Save names.

```
bosman-editor --schema <game> --database "<Databases>/May 2026" --set staff 32699 second_name=Solskjær --set staff 32699 common_name="Ole Gunnar"
```

The names of a database live in shared name rows, one table each for first, second and common names. Each row has a nation and a count. What the app does:

- If the person's nation has a row with the new name, he takes that row. Otherwise the app adds a row with his nation, after the last row of that nation, and every later row moves up with each link to it.
- Others with the old name keep it. The count of the old row goes down by one, but stays at 1 or more while others still use the name, and the count of the new row goes up by one. The game uses the count only as the weight of its random picks of names for new people.
- An empty first or common name clears it. With no common name, the game shows the first and second name.
- A name takes at most 50 bytes, in characters the game can hold (windows-1252), with no space at either end, no " and no control character. The app refuses another name. Names change in a database only, not in a save.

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
| `--pls <file.pls>` | Writes the players of the result to a scout list that the game's Short List loads (see Scout lists) |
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
- `default` for players: row, name, age, nation, club, current and potential ability, current reputation, value and the contract's wage (see Contracts). A database holds no age, so there the default columns show `born`. `hidden` for players and staff: current and potential ability, the hidden attributes (consistency, dirtiness, important matches, injury proneness, natural fitness, one on ones and versatility) and the eight personality values.

Filters:

- The operators are `=`, `!=`, `<`, `<=`, `>`, `>=`, and `~` for "contains". Put the filter in quotes, because the shell reads `<` and `>`.
- A number column takes a number. A text column matches with case and accents ignored, so `name=muller` finds "Müller". A `|` between texts means any of them: `nation=Wales|Scotland`.
- A date is `YYYY-MM-DD` and compares as text: `born>=1990-01-01`.
- A row with no value for a column (a player with no club, for example) matches only `!=`.

Sorting: numbers sort by value and texts by their letters with case and accents ignored. A row with no value comes last, whichever way the column sorts. Rows that are equal in every sort column keep the order of their rows.

The scout rating comes in a later build: no part of a save that the schema file describes holds it.

## Contracts

A save holds each contract in its part `contract.dat`. The search follows two links from each person:

- `contract`: the person's contract, the one the game uses for the person's wage and contract screen.
- `loan`: the contract of a loan, when the person is out on loan.

Each field of the contract is a column: `contract.wage`, `contract.end_date`, `contract.start_date`, `contract.club`, `contract.goal_bonus`, `loan.club`, `loan.end_date` and the rest. `--list-columns` lists them. A person with no contract has no value in these columns. The test checks each person's contract and loan contract, and their wages, against the game's own links and contract lookup.

The wage that the game shows is `contract.wage`, a week in pounds. The game's contract screen rounds it: Lionel Messi's 49241 in the test save shows as £49,000 per week. The staff record's own `wage` and `contract_end` are copies that the game does not show: it sets `wage` when a person signs a contract and reads it only for the first contracts of a new game, so it is 0 for most people in a played save. The default columns hold `contract.wage`. A database, or a save with no `contract.dat`, has no contracts, and there the default columns hold the staff record's `wage`.

The app adds five columns to each contract:

| Column | What it holds |
|---|---|
| `type` | `rolling`, `normal`, `expired`, `free`, `trial` or `loan` |
| `clauses` | The release clauses in the contract, with commas between them: `non-promotion`, `minimum fee`, `non-playing`, `relegation` and `manager job` |
| `release_clause` | The fee of those clauses. The game's contract screen shows it after each clause: "Relegation Release Clause (£675,000)". No value when the contract has no clause |
| `transfer_listed` | 1 when the club lists the player for transfer |
| `loan_listed` | 1 when the club lists the player for loan |

A clause byte is 0 when the contract does not have the clause, 1 when it has it, and 2 when the clause was used; only 1 counts. A loan has none: two of its clause bytes hold 1 for another reason. `release_clause_fee` keeps the fee after a clause goes, so search on `release_clause`. A bonus of -1 is no bonus.

```
bosman-editor --schema <game folder> --save Arsenal.sav --search player --where "contract.release_clause<=2000000" --where "current_ability>=150" --columns default,contract.clauses,contract.release_clause
bosman-editor --schema <game folder> --save Arsenal.sav --search player --where "contract.end_date<2009-07-01" --sort -current_ability
bosman-editor --schema <game folder> --save Arsenal.sav --search player --where "loan.club=Arsenal"
```

The other record sections of `contract.dat` and `scout_manager.dat` are tables too, such as `contract.dat/contracts` and `scout_manager.dat/searches/search`. `--tables` lists them and `--dump` prints their rows.

## Scout lists

`--pls <file.pls>` writes the players of a search to a scout list that the game loads into its Short List. It needs a save: the file holds the save's game seed and the settings of the human manager's Short List.

```
bosman-editor --schema <game folder> --save Arsenal.sav --search player --where "nation=Argentina" --where "age<=21" --pls Argentina.pls
```

In the window, Export list does the same. To load the list in the game:

1. Put the file in the `search` folder of the game's user folder:

| System | Folder |
|---|---|
| macOS | `~/Library/Application Support/cm0102/search` |
| Windows | `%APPDATA%\cm0102\search` |
| Linux | `$XDG_DATA_HOME/cm0102/search`, or `~/.local/share/cm0102/search` |

2. In the game, open Player & Staff Search, then Short List. Click Search, then Load, and choose the file.

The Short List then holds the players of the file. The game names the list after the file. The list has no limit on the number of players: a list of all 2398 Argentinian players of the test save loads. The file holds each player once, in the order of their rows, as the game keeps a list. A staff member with no player data is left out. When the game starts from another save, it finds each player by name and birth date.

The file has the layout of the file that the game's own Save As writes. After the game loaded a list from the app, its Save As wrote a file equal to the app's but for the owner name, which the save does not hold.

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

The tests need Python 3. Three of them compare the app's output with values that the game itself loaded from a 2008 save and from its Data folder: a sample of records, the results of 121 searches, 4 CSV files, 4 comparisons and 2 scout lists, and every person's wage as the game's own contract lookup gives it. Give those files with `-DBOSMAN_TEST_SAVE=<save>` and `-DBOSMAN_TEST_DATA=<Data folder>`, or the tests skip.

## Licence

Bosman Editor is free software under the GNU General Public License, version 3 or later. See `LICENSE`.

It uses [SDL2](https://www.libsdl.org/) (zlib licence) and [Dear ImGui](https://github.com/ocornut/imgui) (MIT licence, in `third_party/imgui`). The window's fonts and icons are built into the program: [Barlow and Barlow Semi Condensed](https://github.com/jpt/barlow), [Inter](https://github.com/rsms/inter) and [JetBrains Mono](https://github.com/JetBrains/JetBrainsMono) (SIL Open Font License 1.1, in `third_party/barlow`, `third_party/inter` and `third_party/jetbrains-mono`) and [Lucide](https://lucide.dev) icons (ISC licence, in `third_party/lucide`). The [zstd](https://github.com/facebook/zstd) decoder (BSD licence, in `third_party/zstd`) reads the game's schema.json out of the game's Linux AppImage.

Bosman Editor is new work. It holds no code from the game's original editor or from any other CM 01/02 tool.
