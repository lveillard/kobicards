# Kobicards

Kobicards is an experimental, stylus-first spaced-repetition app for Kobo
Libra Colour. A card is a concept with any subset of a deck's layers; a study
profile selects one or more input layers and one or more independently rated
output layers.

The project is alpha software. Storage may be wiped until the first beta.

## Architecture

`kobicards.db` is the only persistent source of truth. Its eight tables own
decks, layers, concepts, cells, study profiles, profile layers, review states
and append-only review events. Text and versioned ink scenes
belong to the same cell and commit atomically. Layers provide authoring
defaults; each card cell independently chooses text, stylus or mixed editing.
Decks may organize content layers under optional one-level groups without
giving those groups language-specific meaning. Missing review state means New.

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
podman run --rm -v "${PWD}:/workspace:ro" alpine:3.22 `
  sh /workspace/packaging/kobo/test-launcher.sh /workspace
```

Cross-compilation and packaging are intentionally allowed only after the host
gates pass. Hardware remains mandatory for digitizer latency, palm rejection,
Kaleido colour, HWTCON waveforms, suspend, USB and power-loss recovery.

The Kobo artifact uses the KOReader `2025.05` cross-toolchain, mounted
read-only at `/toolchain`:

```powershell
podman run --rm -v "C:\path\to\Projects:/workspace" `
  -v "C:\path\to\arm-kobo-linux-gnueabihf:/toolchain:ro" `
  docker.io/library/ubuntu:24.04 `
  sh /workspace/kobicards/tools/build-kobo.sh /workspace
tools\package-kobo.ps1
packaging\kobo\test-installer.ps1
dist\kobicards\install-kobo.ps1 -Kobo D:\
```

The installer publishes the generated `.adds/kobicards` directory, verifies
the binary copy, preserves the previous alpha, and owns this NickelMenu item:

```text
menu_item:main:Kobicards:cmd_spawn:quiet:/bin/sh /mnt/onboard/.adds/kobicards/launch.sh
```

The launcher owns the Nickel handoff, single-instance lock, heartbeat watchdog
and recovery. Runtime and launcher logs rotate under `.adds/kobicards/logs`,
fall back to `/tmp` when onboard storage is unavailable, and never contain card
content.

## Licensing

Kobicards code is MIT licensed. SQLite is public domain; stb and the vendored
Tabler Icons subset retain their upstream licences. Dataset and font terms are
recorded beside those assets.
