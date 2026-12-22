# Scripts for testing on a device

Helpers for trying the portal and the commands on a real bridge, with secrets that were made for testing.
They are for the person (or agent) developing the firmware, not part of what the bridge needs.

Nothing of an installation is in these files. Where the bridge and the broker are comes from a file outside
the repo, `~/.paradox-dev/device.env`, and the secrets are single files in that folder (their names are in
`AGENTS.md`). No script prints a password, a panel code, a key or a one-time code.

```
# ~/.paradox-dev/device.env
PARADOX_BOARD=<the bridge's address>            # default: paradox32ctl.local
PARADOX_TOPIC=paradox32CTL                      # the Hostname in src/main.h
PARADOX_BROKER=<the broker's address>
PARADOX_BROKER_PORT=8883
PARADOX_BROKER_USER=<MQTT user name>
PARADOX_BROKER_CA=~/.paradox-dev/broker-ca.pem  # what the broker's certificate is checked against; leave out for no TLS
```

Needs Python 3 and the Mosquitto clients (`mosquitto_pub`, `mosquitto_sub`).

| Script | What it does |
|---|---|
| `portal.py` | Unlocks the portal, does one thing, and leaves it locked: show the Status or the Users page, add, change or remove a user, switch commands with a panel code, set or remove the update password. `portal.py --help` lists it all. |
| `otp.py` | One command of the test user as JSON, with a one-time code computed from the test key: the current one, the one before or after, the last one again, a wrong one. |
| `send.sh` | Publishes a command to the in topic: with a one-time code (through `otp.py`), with the test panel code, or a plain-text setting. |
| `watch.sh` | Collects what the bridge answers (status topic, `panelstatus` answers, LWT, arm state) in the background and shows it, with the test user's name masked. Never the in topic. |
| `config.py` | What the others share: the settings above and the secret files. |

A round with a one-time code:

```sh
scripts/device/watch.sh start
python3 scripts/device/otp.py --wait          # until a new 30 s step has begun
m=$(scripts/device/watch.sh mark)
scripts/device/send.sh panelstatus 0          # in the test user's name
scripts/device/send.sh panelstatus 0 --same   # the same code again: "already used"
sleep 3; scripts/device/watch.sh show "$m"
scripts/device/watch.sh stop
```

Things to keep in mind:

- The scripts send what they are told. `panelstatus`, `armstate` and `readzones` only read; everything else
  changes the panel, and is for the owner to ask for (`AGENTS.md`, "Working with the live panel").
- Wrong one-time codes count: the fifth within an hour locks the test user for three hours.
  `portal.py change --may <rights> --unlock` ends the lock.
- Wrong portal passwords count too: after five, the portal makes the next try wait.
- A save in the portal locks it; a save of settings (the Updates or the MQTT page) restarts the bridge.
- What the scripts keep between calls (the watcher's log, the last time step used, a key the bridge made) is
  in `~/.paradox-dev/state`. `watch.sh stop` removes the log.
