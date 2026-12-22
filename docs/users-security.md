# Users with one-time codes: what they protect, and what they don't

The bridge's users (the portal's **Users** page, see the README) let a command carry the one-time code of an
authenticator app instead of a user code of the panel:

```json
{"user":"anna","otp":"123456","Command":"arm","Subcommand":"0"}
```

This page lists the security risks of that feature as it is built, what limits each of them, and what the
owner of a bridge can do. It is about this feature only; the README's Security section covers the rest.

## What gets better

- **The panel code stays in the bridge.** Without users, every command carries a code that also works at the
  keypad, for as long as nobody changes it. It crosses the MQTT connection, the broker, Home Assistant and
  whatever sends the command (a chat with a bot, for example), and it is in every log on that way. With users,
  what travels is a code that works once, for about a minute, for one user of the bridge.
- **What was seen can't be sent again.** A code that the bridge accepted is refused from then on: for another
  command, after a restart, and when the clock is set back.
- **A user can be limited.** Each user has its own list of what it may do (a user that may only arm, or only
  read the status), on top of what the panel allows the user code.
- **Guessing is slow and visible.** Wrong codes lock the user, and each one is reported on the status topic.

## What it relies on

| It relies on | Because |
|---|---|
| The board itself | It holds the panel codes and the authenticator keys. Whoever reads its flash or replaces its firmware has them. |
| The portal and its password | Users are made there, and commands with a panel code are switched on and off there. |
| The broker and what can read the in topic | A code is good for any command of its user until the bridge has used it. |
| The phone with the authenticator app | Whoever has its codes is the user. |
| The bridge's clock (NTP) | A code is checked against the time. |

## The risks, most important first

### 1. The bridge now keeps panel codes

Before, a panel code passed through the bridge's memory and was cleared. Now the code of every user is kept on
the flash (`/users.json`), with the authenticator key. Both are encrypted with a key of the board, so a copy of
the file, or the file on another board, is useless. That is not protection against someone who gets at the
board itself:

- **Over OTA.** Until an update password is set on the portal's Updates page, anyone on the network can flash a
  firmware of their own, and that firmware can read the board's secret and open every user's record. What they
  get are panel codes that work at the keypad, not just the ability to send commands. With a password, an
  update needs it. Nothing counts wrong tries, though, and someone who listens to an update can try passwords
  against what they heard: a short or guessable password is little better than none.
- **With the board in hand.** The whole flash can be read over USB, the board's secret included (the chip's
  flash encryption isn't used).
- **After a crash.** The core keeps a memory image of a crash in the flash. If the crash happens in the moment
  a command is checked, a code can be in it. It takes the same access as above to read.

What to do: **set an update password** (the Updates page), long and random, before you add users. Give the
bridge **panel users of its own**, never your own or the master code, and give those panel users on the panel no
more than they need. Mount the board inside the protected area.

### 2. The portal is plain HTTP

The panel code and the key are typed into the portal, and a key the bridge makes is shown there once. All of it
crosses the network unencrypted, as the portal password does. Someone listening on the network at that moment
has the panel code and the key; someone who has the portal password can open the portal.

What someone in the portal can do with the users: add a user (which takes a valid panel code to be of use),
remove users, end a lock, and switch commands with a panel code on again. What they can't: read a code or a
key, or take a user over. Every change to a user takes the panel code again and saves the code that was typed,
so a new key or more rights never come with the saved code. The portal also doesn't say whether a typed code
is the saved one.

What to do: set users up from a wired or otherwise trusted connection. The portal over HTTPS exists on the
branch `feature/portal-https`; with it merged, enter codes and keys over HTTPS only.

### 3. A one-time code isn't tied to its command

The code proves who sends a command, not which command. Whoever sees a code **before the bridge has used it**
can use it for any command that user may run:

- Someone who reads the in topic at the broker, or the unencrypted MQTT connection, sees the code at the same
  time as the bridge. In the normal case the bridge uses it first, and theirs is refused as used.
