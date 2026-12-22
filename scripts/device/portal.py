#!/usr/bin/env python3
"""A client for the bridge's portal, for tests on a device with the test secrets (see config.py).

It unlocks the portal with the portal password, does one thing and leaves the portal locked. It never prints a
password, a panel code or a key: the test user's name shows as <test-user>, anything that looks like a key as
<key>, and a password field that has a value in a page is reported, not shown.

  portal.py status                        the Status page: uptime, free memory, notes
  portal.py show                          the Users page: notes, users, what is ticked
  portal.py add --may 5                   add the test user (name, panel code and key from the files)
  portal.py add --name tmp --may 5 --key new    a user whose key the bridge makes. The key, shown once, is
                                                kept in the state folder as made-key (for otp.py --key-file)
  portal.py change --may 5,7 [--unlock] [--key new|keep|file] [--no-code]
  portal.py remove [--name tmp]
  portal.py options --panel-codes on|off  whether commands with a panel code run
  portal.py updates --look                the Updates page: is an update password saved?
  portal.py updates --from-file           set the update password from the test secrets
  portal.py updates --remove              remove it
  portal.py login-only                    does the portal password still open the portal?

--may takes the numbers of the rights: 0 Disarm, 1 Arm, 2 Arm stay, 3 Arm sleep, 4 Bypass zones, 5 Read the
status, 6 Switch outputs, 7 Set the panel clock. --name, --code and a --key text replace what the files give
(to try what the page refuses). A save locks the portal; saving settings restarts the bridge.

A wrong portal password counts: after five, the portal makes the next try wait.
"""
import html
import http.cookiejar
import os
import re
import sys
import urllib.error
import urllib.parse
import urllib.request

import config

SETTINGS = config.settings()
BOARD = "http://" + SETTINGS["PARADOX_BOARD"]
KEY_SHAPE = re.compile(r"\b(?:[A-Z2-7]{4} ){3,}[A-Z2-7]{1,4}\b")
TEST_USER = None

opener = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(http.cookiejar.CookieJar()))


def safe(text):
    text = KEY_SHAPE.sub("<key>", text)
    return text.replace(TEST_USER, "<test-user>") if TEST_USER else text


def request(path, fields=None):
    """The page at path (posted with fields, if any): where it ended up, and its text."""
    data = urllib.parse.urlencode(fields).encode() if fields is not None else None
    try:
        with opener.open(urllib.request.Request(BOARD + path, data=data), timeout=30) as response:
            return response.geturl(), response.read().decode("utf-8", "replace")
    except urllib.error.HTTPError as error:
        return error.geturl(), error.read().decode("utf-8", "replace")


def notes(page):
    return [safe(html.unescape(re.sub(r"<[^>]+>", "", note)))
            for note in re.findall(r'<p class="note[^"]*"[^>]*>(.*?)</p>', page, re.S)]


def token_of(page):
    found = re.search(r'name="token" value="([0-9a-f]+)"', page)
    return found.group(1) if found else None


def login():
    url, page = request("/login", {"portal_password": config.secret(config.PORTAL_PASSWORD)})
    if url.rstrip("/").endswith("/login") or "Unlock the portal" in page or not token_of(request("/")[1]):
        sys.exit("The portal didn't unlock: %s" % (notes(page) or "no note on the page"))


def lock(token):
    request("/lock", {"token": token})


def page_with_token(path):
    url, page = request(path)
    token = token_of(page)
    if not token:
        sys.exit("No such page for an unlocked portal: %s %s" % (path, notes(page)))
    return page, token


def secrets_in(page):
    """Password fields that carry a value: there must be none."""
    return re.findall(r'type="password" name="(\w+)"[^>]*value="[^"]+', page)


