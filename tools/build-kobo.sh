#!/bin/sh
set -eu

PROJECTS_ROOT="${1:-/workspace}"
REPO="$PROJECTS_ROOT/kobicards"
TOOLCHAIN="${KOBICARDS_TOOLCHAIN:-${2:-/toolchain}}"
CC="$TOOLCHAIN/bin/arm-kobo-linux-gnueabihf-gcc"
STRIP="$TOOLCHAIN/bin/arm-kobo-linux-gnueabihf-strip"
READELF="$TOOLCHAIN/bin/arm-kobo-linux-gnueabihf-readelf"
SYSROOT="$TOOLCHAIN/arm-kobo-linux-gnueabihf/sysroot"
OUT="$REPO/build-kobo/kobicards"

mkdir -p "$REPO/build-kobo"
if [ ! -x "$CC" ]; then
  echo "Kobo compiler not found: $CC" >&2
  echo "Set KOBICARDS_TOOLCHAIN or pass the toolchain directory as argument 2." >&2
  exit 2
fi
"$CC" --sysroot="$SYSROOT" -O3 -pipe -std=gnu11 -Wall -Wextra -Werror \
  -Wno-error=stringop-overread -Wno-unused-function \
  -fno-strict-aliasing -ffunction-sections -fdata-sections \
  -I"$REPO/core/include" -I"$REPO/app/include" \
  -I"$REPO/third_party/sqlite" -I"$REPO/third_party/stb" \
  -DSQLITE_DQS=0 -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION \
  -DSQLITE_OMIT_SHARED_CACHE -DSQLITE_DEFAULT_FOREIGN_KEYS=1 \
  -DSQLITE_DEFAULT_MEMSTATUS=0 -static -Wl,--gc-sections -o "$OUT" \
  "$REPO/third_party/sqlite/sqlite3.c" \
  "$REPO/core/src/kc_db.c" "$REPO/core/src/kc_ink.c" \
  "$REPO/core/src/kc_scene.c" "$REPO/core/src/kc_scheduler.c" \
  "$REPO/app/src/kc_app.c" "$REPO/app/src/kc_icons.c" \
  "$REPO/app/src/kc_keyboard.c" \
  "$REPO/app/src/kc_ui.c" \
  "$REPO/app/platform/kobo/kobo_main.c" -lrt -lm
"$STRIP" "$OUT"
"$READELF" -h "$OUT" | grep -E 'Class:|Data:|Machine:|Type:'
ls -l "$OUT"