- If the message **never reaches the bridge** (the bridge is restarting, off Wi-Fi, or its queue is full: MQTT
  delivers these messages once, without a second try), the code stays good for up to 90 seconds for whoever saw
  it. Someone who can hold messages back (the broker, something between Home Assistant and the broker) can do
  that on purpose and send "disarm" with the code of an "arm".

Authenticator apps can't sign a command, so this comes with the method. What limits it: the user's rights, and
the minute the code lives.

What to do: use the encrypted MQTT connection and switch the unencrypted one off. In the broker's access
control list, let only Home Assistant write the in topic and only the bridge read it. Give "Disarm" only to
users who need it; a user for a routine that arms at night needs "Arm" alone.

### 4. Commands with a panel code are still allowed

After an update nothing changes: commands with a panel code run as before, because Home Assistant's alarm panel
sends them. As long as they do, the codes still travel wherever they are used, and someone who can write the in
topic can still try panel codes (the panel's keypad lockout is what limits that).

What to do: once everything that sends commands uses one-time codes, untick "Run commands with a panel code
too" on the Users page. An older firmware flashed onto the board doesn't know the switch and runs them again.

### 5. Guessing a code

A code has six digits, and three are right at any time (the current one, the one before and the one after):
a guess hits with a chance of 3 in 1,000,000. Five wrong codes within 60 minutes lock the user for 3 hours.
Someone who stays below that gets 4 tries an hour, 96 a day: a chance of about 0.03 % per day, or about 10 %
if they keep it up for a whole year against one user. Every one of those tries is a
`user or one-time code not accepted` message on the status topic.

- The count of wrong codes and the lock are kept in memory. **A restart clears both.** Someone who can restart
  the bridge gets five tries per restart. That takes access to the board, to OTA or to the portal, which are
  worse in themselves (risks 1 and 2).
- Someone in the portal can end a lock, but only together with a panel code, which is then the one saved.
  Without the right code, the user they unlocked no longer works.

What to do: have Home Assistant notify you about the status messages `one-time code not accepted` and
`User locked`. To make guessing slower, in `main.h`: `UserOtpStepsAhead 0` (two right codes instead of three; a
phone whose clock is ahead then fails near the half minute), a longer `UserOtpAttemptWindowSeconds` (with 10800,
4 tries per 3 hours: about 3 % per year), fewer `UserOtpAttempts`.

### 6. The lock can be used against the user

Five wrong codes with a user's name lock that user for 3 hours, and that can be repeated for as long as
someone can write the in topic. The status topic shows the names (`"user":"anna"` in the answers). The user
then can't send commands; the keypad works, and so do commands with a panel code if they are allowed.

This is the price of the lock, and the reason it ends by itself and in the portal. Without it, risk 5 has no
limit. What to do: the access control list (who may write the in topic), and the notification from risk 5.

### 7. The clock

The bridge takes the time from NTP, which nothing signs. Someone on the network who answers in its place can
set the bridge's clock.

- **Ahead or back by more than a minute:** right codes stop working, and each try counts as a wrong one, up to
  the lock. No remote control until the clock is right again.
- **Back, to send an old code again:** refused. A used code stays used whatever the clock says, also across a
  restart, and so does every code from clearly before the newest one accepted for anybody.
- **Back, to revive a code that never reached the bridge** (risk 3): works only as long as no newer code was
  accepted from anybody since, and takes both the old message and the clock.
- **No time at all** (no NTP after a start): no user's command runs; the status topic says so.

### 8. The phone is the whole proof

The code shows that the sender has the authenticator's key, nothing more. If the app is on the same phone that
sends the command (a chat with a bot), that phone, unlocked, is all it takes to disarm. Someone who takes over
only the chat account, without the phone's authenticator, gets nowhere.

What to do: an authenticator app with a lock of its own, and rights per user (risk 3).

### 9. A wrong panel code saved for a user

The bridge doesn't know whether a saved panel code is right until a command uses it (and the portal must not
tell, see risk 2). With a wrong code, every command of that user is a failed login at the panel, and those
count toward the panel's keypad lockout. It is one per command, each needing a fresh one-time code, and the
status topic reports `Problem connecting to panel`. After changing a code at the keypad, save the user again.

