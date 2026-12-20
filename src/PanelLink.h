// Serial link to the panel (UART2, 9600 8N1): reading checked frames, sending requests, waiting for replies.
#ifndef PANEL_LINK_H
#define PANEL_LINK_H

#include "main.h"

extern HardwareSerial ParadoxSerial;

// The last valid frame from the panel (MessageLength bytes and a terminator)
extern char inData[38];

#if PANEL_DEBUG
// Publish bytes as hex to <Hostname>/status/raw (debug builds only).
void publishRawBytes(const char* label, const byte* bytes, int length);
#else
inline void publishRawBytes(const char* label, const byte* bytes, int length) {}
#endif

// Publish the frame in inData (debug builds only)
void publishRawInData(const char* label);

// Read the bytes that are waiting. Returns true when a valid frame is in inData.
bool readFrame();

// Send a 37-byte frame to the panel once the line is quiet. Debug builds publish its first 4 bytes as
// "sent", never more: the login frame carries the user code in bytes 14-16.
void writePanelFrame(const byte* frame);

// Wait for the panel's reply to a command whose reply starts with expectedReply (high nibble).
// The panel can send events (0xEx frames) before the reply, for example the software log-on
// event right after login. Those are handled as normal events and the wait goes on.
// With expectedByte3 / expectedByte2 >= 0, a reply counts only if its byte 3 / byte 2 matches (the memory
// address of a status or memory read), so a late reply to an earlier request isn't taken for this one.
// ReplyOk: the reply is in inData. ReplyError: the panel answered with an error (0x7x, kept in inData).
// ReplyTimeout: no reply within timeoutMs (inData cleared), so a silent panel cannot hang the main loop. Frames
// received before then are all read first, also when handling events made the wait longer.
PanelReply readSerialQuick(byte expectedReply, unsigned long timeoutMs, int expectedByte3 = -1, int expectedByte2 = -1);

// Wait 1 s, then drop everything the panel has sent and restart frame reading.
void serial_flush_buffer();

// Print inData on the USB serial port when tracing (not for events).
void traceInData();

#endif
