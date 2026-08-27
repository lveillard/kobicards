# Architecture decision

The database schema in `core/src/kc_db.c` is the executable architecture.
This file records only decisions that cannot be expressed as constraints.

- The current scheduler is `output-component` version 4. FSRS is a later,
  independently evaluated change; persistence and algorithm do not cut over
  together.
- Profile rename and cadence changes preserve state. Input changes increment
  `task_revision` and reset active states. Output changes preserve common
  outputs, remove retired states and leave new outputs without a row.
- Timestamps are UTC milliseconds. `study_day` is captured on each event so a
  later timezone or clock change cannot rewrite historical daily quotas.
- Entities referenced by review events are archived, not reused. Explicit
  whole-deck deletion is the only destructive cascade.
- Scene format v1 stores bounded ink strokes in logical screen coordinates
  with stable stroke IDs and a CRC. Positioned text and shapes are not part of
  the current format.
- Sessions are ephemeral. Links and named reusable views get tables only when
  those features exist.
