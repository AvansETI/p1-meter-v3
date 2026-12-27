// Host test for PublishBuffer.h:
//   g++ -std=c++17 -Ifirmware/sm-esp32c3 tests/publish_buffer_host_test.cpp -o /tmp/publish_buffer_test && /tmp/publish_buffer_test
#include <cstdio>
#include <string>
#include "PublishBuffer.h"

static int failures = 0;
#define CHECK(c) do { if( !(c) ) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while( 0 )

static PublishBuffer buffer;

int main()
{
  // Order and acknowledgement
  CHECK(!buffer.readyToSend(1000, 0, 250));
  CHECK(buffer.push(100, "first"));
  CHECK(buffer.push(120, "second"));
  CHECK(buffer.count() == 2 && buffer.frontTimestamp() == 100);
  CHECK(std::string(buffer.frontTelegram()) == "first");
  CHECK(buffer.readyToSend(1000, 0, 250));
  buffer.sent(7, 1000);
  CHECK(!buffer.readyToSend(2000, 1000, 250));   // One in flight
  CHECK(!buffer.acknowledge(8));                 // Other message
  CHECK(buffer.acknowledge(7));
  CHECK(!buffer.acknowledge(7));
  CHECK(buffer.count() == 1 && std::string(buffer.frontTelegram()) == "second");

  // Send gap
  CHECK(!buffer.readyToSend(1100, 1000, 250));
  CHECK(buffer.readyToSend(1250, 1000, 250));

  // Time-out, also across the millis() wrap
  uint32_t start = 0xFFFFF000UL;
  buffer.sent(9, start);
  CHECK(!buffer.timedOut(start + PUBLISH_ACK_TIMEOUT_MS - 1));
  CHECK(buffer.timedOut(start + PUBLISH_ACK_TIMEOUT_MS));
  CHECK(!buffer.timedOut(start + PUBLISH_ACK_TIMEOUT_MS));
  CHECK(buffer.count() == 1);

  // New client: the record is sent again, the old id no longer counts
  buffer.sent(10, 5000);
  buffer.abortSend();
  CHECK(!buffer.acknowledge(10));
  CHECK(buffer.readyToSend(6000, 5000, 250));
  buffer.clear();
  CHECK(buffer.count() == 0);

  // Largest telegram: at least 23 fit, then the oldest is dropped
  std::string big(2047, 'x');
  for( int i = 0; i < 23; i++ ) CHECK(buffer.push(i, big.c_str()));
  CHECK(buffer.count() == 23 && buffer.dropped() == 0);
  buffer.sent(11, 1000);
  CHECK(buffer.push(23, big.c_str()));
  CHECK(buffer.count() == 23 && buffer.dropped() == 1 && buffer.frontTimestamp() == 1);
  CHECK(!buffer.inFlight());                     // The record in flight was dropped
  CHECK(!buffer.acknowledge(11));

  // Too large for the buffer: refused, content kept
  std::string huge(PUBLISH_BUFFER_SIZE, 'y');
  CHECK(!buffer.push(99, huge.c_str()));
  CHECK(buffer.count() == 23);

  // Drain completely
  for( int i = 0; i < 23; i++ ) {
    CHECK(buffer.frontTimestamp() == i + 1);
    buffer.sent(100 + i, 1000);
    CHECK(buffer.acknowledge(100 + i));
  }
  CHECK(buffer.count() == 0);

  if( failures == 0 ) printf("All publish buffer tests passed\n");
  return failures ? 1 : 0;
}
