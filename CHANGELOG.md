# Changes

## Unreleased

- Edit mode on the command line: `--set` changes players, staff, non-players, clubs, finance balances and contracts, and writes a new save next to yours. Every value is checked against the range the game keeps to, and one refused change stops them all. `--list-edits` lists the fields. Edits need game release 0.8.4 or later.
- `--move` moves a player to another club. It changes both squads, his contract and his staff record in one new save, and refuses a move that would put him in a squad that holds him already (the cause of the `match_man..cpp 1225` box), a player on loan, and a player with an offer open in the game.
- `--set` with `--database` edits a database before a new game: players, staff, non-players, and the reputation and training facilities of clubs. The edited database goes to a new folder in the game's `Databases` folder, which the game lists as a custom database, and the database you edit stays as it is. The ranges are those of a database, which a new game starts from: `--list-edits` lists them.
- The app reads the schema mark that game release 0.8.4 writes into each save, and refuses a save of a schema version it does not read.
- The built-in schema is now the one of game release 0.8.4.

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
