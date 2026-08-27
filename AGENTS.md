# Agent contract

Read `README.md`, then run the host build and tests before changing code.

## Non-negotiable architecture

- SQLite is the only persistent SSOT. Do not add TSV/JSON/INI state, journals,
  shadow stores, compatibility readers or dual writers.
- The alpha supports only the current `application_id` and `user_version`.
  Unknown schemas are preserved and rejected; they are never silently reset.
- All writes go through `core/src/kc_db.c` and a named transactional use case.
  UI, platform and simulator code must not call `sqlite3_*`.
- Stable integer IDs are identities. Labels, names, ordinals and
  `canonical_key` are editable attributes, never identities.
- A study profile is N inputs plus N outputs. Learning state belongs to
  `(concept, profile, output layer)`. No masks or positional slots in storage.
- `cells` owns implementation, text, scene, visibility, order and revision.
  An existing empty cell is valid and editable; a missing cell is absent.
- A rating, band change and their events commit together. Undo is append-only
  and idempotent.
- Platform code only translates devices to canonical events and presents
  refresh requests. Domain, geometry, hit-testing and rendering are shared.
- Never perform SQLite I/O during pointer movement. Persist after pen-up or a
  lifecycle boundary.

## Required checks

Run before every commit:

```powershell
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
node uitest/web/smoke.test.mjs
```

Launcher changes also require `packaging/kobo/test-launcher.sh` in Alpine;
packaging or installer changes require `packaging/kobo/test-installer.ps1`.

Changes to data or schema must also regenerate a seed and pass full integrity,
foreign-key and semantic checks. Changes to rendering must include a host
scenario or golden. Changes to refresh behavior must pass the dirty-region
contract. Device releases additionally require the hardware checklist in the
root README.

## Repository hygiene

- Prefer code, types, constraints and tests over prose. Keep only README,
  AGENTS and legally required asset notices unless a new ADR is unavoidable.
- Do not commit binaries, databases, logs, credentials, device backups,
  generated packages or third-party projects.
- New dependencies require a pinned version, licence record and justification.
- No `v2`, `v6`, `native`, `legacy`, `compat` or migration suffixes in domain
  names. Schema versioning belongs only to SQLite `user_version`.
- Delete superseded code in the same cutover. Alpha data is wiped rather than
  carried through compatibility layers.
