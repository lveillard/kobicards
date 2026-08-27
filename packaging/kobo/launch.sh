#!/bin/sh
set -u

ROOT="${KOBICARDS_APP_DIR:-/mnt/onboard/.adds/kobicards}"
APP="$ROOT/kobicards"
DATABASE="$ROOT/data/kobicards.db"
PRIMARY_FONT="$ROOT/fonts/NotoSans-Regular.ttf"
FALLBACK_FONT="$ROOT/fonts/NotoSansCJKjp-Regular.otf"
LOG="$ROOT/logs/launcher.log"
FALLBACK_LOG="${KOBICARDS_FALLBACK_LOG:-/tmp/kobicards-launcher.log}"
APP_FALLBACK_LOG="${KOBICARDS_APP_FALLBACK_LOG:-/tmp/kobicards.log}"
WRITE_PROBE_DIR="${KOBICARDS_WRITE_PROBE_DIR:-$ROOT}"
NICKEL_RESTART="${KOBICARDS_NICKEL_RESTART:-/mnt/onboard/.adds/koreader/nickel.sh}"
REBOOT_CMD="${KOBICARDS_REBOOT_CMD:-/sbin/reboot}"
SYNC_CMD="${KOBICARDS_SYNC_CMD:-sync}"
HEARTBEAT="${KOBICARDS_HEARTBEAT_FILE:-/tmp/kobicards-heartbeat.$$}"
LOCK="${KOBICARDS_LOCK_DIR:-/tmp/kobicards.lock}"
STARTUP_TIMEOUT="${KOBICARDS_STARTUP_TIMEOUT:-30}"
HEARTBEAT_TIMEOUT="${KOBICARDS_HEARTBEAT_TIMEOUT:-30}"
MONITOR_INTERVAL="${KOBICARDS_MONITOR_INTERVAL:-2}"
VERIFY_NICKEL_RESTART="${KOBICARDS_VERIFY_NICKEL_RESTART:-1}"
APP_PID=""
NICKEL_STOPPED=0
LOCK_HELD=0
CLEANING=0
FORCE_REBOOT=0

case "$STARTUP_TIMEOUT" in ''|*[!0-9]*) STARTUP_TIMEOUT=30 ;; esac
case "$HEARTBEAT_TIMEOUT" in ''|*[!0-9]*) HEARTBEAT_TIMEOUT=30 ;; esac
case "$MONITOR_INTERVAL" in ''|*[!0-9]*) MONITOR_INTERVAL=2 ;; esac
[ "$STARTUP_TIMEOUT" -gt 0 ] || STARTUP_TIMEOUT=30
[ "$HEARTBEAT_TIMEOUT" -gt 0 ] || HEARTBEAT_TIMEOUT=30
[ "$MONITOR_INTERVAL" -gt 0 ] || MONITOR_INTERVAL=2

log() {
  LINE="$(date '+%Y-%m-%dT%H:%M:%S%z') event=$1 detail=${2:-}"
  printf '%s\n' "$LINE" >> "$LOG" 2>/dev/null ||
    printf '%s\n' "$LINE" >> "$FALLBACK_LOG" 2>/dev/null || true
}

storage_is_writable() {
  PROBE="$WRITE_PROBE_DIR/.kobicards-write-probe-$$"
  (umask 077 && : > "$PROBE" && rm -f "$PROBE") 2>/dev/null
}

replay_fallback_logs() {
  for FALLBACK in "$FALLBACK_LOG" "$APP_FALLBACK_LOG"; do
    [ -s "$FALLBACK" ] || continue
    {
      printf '%s\n' "$(date '+%Y-%m-%dT%H:%M:%S%z') event=log_replay detail=$(basename "$FALLBACK")"
      cat "$FALLBACK"
    } >> "$LOG" 2>/dev/null && rm -f "$FALLBACK"
  done
}

nickel_running() { pidof nickel >/dev/null 2>&1; }

