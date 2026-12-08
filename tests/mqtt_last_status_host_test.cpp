// Host test of MqttLastStatus (empty start, transitions, two servers, age with wrap-around, reset, texts).
//   g++ -std=c++17 -Ifirmware/sm-esp32c3 tests/mqtt_last_status_host_test.cpp -o /tmp/mqtt_last_status_test && /tmp/mqtt_last_status_test
#include <stdio.h>
#include <string.h>
#include "MqttLastStatus.h"

static int failed = 0;
#define CHECK(cond) do { if( !(cond) ) { printf("FAIL line %d: %s\n", __LINE__, #cond); failed++; } } while( 0 )

int main()
{
  MqttLastStatus s;
  s.reset();
  CHECK(s.text(0) == nullptr);
  CHECK(s.text(1) == nullptr);

  s.record(0, MQTTL_LOGGED_IN, 1000);
  CHECK(strcmp(s.text(0), "logged in") == 0);
  CHECK(s.ageSeconds(0, 4000) == 3);
  s.record(0, MQTTL_TELEGRAM_SENT, 5000);
  CHECK(strcmp(s.text(0), "telegram sent") == 0);
  CHECK(s.ageSeconds(0, 17000) == 12);
  s.record(0, MQTTL_DISCONNECTED, 20000);
  CHECK(strcmp(s.text(0), "disconnected") == 0);
  s.record(0, MQTTL_LOGGED_IN, 30000);
  CHECK(strcmp(s.text(0), "logged in") == 0);

  // The secondary is independent; an unconfigured server is never recorded and stays empty
  CHECK(s.text(1) == nullptr);
  s.record(1, MQTTL_LOGGED_IN, 40000);
  CHECK(strcmp(s.text(1), "logged in") == 0);
  CHECK(strcmp(s.text(0), "logged in") == 0);
  CHECK(s.at[0] == 30000);

  // Out of range server is ignored
  s.record(2, MQTTL_LOGGED_IN, 1);
  CHECK(s.text(2) == nullptr);

  // millis() wrap-around
  s.record(0, MQTTL_TELEGRAM_SENT, 0xFFFFFF00UL);
  CHECK(s.ageSeconds(0, (uint32_t) (0xFFFFFF00UL + 5000UL)) == 5);
  CHECK(s.ageSeconds(0, 4000) == (uint32_t) ((uint32_t) (4000 - 0xFFFFFF00UL) / 1000UL));

  // Reset (settings change / failover re-init)
  s.reset();
  CHECK(s.text(0) == nullptr && s.text(1) == nullptr);

  // No secrets in any text
  const char *forbidden[] = {"password", "user", "ssid", "token", "secret", "host"};
  for( int e = MQTTL_DISCONNECTED; e <= MQTTL_TELEGRAM_SENT; e++ ) {
    s.record(0, (MqttLastEvent) e, 0);
    for( const char *f : forbidden ) CHECK(strstr(s.text(0), f) == nullptr);
  }

  if( failed == 0 ) printf("OK\n");
  return failed ? 1 : 0;
}
