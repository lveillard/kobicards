# SQLite amalgamation used by Kobicards

- Version: 3.53.4 (`3530400`)
- Archive: `sqlite-amalgamation-3530400.zip`
- Downloaded: 2026-08-26
- Source: <https://www.sqlite.org/2026/sqlite-amalgamation-3530400.zip>
- Official SHA3-256:
  `628a44cfe82c66aed1ccbbe85a562d2e33ebe64b3288981ed76285612227934e`
- Status: SQLite is in the public domain: <https://www.sqlite.org/copyright.html>

Only `sqlite3.c`, `sqlite3.h` and `sqlite3ext.h` are vendored. Kobicards compiles
the engine single-threaded with runtime extension loading omitted; the app is
the database's only process.
