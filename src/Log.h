// Trace output on the USB serial port (UART0), only while TRACE is on (trace=1 on the in topic).
// Never trace a user code.
#ifndef LOG_H
#define LOG_H

#include "main.h"

extern HardwareSerial Debug;

void trc(const String& msg);

#endif
