// Frames of the Paradox Magellan/Spectra serial protocol (9600 baud, 37 bytes each).
// Layouts follow Paradox Alarm Interface (github.com/ParadoxAlarmInterface/pai).
#ifndef PARADOX_FRAME_H
#define PARADOX_FRAME_H

#include <stddef.h>
#include <stdint.h>

namespace paradox {

const int kFrameLength = 37;

// Byte 33 of every request: source ID "NEware direct".
const uint8_t kSourceNeWareDirect = 0x05;

// Memory reads with an address at or above this read RAM (status blocks) instead of EEPROM.
const uint16_t kRamStatusBase = 0x8000;

// Low byte of the sum of bytes 0-35, which the frame carries in byte 36.
uint8_t frameChecksum(const uint8_t* frame);

// True for a frame the panel can send: correct checksum, not all zeros (that passes the checksum too)
// and a known frame type in the high nibble of byte 0.
bool isValidFrame(const uint8_t* frame);

// The user code as it goes into the login frame (bytes 14-16).
struct UserCode {
  uint8_t bytes[3];
};

// Requests to the panel. Each fills a kFrameLength buffer, checksum included.
void buildStartCommunication(uint8_t* frame);
// startReply is the panel's reply to the start frame; its bytes 4-9 (product, firmware, panel ID) go back.
void buildLogin(uint8_t* frame, const uint8_t* startReply, const UserCode& code, bool sixDigitCode);
// Status block N is address kRamStatusBase + N.
void buildMemoryRead(uint8_t* frame, uint16_t address);
void buildControl(uint8_t* frame, uint8_t command, uint8_t subcommand);
void buildSetDate(uint8_t* frame, int year, int month, int day, int hour, int minute);

// The panel's clock takes hours and minutes only, and a set time starts its minute at 0 seconds. Set when a minute
// starts, the clock is exact; set later in the minute, it is behind by the seconds already gone.
// How long to wait from a time (its second of the minute, or seconds since the epoch, and milliseconds) until the
// next minute starts: 0 within the first kSetDateSlackMs of a minute, which is close enough.
const uint32_t kSetDateSlackMs = 500;
uint32_t setDateDelayMs(uint32_t seconds, uint32_t milliseconds);

}  // namespace paradox

#endif
