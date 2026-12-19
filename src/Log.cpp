#include "Log.h"

HardwareSerial Debug(0);

void trc(const String& msg){
  if (TRACE) {
    Debug.println(msg);
  }
}
