#include "PanelLink.h"

#include "Log.h"
#include "Mqtt.h"
#include "PanelEvents.h"

HardwareSerial ParadoxSerial(2);

char inData[38];

static unsigned long lastPanelRxMillis = 0; // when the last byte from the panel arrived

// Frame reader with checksum check and resync.
// Bytes from the panel go into a 37-byte window. When the window holds a valid frame it is copied
// to inData. When it doesn't (line noise, or a lost byte that put the reader out of step), the
// oldest byte is dropped and the next byte is read, so the reader lines up with the next real frame
// without losing any of that frame's bytes.
static byte frameBuf[MessageLength];
static int frameLen = 0;
static int frameDroppedBytes = 0;
#if PANEL_DEBUG
static byte frameDropped[MessageLength]; // the first dropped bytes of a resync, to see what the noise was
#endif

#if PANEL_DEBUG
// t= is milliseconds since boot, to see when frames arrive.
void publishRawBytes(const char* label, const byte* bytes, int length){
  char buf[200];
  int n = snprintf(buf, sizeof(buf), "%s t=%lu:", label, millis());
  for (int i = 0; i < length && n < (int)sizeof(buf) - 4; i++)
  {
    n += snprintf(buf + n, sizeof(buf) - n, " %02X", bytes[i]);
  }
  char rawTopic[64];
  snprintf(rawTopic, sizeof(rawTopic), "%s/status/raw", Hostname);
  mqttPublish(rawTopic, buf, false);
}
#endif

void publishRawInData(const char* label){
  publishRawBytes(label, (const byte*)inData, MessageLength);
}

bool readFrame(){
  while (ParadoxSerial.available() > 0)
  {
    if (frameLen == MessageLength)
    {
#if PANEL_DEBUG
      if (frameDroppedBytes < MessageLength) frameDropped[frameDroppedBytes] = frameBuf[0];
#endif
      memmove(frameBuf, frameBuf + 1, MessageLength - 1);
      frameLen--;
      frameDroppedBytes++;
    }
    frameBuf[frameLen++] = ParadoxSerial.read();
    lastPanelRxMillis = millis();

    if (frameLen == MessageLength && paradox::isValidFrame(frameBuf))
    {
      memcpy(inData, frameBuf, MessageLength);
      inData[MessageLength] = 0x00; // Make it print-friendly
      frameLen = 0;
      if (frameDroppedBytes > 0)
      {
        trc("Panel serial resynced, dropped bytes: " + String(frameDroppedBytes));
#if PANEL_DEBUG
        char label[48];
        snprintf(label, sizeof(label), "resync(%d dropped, first ones)", frameDroppedBytes);
        publishRawBytes(label, frameDropped, min(frameDroppedBytes, MessageLength));
        publishRawInData("resync-frame");
#endif
        frameDroppedBytes = 0;
      }
      return true;
    }
  }
  return false;
}

// Wait until the panel has sent nothing for PanelQuietMs, so a command doesn't arrive while the panel
// is sending an event. Events that arrive meanwhile are handled as usual. Gives up after PanelQuietMaxWaitMs.
static void waitForQuietLine(){
  unsigned long start = millis();
#if PANEL_DEBUG
  bool waited = false;
#endif
  while (ParadoxSerial.available() > 0 || millis() - lastPanelRxMillis < PanelQuietMs)
  {
    if (millis() - start >= PanelQuietMaxWaitMs)
    {
      trc(F("Panel line not quiet, sending anyway"));
      break;
    }
#if PANEL_DEBUG
    waited = true;
#endif
    if (readFrame())
    {
      publishRawInData("quiet");
      if ((inData[0] & 0xF0) == 0xE0)
      {
        answer_E0();
      }
    }
    yield();
  }
#if PANEL_DEBUG
  if (waited)
  {
    char label[48];
    snprintf(label, sizeof(label), "quiet-wait(%lu ms)", millis() - start);
    publishRawBytes(label, NULL, 0);
  }
#endif
}

void writePanelFrame(const byte* frame){
  waitForQuietLine();
  ParadoxSerial.write(frame, MessageLength);
  publishRawBytes("sent", frame, 4);
}

PanelReply readSerialQuick(byte expectedReply, unsigned long timeoutMs, int expectedByte3, int expectedByte2){
  unsigned long waitStart = millis();
  for (;;)
  {
    if (!readFrame())
    {
      // Everything received so far is read: only now the time counts. Handling an event can take seconds (its
      // publish may wait for a broker that is slow to take it), and a reply that arrived meanwhile is still in
      // the buffer.
      if (millis() - waitStart > timeoutMs)
      {
        break;
      }
      yield();
      continue;
    }

    trc("readSerialQuick data is");
    traceInData();
    publishRawInData("quick");

    byte frameType = inData[0] & 0xF0;
    if (frameType == 0xE0)
    {
      trc(F("Event received while waiting for a reply"));
      answer_E0();
      continue;
    }
    if (frameType == expectedReply && (expectedByte3 < 0 || inData[3] == expectedByte3) &&
        (expectedByte2 < 0 || inData[2] == expectedByte2))
    {
      return ReplyOk;
    }
    if (frameType == 0x70)
    {
      trc(F("Panel returned an error"));
      return ReplyError;
    }
    trc(F("Unexpected reply ignored"));
  }

  trc("readSerialQuick timed out");
  memset(inData, 0, sizeof(inData));
#if PANEL_DEBUG
  char label[64];
  snprintf(label, sizeof(label), "quick-timeout(waited for %02X, %d in window, %d unread)",
           expectedReply, frameLen, ParadoxSerial.available());
  publishRawBytes(label, frameBuf, frameLen);
#endif
  return ReplyTimeout;
}

void serial_flush_buffer(){
  trc("starting serial flush");
  ParadoxSerial.flush();
  delay(1000);

  while (ParadoxSerial.read() >= 0)
  {
    trc("flushing........");
  }
  frameLen = 0;
  frameDroppedBytes = 0;
  trc("serial clean");
}

void traceInData(){
  if (TRACE && (inData[0] & 0xF0) != 0xE0)
  {
    for (int i = 0; i < MessageLength; i++)
    {
      Debug.print("Address-");
      Debug.print(i);
      Debug.print("=");
      Debug.println(inData[i], HEX);
    }
  }
}