app_running() {
  CHECK_PID="$1"
  kill -0 "$CHECK_PID" 2>/dev/null || return 1
  PROCESS_STATE="$(awk '{ print $3 }' "/proc/$CHECK_PID/stat" 2>/dev/null || true)"
  [ "$PROCESS_STATE" != "Z" ]
}

stop_app() {
  [ -n "$APP_PID" ] || return 0
  STOP_PID="$APP_PID"
  kill -TERM "$STOP_PID" 2>/dev/null || true
  I=0
  while app_running "$STOP_PID" && [ "$I" -lt 25 ]; do
    usleep 200000 2>/dev/null || sleep 1
    I=$((I + 1))
  done
  if app_running "$STOP_PID"; then
    log app_term_timeout "pid=$STOP_PID action=kill"
    kill -KILL "$STOP_PID" 2>/dev/null || true
    I=0
    while app_running "$STOP_PID" && [ "$I" -lt 10 ]; do
      usleep 200000 2>/dev/null || sleep 1
      I=$((I + 1))
    done
  fi
  if app_running "$STOP_PID"; then
    log app_unkillable "pid=$STOP_PID"
    return 1
  fi
  wait "$STOP_PID" 2>/dev/null || true
  APP_PID=""
  return 0
}

restart_nickel() {
  nickel_running && return 0
  log nickel_restart start
  if [ -x "$NICKEL_RESTART" ]; then
    "$NICKEL_RESTART" >> "$APP_FALLBACK_LOG" 2>&1 || true
  elif [ -x /etc/init.d/on-animator.sh ]; then
    /etc/init.d/on-animator.sh >> "$APP_FALLBACK_LOG" 2>&1 || true
  fi
  [ "$VERIFY_NICKEL_RESTART" = "1" ] || return 0
  I=0
  while ! nickel_running && [ "$I" -lt 60 ]; do
    usleep 250000 2>/dev/null || sleep 1
    I=$((I + 1))
  done
  if nickel_running; then
    log nickel_ready primary
    return 0
  fi
  if [ -x /etc/init.d/on-animator.sh ]; then
    log nickel_restart fallback
    /etc/init.d/on-animator.sh >> "$APP_FALLBACK_LOG" 2>&1 || true
    I=0
    while ! nickel_running && [ "$I" -lt 20 ]; do
      usleep 250000 2>/dev/null || sleep 1
      I=$((I + 1))
    done
  fi
  nickel_running
}

cleanup() {
  [ "$CLEANING" -eq 0 ] || return
  CLEANING=1
  trap - EXIT INT TERM HUP QUIT
  stop_app || FORCE_REBOOT=1
  rm -f "$HEARTBEAT" 2>/dev/null || true
  if [ "$LOCK_HELD" -eq 1 ]; then
    rm -f "$LOCK/launcher.pid" "$LOCK/app.pid" 2>/dev/null || true
    rmdir "$LOCK" 2>/dev/null || true
  fi
  if [ "$NICKEL_STOPPED" -eq 1 ] && [ "$FORCE_REBOOT" -eq 0 ]; then
    restart_nickel || FORCE_REBOOT=1
  fi
  if [ "$FORCE_REBOOT" -eq 1 ]; then
    log recovery_failed reboot
    "$SYNC_CMD" 2>/dev/null || true
    "$REBOOT_CMD" >/dev/null 2>&1 &
  fi
  storage_is_writable && replay_fallback_logs
}

trap cleanup EXIT
trap 'log launcher_signal terminate; stop_app || FORCE_REBOOT=1; exit 143' INT TERM HUP QUIT

mkdir -p "$ROOT/logs" "$ROOT/data" || exit 73
chmod +x "$APP" 2>/dev/null || true
if [ ! -x "$APP" ] || [ ! -r "$DATABASE" ] ||
   [ ! -r "$PRIMARY_FONT" ] || [ ! -r "$FALLBACK_FONT" ]; then
  log preflight_failed missing_asset
  exit 127
