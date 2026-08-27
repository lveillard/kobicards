#!/bin/sh
set -u

ROOT="/mnt/onboard/.adds/kobicards"
APP="$ROOT/kobicards"
LOG="$ROOT/logs/launcher.log"
FALLBACK_LOG="/tmp/kobicards-launcher.log"
HEARTBEAT="/tmp/kobicards-heartbeat.$$"
LOCK="/tmp/kobicards.lock"
APP_PID=""
NICKEL_STOPPED=0
LOCK_HELD=0
CLEANING=0

log() {
  LINE="$(date '+%Y-%m-%dT%H:%M:%S%z') event=$1 detail=${2:-}"
  printf '%s\n' "$LINE" >> "$LOG" 2>/dev/null ||
    printf '%s\n' "$LINE" >> "$FALLBACK_LOG" 2>/dev/null || true
}

nickel_running() { pidof nickel >/dev/null 2>&1; }

stop_app() {
  [ -n "$APP_PID" ] || return 0
  kill -TERM "$APP_PID" 2>/dev/null || true
  I=0
  while kill -0 "$APP_PID" 2>/dev/null && [ "$I" -lt 25 ]; do
    usleep 200000 2>/dev/null || sleep 1
    I=$((I + 1))
  done
  if kill -0 "$APP_PID" 2>/dev/null; then
    log app_term_timeout "pid=$APP_PID"
    kill -KILL "$APP_PID" 2>/dev/null || true
  fi
  wait "$APP_PID" 2>/dev/null || true
  APP_PID=""
}

restart_nickel() {
  nickel_running && return 0
  log nickel_restart start
  if [ -x /mnt/onboard/.adds/koreader/nickel.sh ]; then
    /mnt/onboard/.adds/koreader/nickel.sh >> "$FALLBACK_LOG" 2>&1 || true
  elif [ -x /etc/init.d/on-animator.sh ]; then
    /etc/init.d/on-animator.sh >> "$FALLBACK_LOG" 2>&1 || true
  fi
  I=0
  while ! nickel_running && [ "$I" -lt 60 ]; do
    usleep 250000 2>/dev/null || sleep 1
    I=$((I + 1))
  done
  nickel_running
}

cleanup() {
  [ "$CLEANING" -eq 0 ] || return
  CLEANING=1
  trap - EXIT INT TERM HUP QUIT
  stop_app
  rm -f "$HEARTBEAT" 2>/dev/null || true
  if [ "$LOCK_HELD" -eq 1 ]; then
    rm -f "$LOCK/pid" 2>/dev/null || true
    rmdir "$LOCK" 2>/dev/null || true
  fi
  if [ "$NICKEL_STOPPED" -eq 1 ] && ! restart_nickel; then
    log recovery_failed reboot
    sync
    /sbin/reboot >/dev/null 2>&1 &
  fi
}

trap cleanup EXIT
trap 'log launcher_signal terminate; exit 143' INT TERM HUP QUIT

mkdir -p "$ROOT/logs" "$ROOT/data" || exit 73
chmod +x "$APP" 2>/dev/null || true
if [ ! -x "$APP" ] || [ ! -r "$ROOT/data/kobicards.db" ] ||
   [ ! -r "$ROOT/fonts/NotoSans-Regular.ttf" ] ||
   [ ! -r "$ROOT/fonts/NotoSansCJKjp-Regular.otf" ]; then
  log preflight_failed missing_asset
  exit 127
fi
PROBE="$ROOT/.write-probe.$$"
if ! (umask 077 && : > "$PROBE" && rm -f "$PROBE") 2>/dev/null; then
  log preflight_failed storage_read_only
  exit 73
fi
if ! mkdir "$LOCK" 2>/dev/null; then
  OLD_PID="$(cat "$LOCK/pid" 2>/dev/null || true)"
  if [ -n "$OLD_PID" ] && kill -0 "$OLD_PID" 2>/dev/null; then
    log already_running "pid=$OLD_PID"
    exit 75
  fi
  rm -f "$LOCK/pid" 2>/dev/null || true
  rmdir "$LOCK" 2>/dev/null || true
  mkdir "$LOCK" 2>/dev/null || exit 75
fi
LOCK_HELD=1
printf '%s\n' "$$" > "$LOCK/pid"
if [ -f "$LOG" ] && [ "$(wc -c < "$LOG")" -gt 1048576 ]; then
  mv -f "$LOG" "$LOG.1"
fi

if nickel_running; then
  NICKEL_PID="$(pidof -s nickel 2>/dev/null || true)"
  if [ -n "$NICKEL_PID" ] && [ -r "/proc/$NICKEL_PID/environ" ]; then
    NICKEL_ENV="$(tr '\000' '\n' < "/proc/$NICKEL_PID/environ" 2>/dev/null |
      grep -E '^(DBUS_SESSION_BUS_ADDRESS|NICKEL_HOME|WIFI_MODULE|LANG|INTERFACE|PLATFORM|PRODUCT)=' || true)"
    [ -z "$NICKEL_ENV" ] || export $NICKEL_ENV
  fi
fi

log launcher_start "schema=1"
sync
NICKEL_STOPPED=1
killall -q -TERM nickel hindenburg sickel fickel strickel fontickel adobehost foxitpdf iink 2>/dev/null || true
I=0
while nickel_running && [ "$I" -lt 40 ]; do
  usleep 100000 2>/dev/null || sleep 1
  I=$((I + 1))
done
if nickel_running; then
  log nickel_stop_failed timeout
  exit 74
fi

rm -f "$HEARTBEAT"
KOBICARDS_HEARTBEAT_FILE="$HEARTBEAT" "$APP" "$ROOT" >> "$FALLBACK_LOG" 2>&1 &
APP_PID=$!
READY=0
STALE=0
LAST=""
while kill -0 "$APP_PID" 2>/dev/null; do
  sleep 2
  VALUE="$(sed -n '1p' "$HEARTBEAT" 2>/dev/null || true)"
  if [ -n "$VALUE" ] && [ "$VALUE" != "$LAST" ]; then
    if [ "$READY" -eq 0 ]; then
      log app_ready "pid=$APP_PID"
      READY=1
    fi
    LAST="$VALUE"
    STALE=0
  else
    STALE=$((STALE + 1))
  fi
  LIMIT=10
  [ "$READY" -eq 1 ] && LIMIT=8
  if [ "$STALE" -ge "$LIMIT" ]; then
    log watchdog_timeout "ready=$READY stale_polls=$STALE"
    stop_app
    exit 124
  fi
done
wait "$APP_PID"
STATUS=$?
APP_PID=""
log app_exit "status=$STATUS"
exit "$STATUS"
