#!/bin/sh
set -eu

REPO="${1:-.}"
LAUNCHER="$REPO/packaging/kobo/launch.sh"
TEST_ROOT="$(mktemp -d /tmp/kobicards-launcher-test.XXXXXX)"

cleanup() {
  case "$TEST_ROOT" in
    /tmp/kobicards-launcher-test.*) rm -rf -- "$TEST_ROOT" ;;
    *) printf '%s\n' "refusing unsafe cleanup: $TEST_ROOT" >&2 ;;
  esac
}
trap cleanup EXIT INT TERM

mkdir -p "$TEST_ROOT/data" "$TEST_ROOT/fonts" "$TEST_ROOT/logs"
printf '%s\n' '#!/bin/sh' 'exit 0' > "$TEST_ROOT/kobicards"
chmod +x "$TEST_ROOT/kobicards"
: > "$TEST_ROOT/data/kobicards.db"
: > "$TEST_ROOT/fonts/NotoSans-Regular.ttf"
: > "$TEST_ROOT/fonts/NotoSansCJKjp-Regular.otf"

set +e
KOBICARDS_APP_DIR="$TEST_ROOT" \
KOBICARDS_WRITE_PROBE_DIR=/proc/sys \
KOBICARDS_NICKEL_RESTART=/bin/true \
KOBICARDS_VERIFY_NICKEL_RESTART=0 \
KOBICARDS_SYNC_CMD=/bin/true \
sh "$LAUNCHER"
READONLY_STATUS=$?
set -e
test "$READONLY_STATUS" -eq 73
grep -q 'storage_read_only nickel_stopped=0' "$TEST_ROOT/logs/launcher.log"
printf '%s\n' "PASS storage guard"

KOBICARDS_APP_DIR="$TEST_ROOT" \
KOBICARDS_WRITE_PROBE_DIR="$TEST_ROOT" \
KOBICARDS_NICKEL_RESTART=/bin/true \
KOBICARDS_VERIFY_NICKEL_RESTART=0 \
KOBICARDS_SYNC_CMD=/bin/true \
sh "$LAUNCHER"
grep -q 'event=app_exit detail=status=0' "$TEST_ROOT/logs/launcher.log"
printf '%s\n' "PASS clean app exit"

printf '%s\n' '#!/bin/sh' 'sleep 20' > "$TEST_ROOT/kobicards"
chmod +x "$TEST_ROOT/kobicards"
set +e
KOBICARDS_APP_DIR="$TEST_ROOT" \
KOBICARDS_WRITE_PROBE_DIR="$TEST_ROOT" \
KOBICARDS_NICKEL_RESTART=/bin/true \
KOBICARDS_VERIFY_NICKEL_RESTART=0 \
KOBICARDS_STARTUP_TIMEOUT=1 \
KOBICARDS_MONITOR_INTERVAL=1 \
KOBICARDS_SYNC_CMD=/bin/true \
sh "$LAUNCHER"
STARTUP_STATUS=$?
set -e
test "$STARTUP_STATUS" -eq 124
grep -q 'event=watchdog_timeout detail=startup' "$TEST_ROOT/logs/launcher.log"
printf '%s\n' "PASS startup watchdog"

printf '%s\n' '#!/bin/sh' 'printf "1\n" > "$KOBICARDS_HEARTBEAT_FILE"' 'sleep 20' \
  > "$TEST_ROOT/kobicards"
chmod +x "$TEST_ROOT/kobicards"
set +e
KOBICARDS_APP_DIR="$TEST_ROOT" \
KOBICARDS_WRITE_PROBE_DIR="$TEST_ROOT" \
KOBICARDS_NICKEL_RESTART=/bin/true \
KOBICARDS_VERIFY_NICKEL_RESTART=0 \
KOBICARDS_STARTUP_TIMEOUT=2 \
KOBICARDS_HEARTBEAT_TIMEOUT=1 \
KOBICARDS_MONITOR_INTERVAL=1 \
KOBICARDS_SYNC_CMD=/bin/true \
sh "$LAUNCHER"
HEARTBEAT_STATUS=$?
set -e
test "$HEARTBEAT_STATUS" -eq 124
grep -q 'event=watchdog_timeout detail=heartbeat' "$TEST_ROOT/logs/launcher.log"
printf '%s\n' "PASS heartbeat watchdog"

printf '%s\n' '#!/bin/sh' 'while :; do sleep 1; done' > "$TEST_ROOT/kobicards"
chmod +x "$TEST_ROOT/kobicards"
: > "$TEST_ROOT/logs/launcher.log"
KOBICARDS_APP_DIR="$TEST_ROOT" \
KOBICARDS_WRITE_PROBE_DIR="$TEST_ROOT" \
KOBICARDS_NICKEL_RESTART=/bin/true \
KOBICARDS_VERIFY_NICKEL_RESTART=0 \
KOBICARDS_STARTUP_TIMEOUT=20 \
KOBICARDS_MONITOR_INTERVAL=1 \
KOBICARDS_SYNC_CMD=/bin/true \
sh "$LAUNCHER" &
LAUNCHER_PID=$!
I=0
while ! grep -q 'event=launcher_start' "$TEST_ROOT/logs/launcher.log" 2>/dev/null &&
      [ "$I" -lt 20 ]; do
  sleep 1
  I=$((I + 1))
done
kill -TERM "$LAUNCHER_PID"
set +e
wait "$LAUNCHER_PID"
TERM_STATUS=$?
set -e
test "$TERM_STATUS" -eq 143
grep -q 'event=launcher_signal detail=terminate' "$TEST_ROOT/logs/launcher.log"
grep -q 'event=nickel_restart detail=start' "$TEST_ROOT/logs/launcher.log"
test ! -d /tmp/kobicards.lock
printf '%s\n' "PASS signal cleanup"

ORPHAN_LOCK="$TEST_ROOT/orphan.lock"
mkdir "$ORPHAN_LOCK"
sleep 20 &
ORPHAN_APP_PID=$!
printf '%s\n' 999999 > "$ORPHAN_LOCK/launcher.pid"
printf '%s\n' "$ORPHAN_APP_PID" > "$ORPHAN_LOCK/app.pid"
: > "$TEST_ROOT/logs/launcher.log"
set +e
KOBICARDS_APP_DIR="$TEST_ROOT" \
KOBICARDS_LOCK_DIR="$ORPHAN_LOCK" \
KOBICARDS_WRITE_PROBE_DIR="$TEST_ROOT" \
KOBICARDS_NICKEL_RESTART=/bin/true \
KOBICARDS_VERIFY_NICKEL_RESTART=0 \
KOBICARDS_SYNC_CMD=/bin/true \
sh "$LAUNCHER"
ORPHAN_STATUS=$?
set -e
test "$ORPHAN_STATUS" -eq 75
kill "$ORPHAN_APP_PID"
wait "$ORPHAN_APP_PID" 2>/dev/null || true
grep -q "event=already_running detail=app_pid=$ORPHAN_APP_PID" \
  "$TEST_ROOT/logs/launcher.log"
test -d "$ORPHAN_LOCK"
printf '%s\n' "PASS orphan app lock"
