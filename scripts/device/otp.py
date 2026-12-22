#!/usr/bin/env python3
"""Writes one command of the test user as JSON to stdout, for send.sh (or a pipe into mosquitto_pub -s).

Nothing else is printed: neither the key nor the one-time code. The time step that was used (a number, no
secret) is kept, so that --same sends the very same code again.

  otp.py panelstatus 0               the current code
  otp.py panelstatus 0 --offset -1   the code of the 30 s before (+1: of the next 30 s)
  otp.py panelstatus 0 --same        the code of the last call again
  otp.py panelstatus 0 --wrong       a code that is none of the user's codes around now
  otp.py panelstatus 0 --user bob    the test user's code under another name
  otp.py panelstatus 0 --number      the code as a JSON number (its leading zeros are lost)
  otp.py panelstatus 0 --key-file F  the code of another key (Base32 text in file F), with --user
  otp.py --wait                      only wait until a new 30 s step has just begun

Wrong codes count: the fifth within an hour locks the user for three hours (the Users page ends the lock).
"""
import base64
import hashlib
import hmac
import json
import os
import struct
import sys
import time

import config


def code_of(key, step):
    digest = hmac.new(key, struct.pack(">Q", step), hashlib.sha1).digest()
    at = digest[-1] & 15
    return "%06d" % ((struct.unpack(">I", digest[at:at + 4])[0] & 0x7FFFFFFF) % 1000000)


def option(options, name):
    return options[options.index(name) + 1] if name in options else None


def main():
    args = sys.argv[1:]
    if not args or args[0] in ("-h", "--help"):
        print(__doc__)
        return
    if args[0] == "--wait":
        # Until a moment after a new step began: a code sent then has nearly its whole time ahead of it
        while not 1.0 <= time.time() % 30 <= 4.0:
            time.sleep(0.2)
        return
    command, subcommand, options = args[0], args[1], args[2:]
    step_file = os.path.join(config.state_dir(), "last-step")

    if option(options, "--key-file"):
        with open(option(options, "--key-file")) as f:
            text = f.read()
    else:
        text = config.secret(config.USER_KEY)
    text = text.strip().replace(" ", "").replace("-", "").rstrip("=").upper()
    key = base64.b32decode(text + "=" * (-len(text) % 8))
    name = option(options, "--user") or config.secret(config.USER_NAME)

    step = int(time.time()) // 30 + int(option(options, "--offset") or 0)
    if "--same" in options:
        with open(step_file) as f:
            step = int(f.read())
    otp = code_of(key, step)
    if "--wrong" in options:
        near = {code_of(key, step + d) for d in range(-3, 4)}
        otp = next(c for c in ("%06d" % n for n in range(424242, 424300)) if c not in near)
    else:
        with open(step_file, "w") as f:
            f.write(str(step))
    sys.stdout.write(json.dumps({"user": name, "otp": int(otp) if "--number" in options else otp,
                                 "Command": command, "Subcommand": subcommand}))


main()