### 10. Smaller points

- **What stays in memory.** A user's record is open for about 4 ms per command and cleared after it. The web
  server keeps a posted form (with a typed code and key) until the next request, as it does with the portal
  password; the page that shows a new key passes through the network buffers.
- **What the status topic tells.** User names, which user's command was accepted, and locks. It isn't retained.
  The answer to a name that doesn't exist is the same as to a wrong code, but it comes a few milliseconds
  sooner, so names can be told apart by someone who measures. Names are not meant to be secret.
- **The browser.** It may offer to save the typed panel code or key as a password. Decline.
- **One command per code.** A second command needs the app's next code (up to 30 s later). This is the "works
  once" rule, not a fault, but automations that send two commands in a row have to know it.
- **If `/users.json` can't be read** (damaged flash), the bridge runs no command at all until the Users page is
  saved: it can't know whether commands with a panel code were switched off. The same when the bridge's file
  system doesn't mount at a start: it is left as it is, never made new, so the portal stays locked and no
  command runs until a start at which it mounts. The keypad is not affected.
- **A users file is replaced only by one that is whole.** A save reads the new file back from the flash before
  the old one goes, so a full flash can't leave the users cut off.
- **Flash wear.** One small write per accepted code and at most one per 30 seconds; wrong codes write nothing.
- **SHA-1.** The apps' standard (HMAC-SHA1) is what the bridge speaks. SHA-1's known weakness is about
  collisions, which HMAC with a secret key doesn't depend on. The bridge's own SHA-1 is checked against the
  test vectors of RFC 2202, 4226 and 6238 in the unit tests, and once more at every start.

## What the design does about them

- Codes and keys are sealed per user (AES-256-GCM, key bound to the board), opened only while a command of that
  user is checked, and never given back by the portal or over MQTT. A record doesn't open under another user's
  name or with other rights than it was saved with.
- A used code stays used: the newest accepted time step is written to the flash before the command runs, and
  if that write fails, the command doesn't run.
- A wrong code, a name that doesn't exist and a malformed code get the same answer.
- A command that the user may not run uses the code up anyway, so it can't be sent again with another command.
- A locked user costs the bridge nothing: nothing is opened or computed.
- The lock runs on the bridge's running time, not on the clock.
- A message with `user` never falls back to its `password`.
- Every change to a user takes the panel code again; the saved one is never carried into a changed user.
- The Users page isn't offered on the setup access point (whose Wi-Fi password is in the source code).

## Recommended set-up, in this order

1. An update password, long and random (the Updates page).
2. Panel users made for the bridge, with the least the panel lets you give them.
3. The encrypted MQTT connection only, and an access control list: Home Assistant writes the in topic, the
   bridge reads it, nobody else.
4. Users with narrow rights: "Disarm" only where it is needed.
5. A notification in Home Assistant for wrong codes and locks.
6. Commands with a panel code switched off, as soon as nothing needs them.
7. Codes and keys entered over a trusted connection, and over HTTPS once the portal has it.

## Follow-ups that would lower the risks (not built)

- **A switch that turns OTA off altogether**, and a count of wrong update passwords: the update password is
  checked by the Arduino core, which has neither (risk 1).
- **The portal over HTTPS** (`feature/portal-https`): closes risk 2 on the network.
- **Home Assistant's alarm panel with one-time codes.** The discovery message could make the entity send
  `user` and `otp` (the code typed into the alarm card), so commands with a panel code can be switched off
  without losing the card (risk 4).
- **The lock and the count of wrong codes kept across restarts** (risk 5). Left out on purpose so far: it
  means a write to the flash for wrong codes, which anyone who can write the in topic could cause at will.
- **A stop after a failed panel login** for a user's saved code, until the user is saved again (risk 9).
- **A QR code** for a key the bridge makes, instead of typing 32 characters.
