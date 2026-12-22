// Request header helpers for the portal.
#ifndef PORTAL_HTTP_H
#define PORTAL_HTTP_H

#include <stddef.h>

namespace portal {

// The value of a cookie in a Cookie header ("a=1; sid=abc"). False when it is missing or longer than out can hold.
bool cookieValue(const char* header, const char* name, char* out, size_t outSize);

// True when a Host header names one of these hosts (names or IP addresses), ignoring case and a port.
//
// The portal only answers requests addressed to the board itself. Any other host means a phone checking for a
// captive portal, or a web page that pointed its own domain at the board to reach the portal through the
// visitor's browser (DNS rebinding); both get redirected to the board's address.
bool hostMatches(const char* hostHeader, const char* const* hosts, size_t count);

// True when a Host header names what a DNS name of a certificate stands for, ignoring case and a port: the name
// itself, or, when the name's first label is "*", any one label in its place. "*.home.example" stands for
// "alarm.home.example", but not for "home.example" or "a.b.home.example". As browsers do, a star is taken
// only before at least two more labels ("*.example" stands for nothing) and never for part of an address made
// of numbers.
// name: nameLength characters, which needn't end with a zero (as they are in a certificate).
bool hostMatchesName(const char* hostHeader, const char* name, size_t nameLength);

}  // namespace portal

#endif
