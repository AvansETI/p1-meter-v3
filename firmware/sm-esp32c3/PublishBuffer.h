// Timed telegrams that the broker has not acknowledged yet (#14). Pure logic, no Arduino code.
// Records are kept oldest first in blocks that are only allocated while there is something to keep (#144):
// a static buffer left too little memory for a second TLS connection. One record is in flight at a time.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PUBLISH_CHUNK_SIZE     4128           // Two records of the largest telegram
#define PUBLISH_CHUNKS_MAX     12             // About 48 KB, some 10 minutes of telegrams
#define PUBLISH_ACK_TIMEOUT_MS 20000UL

class PublishBuffer {
public:
  // mayGrow says whether there is memory to spare for another block; the first one needs no permission
  explicit PublishBuffer(bool (*mayGrow)() = nullptr) : mayGrow(mayGrow) {}
  ~PublishBuffer() { clear(); }

  // Stores a copy; the oldest records are dropped when there is no room
  bool push(int64_t timestamp, const char *telegram) {
    size_t length = strlen(telegram) + 1;
    size_t size = sizeof(Header) + length;
    if( size > PUBLISH_CHUNK_SIZE ) return false;
    if( tail == nullptr || tail->used + size > PUBLISH_CHUNK_SIZE ) {
      if( !makeRoom(size) ) {
        droppedCount++; // No memory at all
        return true;
      }
    }
    Header header = { timestamp, (uint16_t) length };
    memcpy(tail->data + tail->used, &header, sizeof(header));
    memcpy(tail->data + tail->used + sizeof(header), telegram, length);
    tail->used += size;
    records++;
    return true;
  }

  // Oldest record; only valid when count() > 0
  int64_t frontTimestamp() const { return front().timestamp; }
  const char *frontTelegram() const { return (const char *) head->data + head->read + sizeof(Header); }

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
  void clear() {
    while( head != nullptr ) freeHead();
    records = 0;
    flying = false;
  }

  size_t count() const { return records; }
  size_t blocks() const { return chunks; }
  bool inFlight() const { return flying; }
  uint32_t dropped() const { return droppedCount; }

private:
  struct Header {
    int64_t timestamp;
    uint16_t length; // Including the terminating zero
  };
  struct Chunk {
    Chunk *next;
    size_t read, used; // Records are between read and used
    uint8_t data[PUBLISH_CHUNK_SIZE];
  };

  Header front() const {
    Header header;
    memcpy(&header, head->data + head->read, sizeof(header));
    return header;
  }
  void removeOldest() {
    head->read += sizeof(Header) + front().length;
    records--;
    flying = false;
    if( head->read == head->used ) freeHead();
  }
  void freeHead() {
    Chunk *old = head;
    head = old->next;
    if( head == nullptr ) tail = nullptr;
    free(old);
    chunks--;
  }
  // Makes tail a block with at least size bytes free
  bool makeRoom(size_t size) {
    if( chunks < PUBLISH_CHUNKS_MAX && ( chunks == 0 || mayGrow == nullptr || mayGrow() ) ) {
      Chunk *chunk = (Chunk *) malloc(sizeof(Chunk));
      if( chunk != nullptr ) {
        chunk->next = nullptr;
        chunk->read = chunk->used = 0;
        if( tail != nullptr ) tail->next = chunk;
        else head = chunk;
        tail = chunk;
        chunks++;
        return true;
      }
    }
    if( head == nullptr ) return false;
    flying = false;
    if( head == tail ) { // One block: shift it until the record fits
      while( head->read < head->used && head->used - head->read + size > PUBLISH_CHUNK_SIZE ) {
        head->read += sizeof(Header) + front().length;
        records--;
        droppedCount++;
      }
      memmove(head->data, head->data + head->read, head->used - head->read);
      head->used -= head->read;
      head->read = 0;
      return true;
    }
    // Drop the oldest block and use it again as the newest
    while( head->read < head->used ) {
      head->read += sizeof(Header) + front().length;
      records--;
      droppedCount++;
    }
    Chunk *chunk = head;
    head = chunk->next;
    chunk->next = nullptr;
    chunk->read = chunk->used = 0;
    tail->next = chunk;
    tail = chunk;
    return true;
  }

  bool (*mayGrow)();
  Chunk *head = nullptr, *tail = nullptr;
  size_t chunks = 0;
  size_t records = 0;
  uint32_t droppedCount = 0;
  bool flying = false;
  int flyingId = 0;
  uint32_t sentAt = 0;
};
