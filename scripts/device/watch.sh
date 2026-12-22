#!/bin/sh
# Watches what the bridge says: its status topic, the answers to panelstatus, its LWT and the arm state.
# Never the in topic (it carries codes), and not status/raw unless asked (the debug build's raw frames can
# carry zone and user labels).
#
#   watch.sh start [--raw]   start watching in the background
#   watch.sh mark            the place in the log to show from later:  m=$(watch.sh mark)
#   watch.sh show [mark]     what arrived (since the mark): status messages as they are, with the test user's
#                            name as <test-user>; of other topics only the topic and the payload's size;
#                            of status/raw only the lines that time something (otp-check)
#   watch.sh stop            stop watching and remove the log
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
eval "$(python3 "$here/config.py" --shell)"
log="$PARADOX_STATE_DIR/watch.log"
pid="$PARADOX_STATE_DIR/watch.pid"

case "${1:-}" in
  start)
    [ -n "$PARADOX_BROKER" ] || { echo "PARADOX_BROKER isn't set (see config.py)" >&2; exit 2; }
    [ ! -f "$pid" ] || kill "$(cat "$pid")" 2>/dev/null || true
    raw=""
    [ "${2:-}" != "--raw" ] || raw="$PARADOX_TOPIC/status/raw"
    : > "$log"
    if [ -n "$PARADOX_BROKER_CA" ]; then
      nohup mosquitto_sub -h "$PARADOX_BROKER" -p "$PARADOX_BROKER_PORT" --cafile "$PARADOX_BROKER_CA" \
        -u "$PARADOX_BROKER_USER" -P "$(tr -d '\n' < "$PARADOX_DEV_DIR/.paradox-mqtt")" \
        -t "$PARADOX_TOPIC/status" -t "$PARADOX_TOPIC/status/PanelStatus0" -t "$PARADOX_TOPIC/status/ZoneStatus" \
        -t "$PARADOX_TOPIC/status/+/PanelStatus1" -t "$PARADOX_TOPIC/LWT" -t "$PARADOX_TOPIC/hassio/Arm/+" \
        ${raw:+-t "$raw"} -F '%I %t %p' >> "$log" 2>"$PARADOX_STATE_DIR/watch.err" &
    else
      nohup mosquitto_sub -h "$PARADOX_BROKER" -p "$PARADOX_BROKER_PORT" \
        -u "$PARADOX_BROKER_USER" -P "$(tr -d '\n' < "$PARADOX_DEV_DIR/.paradox-mqtt")" \
        -t "$PARADOX_TOPIC/status" -t "$PARADOX_TOPIC/status/PanelStatus0" -t "$PARADOX_TOPIC/status/ZoneStatus" \
        -t "$PARADOX_TOPIC/status/+/PanelStatus1" -t "$PARADOX_TOPIC/LWT" -t "$PARADOX_TOPIC/hassio/Arm/+" \
        ${raw:+-t "$raw"} -F '%I %t %p' >> "$log" 2>"$PARADOX_STATE_DIR/watch.err" &
    fi
    echo $! > "$pid"
    sleep 2
    if kill -0 "$(cat "$pid")" 2>/dev/null; then echo "watching"; else echo "not watching:"; cat "$PARADOX_STATE_DIR/watch.err"; exit 1; fi
    ;;
  mark)
    wc -l < "$log" | tr -d ' '
    ;;
  show)
    name="$(tr -d '\n' < "$PARADOX_DEV_DIR/.paradox-test-user-name" | tr 'A-Z' 'a-z')"
    tail -n +"$(( ${2:-0} + 1 ))" "$log" | awk -v name="$name" '{
      ts = substr($1, 12, 8); topic = $2; payload = $0; sub(/^[^ ]+ [^ ]+ ?/, "", payload)
      if (topic ~ /\/status\/raw$/) { if (payload ~ /otp-check/) { sub(/ t=[0-9]+:.*/, "", payload); print ts, topic, payload } }
      else if (topic ~ /\/status$/ || topic ~ /\/LWT$/) { gsub(name, "<test-user>", payload); print ts, topic, payload }
      else print ts, topic, "(" length(payload) " bytes)"
    }'
    ;;
  stop)
    [ ! -f "$pid" ] || kill "$(cat "$pid")" 2>/dev/null || true
    rm -f "$pid" "$log" "$PARADOX_STATE_DIR/watch.err"
    echo "stopped"
    ;;
  *)
    sed -n '2,12p' "$0"; exit 2
    ;;
esac
