// Host test of HistoryKeep.h.
//   g++ -std=c++17 -Ifirmware/sm-esp32c3 tests/history_keep_host_test.cpp -o /tmp/history_keep_test && /tmp/history_keep_test
#include <cstdio>

#include "HistoryKeep.h"

static int failed = 0;
#define CHECK(c) do { if( !(c) ) { printf("FAIL line %d: %s\n", __LINE__, #c); failed++; } } while( 0 )

int main()
{
  static HistoryKeep keep;
  static WebPowerHistory power, p2;
  static WebHourHistory hours, h2;
  memset(&keep, 0xA5, sizeof(keep)); // RTC memory after power-on: anything
  TimeKeep time = { 120, -31.5f, TIME_KEEP_SYNCED | TIME_KEEP_DRIFT }, t2 = {};
  CHECK(!historyKeepRestore(keep, p2, h2, t2) && t2.flags == 0);

  power.started = true;
  power.first = 100;
  power.count = 2;
  power.net[1] = -42;
  hours.started = true;
  hours.count = 1;
  hours.cons[0] = 350;

  historyKeepSave(keep, power, hours, time);
  CHECK(historyKeepRestore(keep, p2, h2, t2));
  CHECK(p2.started && p2.first == 100 && p2.count == 2 && p2.net[1] == -42);
  CHECK(h2.started && h2.count == 1 && h2.cons[0] == 350);
  CHECK(t2.ageS == 120 && t2.driftPpm == -31.5f && t2.flags == (TIME_KEEP_SYNCED | TIME_KEEP_DRIFT));
  CHECK(!historyKeepRestore(keep, p2, h2, t2)); // Used up

  historyKeepSave(keep, power, hours, time);
  keep.power.net[0] ^= 1;
  p2.count = 7;
  CHECK(!historyKeepRestore(keep, p2, h2, t2) && p2.count == 7);

  historyKeepSave(keep, power, hours, time);
  keep.time.ageS++;
  CHECK(!historyKeepRestore(keep, p2, h2, t2));

  historyKeepSave(keep, power, hours, time);
  keep.size--;
  CHECK(!historyKeepRestore(keep, p2, h2, t2));

  power.count = WEB_PW_SIZE + 1;
  historyKeepSave(keep, power, hours, time);
  CHECK(!historyKeepRestore(keep, p2, h2, t2));

  if( failed ) return 1;
  printf("OK\n");
  return 0;
}
