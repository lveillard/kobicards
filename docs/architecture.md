# Architecture decision

The database schema in `core/src/kc_db.c` is the executable architecture.
This file records only decisions that cannot be expressed as constraints.

- The current scheduler is `output-component` version 4. FSRS is a later,
  independently evaluated change; persistence and algorithm do not cut over
  together.
- Profile rename preserves state. Input changes increment `task_revision` and
  reset active states. Output changes preserve common
  outputs, remove retired states and leave new outputs without a row.
- Timestamps are UTC milliseconds. `study_day` is captured on each event so a
  later timezone or clock change cannot rewrite historical daily quotas.
- Entities referenced by review events are archived, not reused. Explicit
  whole-deck deletion is the only destructive cascade.
- Scene format v1 stores bounded ink strokes in logical screen coordinates
  with stable stroke IDs and a CRC. `cells` keeps the authoritative text plus
  its normalized placement; the scene never duplicates searchable text.
- A layer defines the default editor mode for newly implemented cells. Each
  cell owns its actual text, stylus or mixed mode, so cards may implement the
  same semantic layer differently without changing the deck definition.
- Layer organization is deck-owned and has at most two levels. A root is
  either content or a non-content group; only content roots and group children
  may own cells or participate in study profiles.
- Card editing is a staged use case. Layer content, visibility and the card's
  focus/stack preference commit together; Cancel reloads the persisted card.
- Sessions are ephemeral. Links and named reusable views get tables only when
  those features exist.
