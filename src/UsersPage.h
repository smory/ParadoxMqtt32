// The portal's Users page: the bridge's users (BridgeUsers.h), whose commands carry a one-time code instead of
// a panel code.
//
// The page is several forms, each saved on its own:
// - one that says whether commands with a panel code still run;
// - one per user: what the user may do, a new panel code, a new key, unlock, remove;
// - one that adds a user.
//
// A panel code and a key go into the bridge and never come out again: the page shows neither, also not right
// after they were typed. The one exception is a key that the bridge made itself: it is shown once, on the page
// that confirms the save, because it has to be typed into the authenticator app.
//
// Every change to a user takes the user's panel code again, and saves that one. So the saved code is of no use
// to someone who got into the portal without knowing it: a new key or more rights for a user come with the
// code that was typed, never with the saved one.
#ifndef USERS_PAGE_H
#define USERS_PAGE_H

#include "Portal.h"

// The page, for addPortalPage().
PortalPage* usersPage();

#endif
