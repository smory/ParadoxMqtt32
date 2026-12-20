#include "ParadoxFrame.h"

#include <string.h>

namespace paradox {

uint8_t frameChecksum(const uint8_t* frame) {
  uint8_t sum = 0;
  for (int i = 0; i < kFrameLength - 1; i++) {
    sum += frame[i];
  }
  return sum;
}

bool isValidFrame(const uint8_t* frame) {
  bool allZero = true;
  for (int i = 0; i < kFrameLength - 1; i++) {
    if (frame[i] != 0) {
      allZero = false;
      break;
    }
  }
  if (allZero || frameChecksum(frame) != frame[kFrameLength - 1]) {
    return false;
  }
  switch (frame[0] & 0xF0) {
    case 0x00:  // reply to the start frame (0x5F)
    case 0x10:  // login reply
    case 0x30:  // set date reply
    case 0x40:  // control (arm, disarm, bypass, PGM) reply
    case 0x50:  // memory read (status block) reply
    case 0x70:  // error reply
    case 0xE0:  // event
      return true;
    default:
      return false;
  }
}

// Start a request: all zeros, command byte, source ID.
static void beginRequest(uint8_t* frame, uint8_t command) {
  memset(frame, 0, kFrameLength);
  frame[0] = command;
  frame[33] = kSourceNeWareDirect;
}

static void finishRequest(uint8_t* frame) {
  frame[kFrameLength - 1] = frameChecksum(frame);
}

void buildStartCommunication(uint8_t* frame) {
  beginRequest(frame, 0x5F);
  frame[1] = 0x20;  // validation byte
  finishRequest(frame);
}

void buildLogin(uint8_t* frame, const uint8_t* startReply, const UserCode& code, bool sixDigitCode) {
  beginRequest(frame, 0x00);
  memcpy(frame + 4, startReply + 4, 6);  // product ID, firmware, panel ID
  // Bytes 10-11: PC password, always 0000. Byte 13: source method NEware.
  frame[13] = 0x55;
  frame[14] = code.bytes[0];
  frame[15] = code.bytes[1];
  if (sixDigitCode) {
    frame[16] = code.bytes[2];
  }
  finishRequest(frame);
}

void buildMemoryRead(uint8_t* frame, uint16_t address) {
  beginRequest(frame, 0x50);
  frame[2] = address >> 8;
  frame[3] = address & 0xFF;
  finishRequest(frame);
}

void buildControl(uint8_t* frame, uint8_t command, uint8_t subcommand) {
  beginRequest(frame, 0x40);
  frame[2] = command;
  frame[3] = subcommand;
  finishRequest(frame);
}

void buildSetDate(uint8_t* frame, int year, int month, int day, int hour, int minute) {
  beginRequest(frame, 0x30);
  frame[4] = year / 100;  // century: 20 for 2026, as in the panel's own frames
  frame[5] = year % 100;
  frame[6] = month;
  frame[7] = day;
  frame[8] = hour;
  frame[9] = minute;
  finishRequest(frame);
}

uint32_t setDateDelayMs(uint32_t seconds, uint32_t milliseconds) {
  uint32_t intoMinute = (seconds % 60) * 1000 + milliseconds % 1000;
  if (intoMinute < kSetDateSlackMs) {
    return 0;
  }
  return 60000 - intoMinute;
}

}  // namespace paradox
