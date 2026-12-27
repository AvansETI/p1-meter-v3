// Timed telegrams that the broker has not acknowledged yet (#14). Pure logic, no Arduino code.
// Records are packed from the start of one static array, oldest first; one record is in flight at a time.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define PUBLISH_BUFFER_SIZE    (48 * 1024)
#define PUBLISH_ACK_TIMEOUT_MS 20000UL

class PublishBuffer {
public:
  // Stores a copy; the oldest records are dropped when there is no room
  bool push(int64_t timestamp, const char *telegram) {
    size_t length = strlen(telegram) + 1;
    size_t size = sizeof(Header) + length;
    if( length > UINT16_MAX || size > PUBLISH_BUFFER_SIZE ) return false;
    while( used + size > PUBLISH_BUFFER_SIZE ) {
      removeOldest();
      droppedCount++;
    }
    Header header = { timestamp, (uint16_t) length };
    memcpy(data + used, &header, sizeof(header));
    memcpy(data + used + sizeof(header), telegram, length);
    used += size;
    records++;
    return true;
  }

  // Oldest record; only valid when count() > 0
  int64_t frontTimestamp() const { return front().timestamp; }
  const char *frontTelegram() const { return (const char *) data + sizeof(Header); }

  // True when the oldest record may be sent now
  bool readyToSend(uint32_t now, uint32_t lastSendMs, uint32_t gapMs) const {
    return records > 0 && !flying && ( lastSendMs == 0 || now - lastSendMs >= gapMs );
  }
  void sent(int messageId, uint32_t now) {
    flying = true;
    flyingId = messageId;
    sentAt = now;
  }
  // PUBACK: removes the record in flight when the id matches
  bool acknowledge(int messageId) {
    if( !flying || messageId != flyingId ) return false;
    removeOldest();
    return true;
  }
  // True once when the PUBACK did not arrive in time; the record is then sent again
  bool timedOut(uint32_t now) {
    if( !flying || now - sentAt < PUBLISH_ACK_TIMEOUT_MS ) return false;
    flying = false;
    return true;
  }
  void abortSend() { flying = false; } // Connection lost or client replaced
  void clear() { used = 0; records = 0; flying = false; }

  size_t count() const { return records; }
  bool inFlight() const { return flying; }
  uint32_t dropped() const { return droppedCount; }

private:
  struct Header {
    int64_t timestamp;
    uint16_t length; // Including the terminating zero
  };

  Header front() const {
    Header header;
    memcpy(&header, data, sizeof(header));
    return header;
  }
  void removeOldest() {
    size_t size = sizeof(Header) + front().length;
    memmove(data, data + size, used - size);
    used -= size;
    records--;
    flying = false;
  }

  uint8_t data[PUBLISH_BUFFER_SIZE];
  size_t used = 0;
  size_t records = 0;
  uint32_t droppedCount = 0;
  uint32_t sentAt = 0;
  int flyingId = 0;
  bool flying = false;
};
