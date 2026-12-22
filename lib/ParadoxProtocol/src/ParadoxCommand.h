// Commands that arrive on the MQTT in topic, as JSON. With a user code of the panel:
//   {"password":"1234","Command":"arm","Subcommand":"0"}
// or in the name of a user of the bridge, with the one-time code of the user's authenticator app (the bridge
// keeps that user's panel code, see lib/UserCore):
//   {"user":"anna","otp":"123456","Command":"arm","Subcommand":"0"}
#ifndef PARADOX_COMMAND_H
#define PARADOX_COMMAND_H

#include <stddef.h>
#include <stdint.h>

#include "ParadoxFrame.h"

namespace paradox {

// Command bytes. The first group goes to the panel in a control frame (byte 2);
// the others select what the firmware does.
const uint8_t kCmdNone = 0x00;
const uint8_t kCmdStayArm = 0x01;
const uint8_t kCmdStayArm2 = 0x02;
const uint8_t kCmdSleepArm = 0x03;
const uint8_t kCmdFullArm = 0x04;
const uint8_t kCmdDisarm = 0x05;
const uint8_t kCmdBypass = 0x10;
const uint8_t kCmdPgmOn = 0x32;
const uint8_t kCmdPgmOff = 0x33;
const uint8_t kCmdSetDate = 0x30;
const uint8_t kCmdPanelStatus = 0x50;
const uint8_t kCmdArmState = 0x91;
const uint8_t kCmdReadZones = 0x92;  // read the zone definitions again

// Command byte for a command name, ignoring case ("arm", "disarm", "panelstatus" ...).
// The HomeKit numbers "0"-"3" and "10" are accepted too. kCmdNone when unknown.
uint8_t commandFromName(const char* name);

// The code as the login frame carries it: each pair of digits read as one hex byte, and a pair whose
// value is below 10 gets 0xA0 added (so "05" becomes 0xA5). The third byte is 0xFF unless sixDigitCode.
UserCode parseUserCode(const char* password, bool sixDigitCode);

// True when password is a code the panel can take: exactly 4 digits, or 6 with sixDigitCode. Anything else
// would reach the panel as a made-up code and count as a wrong one.
bool isValidUserCode(const char* password, bool sixDigitCode);

// Clear memory that held a code. Unlike memset(), the compiler can't drop it when the memory isn't read again.
void wipeMemory(void* data, size_t size);

// Subcommand as a number: up to 3 characters, decimal, or hex/octal with a 0x/0 prefix.
uint8_t parseSubcommand(const char* text);

// Fingerprint of a code, salted, to compare codes later without keeping the code itself.
uint32_t codeFingerprint(const UserCode& code, uint32_t salt);

const size_t kCommandUserMaxLength = 16;  // bytes of a bridge user's name
const size_t kCommandOtpDigits = 6;

struct Command {
  UserCode code;
  bool codeValid;      // "password" was a valid code (isValidUserCode); never send code to the panel otherwise
  uint8_t command;     // kCmd... value
  uint8_t subcommand;  // partition, zone or status block
  // The message has "user": it is a command of a bridge user. Its "password" is then not read at all (code is
  // no code, codeValid false): the code comes from the bridge's users once the one-time code is checked.
  bool byUser;
  char user[kCommandUserMaxLength + 1];  // in lower case; "" when it wasn't text of 1 to 16 bytes
  char otp[kCommandOtpDigits + 1];       // six digits; "" when "otp" was missing or something else
};

// Parse a JSON command (at most 256 bytes are read). "SecuritySystemTargetState" (HomeKit) wins over
// "Command"; a missing "Subcommand" is 0. False when the JSON can't be parsed. A missing or malformed
// "password" still parses, with codeValid false.
// "otp" is six digits as text, or a number up to 999999 (a number has no leading zeros: they are put back).
// The payload isn't changed. The copies the parser makes (the code among them) are cleared before they are freed.
bool parseCommandJson(const char* payload, size_t length, bool sixDigitCode, Command& out);

}  // namespace paradox

#endif
