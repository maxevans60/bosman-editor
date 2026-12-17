# Changes

## 0.3.0

This release adds the whole database check, delete, create and person names, and a new look for the window. Delete and create need Bosman Edition 0.8.10 or later, and this release comes out with that game release or after it. With an older game the app refuses them and names the game release they need. The other features work with Bosman Edition 0.8.4 or later.

- Check database, in the window and as `--check-database <folder>`, reads every file of a database and lists every fault it finds: `index.dat` counts past the end of their file, the index header, links that point past the end of their table, row ids that are not their row in tables that records link to, and name nations past the end of the nation table. It changes nothing.
- The fix, in the same box and as `--fix-database <folder>`, writes a copy of the database to a new folder with the `index.dat` counts and the links that point to nothing mended, and lists the faults left to fix by hand. The database you give stays as it is.
- The check reads the Update Team databases, which keep `staff.dat` in the form the game keeps in memory.
- Delete, with the bin on the details panel and as `--delete staff|club <row>`, takes a person or a club out of a database. A person goes with his player or non-player row and his career history. Every link to a deleted row becomes no record, so the people of a deleted club have no club. The app checks the whole database before the write and writes nothing if the result has a fault the database did not have.
- The app refuses to delete a club, nation or competition that the game finds by its name when it loads a database, for example Southampton. It also refuses national teams.
- Create, with the Create button and as `--create player|staff|club`, adds a player, a staff member or a club, from a blank form or as a copy of a row. A new person gets a contract at a club, or is a free agent. A new club goes into a division, and each division keeps its count of clubs, so move a club of the division out first. The American Major League takes no new club.
- Names, with the pencil on the details panel and as `--set staff <row> first_name=...` (also `second_name` and `common_name`), changes the names of a person in a database. Names live in shared name rows: the person takes the row of his nation that holds the name, or the app adds a row. Others with the old name keep it. The app refuses a name of more than 50 bytes or with a character the game cannot hold.
- The window has a new look, Club colour: the details panel takes the colour of the club, with new fonts, rounded corners, motion and click sounds. The Sound switch in the top bar turns the sounds off. Motion and sound stop when the system asks for reduced motion.

Downloads:

- Mac: `Bosman-Editor-0.3.0-mac.dmg`, for macOS 11 and later, Apple silicon and Intel. Signed and notarised by Apple.
- Windows: `Bosman-Editor-0.3.0-windows-x64.zip`, for 64-bit Windows 10 and later. Unzip it and start `bosman-editor.exe`. It is not signed yet, so Windows SmartScreen may ask: click More info, then Run anyway.
- Linux: `Bosman-Editor-0.3.0-x86_64.AppImage`, for x86-64 systems with glibc 2.35 or later. Make it executable and start it.

`SHA256SUMS` holds the checksum of each file.

## 0.2.0

This is the Edit beta. Edit mode changes a save or a database, in the window and on the command line, and writes the result to a new file or folder. The save or database you open stays as it is. Edits need Bosman Edition 0.8.4 or later.

- The Edit switch in the top bar turns the details panel into an edit form. A player has the tabs Ability, Attributes, Positions, Contract and Club. A staff member and a club have the tabs that suit them. Each field takes the values the command line takes, and its tooltip gives the range.
- A changed value shows the old value struck through. A value the field does not take turns red. The Changes list in the sidebar holds every change, and you can take one back there.
- Check runs every check of a write and writes nothing. Write new save (or Write new database) shows the name of the new file, runs the checks again and writes it. The window uses the code of the command line, so it refuses what the command line refuses, with the same words.
- Move to another club, on a player's Contract tab, moves him to a club you find by name, with the checks of `--move`.
- `--check` runs the checks of `--set` and `--move` and writes nothing. `--edit-fields player|staff|team <row>` lists the fields the window shows for one search row, with their ranges.
- Edit mode on the command line: `--set` changes players, staff, non-players, clubs, finance balances and contracts, and writes a new save next to yours. Every value is checked against the range the game keeps to, and one refused change stops them all. `--list-edits` lists the fields. Edits need game release 0.8.4 or later.
- `--move` moves a player to another club. It changes both squads, his contract and his staff record in one new save, and refuses a move that would put him in a squad that holds him already (the cause of the `match_man..cpp 1225` box), a player on loan, and a player with an offer open in the game.
- `--set` with `--database` edits a database before a new game: players, staff, non-players, and the reputation and training facilities of clubs. The edited database goes to a new folder in the game's `Databases` folder, which the game lists as a custom database, and the database you edit stays as it is. The ranges are those of a database, which a new game starts from: `--list-edits` lists them.
- The app reads the schema mark that game release 0.8.4 writes into each save, and refuses a save of a schema version it does not read.
- The built-in schema is now the one of game release 0.8.4.

Downloads:

- Mac: `Bosman-Editor-0.2.0-mac.dmg`, for macOS 11 and later, Apple silicon and Intel. Signed and notarised by Apple.
- Windows: `Bosman-Editor-0.2.0-windows-x64.zip`, for 64-bit Windows 10 and later. Unzip it and start `bosman-editor.exe`. It is not signed yet, so Windows SmartScreen may ask: click More info, then Run anyway.
- Linux: `Bosman-Editor-0.2.0-x86_64.AppImage`, for x86-64 systems with glibc 2.35 or later. Make it executable and start it.

`SHA256SUMS` holds the checksum of each file.

## 0.1.0

This is the Scout beta, the first release of Bosman Editor. It searches the players, staff and clubs of a CM 01/02 Bosman Edition save or database. It only reads, and it never changes a save.

It needs Bosman Edition 0.8.3 or later. Those game releases put `schema.json` in the game folder, and the app reads every save through it. A game without it is refused with a message.

- The app finds the game by itself and shows what it found: the game app on a Mac, the install folder on Windows, the game's AppImage on Linux. You can also choose the game app, the AppImage or the game folder.
- When the app finds no game, it uses the `schema.json` of game release 0.8.3 that it holds, and says so in the window. A game's own `schema.json` always comes first.

- Search players, staff or teams with filters on any value, including the hidden ones such as consistency, important matches and the personality values.
- Sort by one or more columns, and choose and move the columns.
- See a player's details, with the attributes in four groups and the values the game never shows.
- Compare two players side by side.
- Contracts: the weekly wage the game shows, the end date, release clauses and their fee, and loans.
- Save searches and run them again.
- Export the results to a CSV file, or to a scout list that the game's Short List loads.
- A command line, `bosman-editor-cli`, does the same searches and prints any record of a save.

Downloads:

- Mac: `Bosman-Editor-0.1.0-mac.dmg`, for macOS 11 and later, Apple silicon and Intel. Signed and notarised by Apple.
- Windows: `Bosman-Editor-0.1.0-windows-x64.zip`, for 64-bit Windows 10 and later. Unzip it and start `bosman-editor.exe`. It is not signed yet, so Windows SmartScreen may ask: click More info, then Run anyway.
- Linux: `Bosman-Editor-0.1.0-x86_64.AppImage`, for x86-64 systems with glibc 2.35 or later. Make it executable and start it.

`SHA256SUMS` holds the checksum of each file.
