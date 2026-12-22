#!/bin/sh
# Sends one message to the bridge's in topic. Nothing of it is printed.
#
#   send.sh panelstatus 0 [otp.py options]   in the test user's name, with a one-time code (see otp.py)
#   send.sh --code panelstatus 0             with the test user's panel code ("password")
#   send.sh --text ota=0                     a plain-text setting
#
# Read-only commands are panelstatus (0 and 1), armstate and readzones. Anything else changes the panel: send
# it only when the user asked for it (see AGENTS.md, "Working with the live panel").
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
eval "$(python3 "$here/config.py" --shell)"
[ -n "$PARADOX_BROKER" ] || { echo "PARADOX_BROKER isn't set (see config.py)" >&2; exit 2; }
[ $# -ge 1 ] || { sed -n '2,10p' "$0"; exit 2; }

case "$1" in
  --code)
    printf '{"password":"%s","Command":"%s","Subcommand":"%s"}' \
      "$(tr -d '\n' < "$PARADOX_DEV_DIR/.paradox-test-user-alarm-code")" "$2" "${3:-0}" ;;
  --text)
    printf '%s' "$2" ;;
  *)
    python3 "$here/otp.py" "$@" ;;
esac | if [ -n "$PARADOX_BROKER_CA" ]; then
  mosquitto_pub -h "$PARADOX_BROKER" -p "$PARADOX_BROKER_PORT" --cafile "$PARADOX_BROKER_CA" \
    -u "$PARADOX_BROKER_USER" -P "$(tr -d '\n' < "$PARADOX_DEV_DIR/.paradox-mqtt")" -t "$PARADOX_TOPIC/in" -s
else
  mosquitto_pub -h "$PARADOX_BROKER" -p "$PARADOX_BROKER_PORT" \
    -u "$PARADOX_BROKER_USER" -P "$(tr -d '\n' < "$PARADOX_DEV_DIR/.paradox-mqtt")" -t "$PARADOX_TOPIC/in" -s
fi
