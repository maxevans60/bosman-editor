# Changes

## 0.1.0

The Scout beta, the first download of Bosman Editor. It searches the players, staff and clubs of a CM 01/02 Bosman Edition save or database, and only reads: it never changes a save.

It needs Bosman Edition 0.8.3 or later. Those game releases put `schema.json` in the game folder, and the app reads every save through it. A game folder without it is refused with a message.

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
