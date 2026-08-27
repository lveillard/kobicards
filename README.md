# Kobicards

Kobicards is an experimental, stylus-first spaced-repetition app for Kobo
Libra Colour. A card is a concept with any subset of a deck's layers; a study
profile selects one or more input layers and one or more independently rated
output layers.

The project is alpha software. Storage may be wiped until the first beta.

## Architecture

`kobicards.db` is the only persistent source of truth. Its nine tables own app
preferences, decks, layers, concepts, cells, study profiles, profile layers,
review states and append-only review events. Text, positioned elements and ink
belong to the same cell and commit atomically. Missing review state means New.

The product is split into reusable core/UI code and platform adapters:

```text
core/                 SQLite repository, domain rules and scene codec
app/                  reducer, renderer and Kobo platform
simulator/            host panel and interaction tests
uitest/web/            disposable UX laboratory; never a behavior SSOT
tools/                 deterministic seed/build tooling
third_party/           pinned SQLite and stb sources
```

Kobo and the host simulator must consume the same events, geometry, renderer
and database. The simulator models a desired framebuffer and a visible e-ink
panel, so tests detect changed pixels outside submitted refresh regions.

## Build and test

```powershell
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
build\Release\kc_seed.exe build\kobicards-seed.sqlite `
  app\assets\data\japanese_starter.tsv `
  app\assets\data\biology_cell_demo.tsv
node uitest/web/smoke.test.mjs
```

Cross-compilation and packaging are intentionally allowed only after the host
gates pass. Hardware remains mandatory for digitizer latency, palm rejection,
Kaleido colour, HWTCON waveforms, suspend, USB and power-loss recovery.

## Licensing

Kobicards code is MIT licensed. SQLite is public domain; stb retains its
upstream licence. Dataset and font terms are recorded beside those assets.
