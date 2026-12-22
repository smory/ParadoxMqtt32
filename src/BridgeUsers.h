// The bridge's users (lib/UserCore/UserStore.h): who may send commands with a one-time code instead of a panel
// code, and what each of them may do. Set on the portal's Users page (UsersPage.h).
//
// Kept in two places:
// - /users.json: the users (name, rights, and the panel code and authenticator key sealed with the board's
//   key) and whether commands with a panel code still run. Like the zone settings and unlike the broker
//   settings, a save is used at once, without a restart: saveUsers() replaces the users in one step.
// - NVS: the newest time step a one-time code was accepted for, written before the command runs. With it a
//   used code stays used after a restart, also when the clock is then set back. It is written at most once
//   per 30 seconds, and only for a code that was right, so nobody can wear the flash out with wrong ones.
//
// What the checks count per user (wrong codes, the lock) is kept in memory only: a restart forgets it.
//
// Nothing is computed ahead of a command: a user's record is opened and the codes of the few time steps
// around now are computed when a command names that user, and cleared right after. Measured on an ESP32: about
// 4 ms, and 9 ms with the write to the flash for a code that is new; under 0.1 ms for a name that is no user's.
// Codes computed ahead would have to be kept, with the keys open, and be made again every 30 seconds for
// every user, used or not.
#ifndef BRIDGE_USERS_H
#define BRIDGE_USERS_H

#include <UserStore.h>

// Read /users.json and the newest used time step. Call once at start, after loadSettings() (which mounts the
// file system) and deviceCryptoBegin().
void loadUsers();

// The users in use.
const usercore::Users& bridgeUsers();

// Write the users to /users.json and, once they are written, use them. False when the file couldn't be
// written: then nothing changed, neither the file nor the users in use.
bool saveUsers(const usercore::Users& next);

// True when there is a /users.json that can't be read, or the file system isn't available at this start
// (flashFilesAvailable()). Then there are no users, and commands with a panel code don't run either (whether
// they were switched off is not known), until the Users page is saved.
bool usersFileUnreadable();

// How many users have a sealed record that doesn't open on this board.
size_t unreadableUserCount();

// False: commands with a panel code ("password") are not run.
bool panelCodeCommandsAllowed();

// Why no one-time code can be checked right now, as the end of a status message ("the bridge has no time
// yet"); NULL when they can be checked.
const char* userCommandsProblem();

// Seconds since the bridge started: what a user's lock is counted in.
uint32_t bridgeUptimeSeconds();

// Check the one-time code of a user's command, now (see usercore::Users::checkOtp). Only while
// userCommandsProblem() is NULL. Clear the answer after use: it can hold the user's panel code.
usercore::OtpAnswer checkUserOtp(const char* name, const char* otp, uint8_t command);

#endif
