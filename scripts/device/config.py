#!/usr/bin/env python3
"""Where the bridge under test is, and the secrets made for testing it. Shared by the scripts in this folder.

Nothing of an installation is in the repo. Addresses come from a file outside it, ~/.paradox-dev/device.env
(lines NAME=value), or from the environment, which wins:

  PARADOX_BOARD         the bridge's address or host name       (default: paradox32ctl.local)
  PARADOX_TOPIC         its MQTT topic prefix, the Hostname     (default: paradox32CTL)
  PARADOX_BROKER        the MQTT broker's address
  PARADOX_BROKER_PORT   its port                                (default: 8883)
  PARADOX_BROKER_USER   the MQTT user name
  PARADOX_BROKER_CA     the certificate the broker's is checked against (PEM file); without it, no TLS
  PARADOX_DEV_DIR       the folder with the test secrets        (default: ~/.paradox-dev)

The secrets are single files in that folder (see AGENTS.md). They are read here and handed on, never printed.

  config.py --shell     prints the settings as shell assignments, for: eval "$(python3 config.py --shell)"
"""
import os
import shlex
import sys

DEFAULTS = {
    "PARADOX_BOARD": "paradox32ctl.local",
    "PARADOX_TOPIC": "paradox32CTL",
    "PARADOX_BROKER": "",
    "PARADOX_BROKER_PORT": "8883",
    "PARADOX_BROKER_USER": "",
    "PARADOX_BROKER_CA": "",
    "PARADOX_DEV_DIR": "~/.paradox-dev",
}

# The files in PARADOX_DEV_DIR
PORTAL_PASSWORD = ".paradox-brigde-portal-key"
MQTT_PASSWORD = ".paradox-mqtt"
OTA_PASSWORD = ".paradox-ota-password"
USER_NAME = ".paradox-test-user-name"
USER_PANEL_CODE = ".paradox-test-user-alarm-code"
USER_KEY = ".paradox-test-user-totp-secret"


def dev_dir():
    return os.path.expanduser(os.environ.get("PARADOX_DEV_DIR", DEFAULTS["PARADOX_DEV_DIR"]))


def settings():
    values = dict(DEFAULTS)
    path = os.path.join(dev_dir(), "device.env")
    if os.path.exists(path):
        with open(path) as f:
            for line in f:
                line = line.strip()
                if line and not line.startswith("#") and "=" in line:
                    name, value = line.split("=", 1)
                    if name.strip() in DEFAULTS:
                        values[name.strip()] = value.strip().strip("'\"")
    for name in DEFAULTS:
        if name in os.environ:
            values[name] = os.environ[name]
    for name in ("PARADOX_BROKER_CA", "PARADOX_DEV_DIR"):
        if values[name]:
            values[name] = os.path.expanduser(values[name])
    return values


def secret(name):
    """What a file of the test secrets holds, without its line end. Hand it on, don't print it."""
    path = os.path.join(dev_dir(), name)
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        sys.exit("Missing: %s (see AGENTS.md: ask the user, don't look for another one)" % path)


def state_dir():
    """A private folder for what the scripts keep between calls (the watcher's log, the last step used)."""
    path = os.path.join(dev_dir(), "state")
    os.makedirs(path, mode=0o700, exist_ok=True)
    return path


if __name__ == "__main__":
    if sys.argv[1:] == ["--shell"]:
        for name, value in settings().items():
            print("%s=%s" % (name, shlex.quote(value)))
        print("PARADOX_STATE_DIR=%s" % shlex.quote(state_dir()))
    else:
        print(__doc__)