def show_users(page):
    footer = re.search(r"<footer>(.*?)</footer>", page)
    menu = re.search(r"<nav>.*?</nav>", page, re.S)
    print("  footer:", footer.group(1) if footer else "?")
    print("  menu:", re.findall(r'<a href="[^"]*"[^>]*>(.*?)</a>', menu.group(0)) if menu else [])
    for note in notes(page):
        print("  note:", note)
    for card in page.split('<section class="card">')[1:]:
        title = safe(html.unescape(re.search(r"<h2>(.*?)</h2>", card).group(1)))
        ticked = re.findall(r'name="(may\d|panel_codes|user_\w+)" value="1" checked', card)
        fields = ["%s:%s" % (name, "saved" if "leave empty to keep" in rest else "empty")
                  for name, rest in re.findall(r'type="password" name="(\w+)"([^>]*)>', card)]
        print("  card %-32s ticked=%s fields=%s%s" %
              ("[" + title + "]", ticked, fields, "  A SECRET IS IN THE PAGE" if secrets_in(card) else ""))


def post(path, fields):
    """Post one of the page's forms and say what the portal answered."""
    page, token = page_with_token(path)
    url, answer = request(path, dict(fields, token=token))
    saved = "<h1>Saved</h1>" in answer
    print("  ->", "SAVED" if saved else "REJECTED", notes(answer))
    made = KEY_SHAPE.search(html.unescape(answer))
    if made:
        key_path = os.path.join(config.state_dir(), "made-key")
        with open(os.open(key_path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w") as f:
            f.write(made.group(0))
        print("  (the bridge showed a key it made: %d characters; kept in %s)" %
              (len(made.group(0).replace(" ", "")), key_path))
    if not saved:
        lock(token_of(answer) or token)
    return saved


def option(options, name, default=None):
    return options[options.index(name) + 1] if name in options else default


def main():
    global TEST_USER
    if len(sys.argv) < 2 or sys.argv[1] in ("-h", "--help"):
        print(__doc__)
        return
    action, options = sys.argv[1], sys.argv[2:]
    TEST_USER = config.secret(config.USER_NAME).lower()
    login()

    if action == "login-only":
        page, token = page_with_token("/")
        print("  unlocked")
        lock(token)
    elif action == "status":
        page, token = page_with_token("/")
        facts = dict(re.findall(r"<dt>(.*?)</dt><dd>(.*?)</dd>", page))
        print("  running for:", facts.get("Running for"), "| free memory:", facts.get("Free memory"))
        for note in notes(page):
            print("  note:", note)
        lock(token)
    elif action == "show":
        page, token = page_with_token("/users")
        show_users(page)
        lock(token)
    elif action == "options":
        post("/users", {"form": "options", **({"panel_codes": "1"} if option(options, "--panel-codes") == "on" else {})})
    elif action == "updates":
        page, token = page_with_token("/updates")
        print("  update password: %s%s" % ("saved" if "leave empty to keep" in page else "none",
                                         "  A SECRET IS IN THE PAGE" if secrets_in(page) else ""))
        if "--look" in options:
            lock(token)
            return
        fields = {"ota_password": ""}
        if "--from-file" in options:
            fields["ota_password"] = config.secret(config.OTA_PASSWORD)
        elif "--password" in options:
            fields["ota_password"] = option(options, "--password")
        if "--remove" in options:
            fields["ota_password_clear"] = "1"
        post("/updates", fields)
    elif action in ("add", "change", "remove"):
        key = option(options, "--key", "file" if action == "add" else "keep")
        fields = {"form": "add" if action == "add" else "change", "user": option(options, "--name", TEST_USER)}
        fields.update({"may" + bit: "1" for bit in option(options, "--may", "").split(",") if bit})
        if action != "remove" and "--no-code" not in options:
            fields["user_code"] = option(options, "--code", config.secret(config.USER_PANEL_CODE))
        fields["user_key"] = (config.secret(config.USER_KEY) if key == "file" else "" if key in ("keep", "new") else key)
        if action != "add" and key == "new":
            fields["user_newkey"] = "1"
        if "--unlock" in options:
            fields["user_unlock"] = "1"
        if action == "remove":
            fields["user_remove"] = "1"
        post("/users", fields)
    else:
        sys.exit("Not an action: %s (see --help)" % action)


main()