fi
if ! storage_is_writable; then
  log preflight_failed "storage_read_only nickel_stopped=0"
  exit 73
fi
replay_fallback_logs

if ! mkdir "$LOCK" 2>/dev/null; then
  OLD_LAUNCHER_PID="$(cat "$LOCK/launcher.pid" 2>/dev/null || true)"
  OLD_APP_PID="$(cat "$LOCK/app.pid" 2>/dev/null || true)"
  case "$OLD_LAUNCHER_PID" in ''|*[!0-9]*) OLD_LAUNCHER_PID="" ;; esac
  case "$OLD_APP_PID" in ''|*[!0-9]*) OLD_APP_PID="" ;; esac
  if [ -n "$OLD_APP_PID" ] && app_running "$OLD_APP_PID"; then
    log already_running "app_pid=$OLD_APP_PID"
    exit 75
  fi
  if [ -n "$OLD_LAUNCHER_PID" ] && app_running "$OLD_LAUNCHER_PID"; then
    log already_running "launcher_pid=$OLD_LAUNCHER_PID"
    exit 75
  fi
  rm -f "$LOCK/launcher.pid" "$LOCK/app.pid" 2>/dev/null || true
  rmdir "$LOCK" 2>/dev/null || true
  mkdir "$LOCK" 2>/dev/null || exit 75
fi
LOCK_HELD=1
printf '%s\n' "$$" > "$LOCK/launcher.pid"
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
"$SYNC_CMD" 2>/dev/null || true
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
rm -f /tmp/nickel-hardware-status "$HEARTBEAT" 2>/dev/null || true

KOBICARDS_HEARTBEAT_FILE="$HEARTBEAT" "$APP" "$ROOT" >> "$APP_FALLBACK_LOG" 2>&1 &
APP_PID=$!
printf '%s\n' "$APP_PID" > "$LOCK/app.pid"
READY=0
STARTUP_POLLS=0
STALE_POLLS=0
LAST=""
MAX_STARTUP_POLLS=$(( (STARTUP_TIMEOUT + MONITOR_INTERVAL - 1) / MONITOR_INTERVAL ))
MAX_HEARTBEAT_POLLS=$(( (HEARTBEAT_TIMEOUT + MONITOR_INTERVAL - 1) / MONITOR_INTERVAL ))
WATCHDOG_STATUS=0
while app_running "$APP_PID"; do
  sleep "$MONITOR_INTERVAL"
  VALUE="$(sed -n '1p' "$HEARTBEAT" 2>/dev/null || true)"
  CHANGED=0
  case "$VALUE" in
    ''|*[!0-9]*) ;;
    *)
      if [ "$READY" -eq 0 ]; then
        READY=1
        LAST="$VALUE"
        CHANGED=1
        log app_ready "pid=$APP_PID"
      elif [ "$VALUE" != "$LAST" ]; then
        LAST="$VALUE"
        CHANGED=1
      fi
      ;;
  esac
  if [ "$READY" -eq 0 ]; then
    STARTUP_POLLS=$((STARTUP_POLLS + 1))
    if [ "$STARTUP_POLLS" -ge "$MAX_STARTUP_POLLS" ]; then
      log watchdog_timeout startup
      WATCHDOG_STATUS=124
      break
    fi
  else
    [ "$CHANGED" -eq 1 ] && STALE_POLLS=0 || STALE_POLLS=$((STALE_POLLS + 1))
    if [ "$STALE_POLLS" -ge "$MAX_HEARTBEAT_POLLS" ]; then
      log watchdog_timeout heartbeat
      WATCHDOG_STATUS=124
      break
    fi
  fi
done

if [ "$WATCHDOG_STATUS" -ne 0 ]; then
  stop_app || FORCE_REBOOT=1
  STATUS="$WATCHDOG_STATUS"
else
  wait "$APP_PID"
  STATUS=$?
  APP_PID=""
fi
log app_exit "status=$STATUS"
exit "$STATUS"
