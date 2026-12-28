// Host test of TxPowerPolicy (#130).
//   g++ -std=c++17 -Wall -Wextra -Ifirmware/sm-esp32c3 tests/tx_power_policy_host_test.cpp -o /tmp/tx_power_test && /tmp/tx_power_test
#include <stdio.h>
#include "TxPowerPolicy.h"

static int failed = 0;
#define CHECK(cond) do { if( !(cond) ) { printf("FAIL line %d: %s\n", __LINE__, #cond); failed++; } } while( 0 )

// n samples of the same RSSI, a telegram published before each
static uint32_t feed(TxPowerPolicy &p, uint32_t t, int rssi, int n)
{
  for( int i = 0; i < n; i++ ) {
    t += TXP_SAMPLE_MS;
    p.onPublished(t);
    p.update(rssi, t);
  }
  return t;
}

static TxPowerPolicy connected(uint32_t t0, uint8_t stored)
{
  TxPowerPolicy p;
  p.begin(txpCode((TxLevel) stored), true, t0);
  p.onMqttConnected(t0);
  return p;
}

static void run(uint32_t t0)
{
  // Start level: the stored one, 8.5 dBm when unknown; a failed connect goes to 11 dBm
  TxPowerPolicy s;
  s.begin(255, true, t0);
  CHECK(s.level() == TXP_8_5DBM);
  s.begin(txpCode(TXP_5DBM), true, t0);
  CHECK(s.level() == TXP_5DBM);
  s.onMqttFailure(t0);
  CHECK(s.level() == TXP_11DBM);

  // Down only after three samples and 60 s
  TxPowerPolicy p = connected(t0, TXP_11DBM);
  uint32_t t = feed(p, t0, -50, 3);
  CHECK(p.level() == TXP_11DBM);      // 45 s
  t = feed(p, t, -50, 1);
  CHECK(p.level() == TXP_5DBM);       // 60 s
  CHECK(!p.stable(t));
  CHECK(p.stable(t + TXP_STABLE_MS));

  // Hysteresis: between -55 and -62 dBm the level stays at 5 dBm
  t = feed(p, t, -60, 12);
  CHECK(p.level() == TXP_5DBM);
  CHECK(p.rssiAverage() == -60);

  // Up without waiting for the 60 s minimum
  t = feed(p, t, -66, 8);
  CHECK(p.level() == TXP_8_5DBM);
  t = feed(p, t, -80, 8);
  CHECK(p.level() == TXP_16_5DBM);

  // Middle band: 8.5 dBm, not 5 dBm
  TxPowerPolicy m = connected(t0, TXP_11DBM);
  feed(m, t0, -60, 10);
  CHECK(m.level() == TXP_8_5DBM);

  // At or below the thresholds nothing goes down
  TxPowerPolicy w = connected(t0, TXP_11DBM);
  feed(w, t0, -65, 10);
  CHECK(w.level() == TXP_11DBM);

  // No telegram for 60 s: full power, held for 10 minutes
  TxPowerPolicy q = connected(t0, TXP_5DBM);
  q.update(-50, t0 + TXP_SILENCE_MS - 1);
  CHECK(q.level() == TXP_5DBM);
  q.update(-50, t0 + TXP_SILENCE_MS);
  CHECK(q.level() == TXP_11DBM);
  uint32_t h = t0 + TXP_SILENCE_MS;
  t = feed(q, h, -40, 39);            // 9 min 45 s
  CHECK(q.level() == TXP_11DBM);
  CHECK(!q.stable(t));
  t = feed(q, t, -40, 4);
  CHECK(q.level() == TXP_2DBM);

  // WiFi loss: one step up, then 11 dBm; held after the reconnect
  TxPowerPolicy r = connected(t0, TXP_5DBM);
  r.onWifiDisconnect(t0 + 1000);
  CHECK(r.level() == TXP_8_5DBM);
  CHECK(!r.haveRssi());
  r.onWifiDisconnect(t0 + 2000);
  CHECK(r.level() == TXP_11DBM);
  TxPowerPolicy r2 = connected(t0, TXP_5DBM);
  r2.onWifiDisconnect(t0 + 1000);
  r2.onMqttConnected(t0 + 5000);
  CHECK(r2.level() == TXP_11DBM && r2.holding);

  // Switched off: always 11 dBm
  TxPowerPolicy off = connected(t0, TXP_5DBM);
  off.enabled = false;
  CHECK(off.level() == TXP_11DBM);
  feed(off, t0, -40, 10);
  CHECK(off.level() == TXP_11DBM);

  // A chosen level (#156): kept whatever the signal, 11 dBm for 10 minutes after a failure
  TxPowerPolicy man = connected(t0, TXP_11DBM);
  man.enabled = false;
  man.manual = TXP_5DBM;
  CHECK(man.level() == TXP_5DBM);
  uint32_t m1 = feed(man, t0, -80, 10);
  CHECK(man.level() == TXP_5DBM);
  man.onMqttFailure(m1);
  CHECK(man.level() == TXP_11DBM);
  man.onMqttConnected(m1 + 1000);
  man.onPublished(m1 + TXP_HOLD_MS);
  man.update(-40, m1 + TXP_HOLD_MS);
  CHECK(man.level() == TXP_5DBM);
  man.onWifiDisconnect(m1 + TXP_HOLD_MS + 1000);
  CHECK(man.level() == TXP_11DBM);

  // Above 11 dBm: up at once, down one level at a time with 3 dB to spare
  TxPowerPolicy hi = connected(t0, TXP_11DBM);
  t = feed(hi, t0, -80, 8);
  CHECK(hi.level() == TXP_16_5DBM);
  t = feed(hi, t, -90, 8);
  CHECK(hi.level() == TXP_20DBM);
  t = feed(hi, t, -83, 20);           // Not 3 dB above -85
  CHECK(hi.level() == TXP_20DBM);
  TxPowerPolicy dn = connected(t0, TXP_15DBM);
  t = feed(dn, t0, -40, 3);
  CHECK(dn.level() == TXP_15DBM);
  t = feed(dn, t, -40, 1);
  CHECK(dn.level() == TXP_13DBM);
  t = feed(dn, t, -40, 4);
  CHECK(dn.level() == TXP_11DBM);
  t = feed(dn, t, -40, 4);
  CHECK(dn.level() == TXP_2DBM);
  t = feed(dn, t, -54, 8);
  CHECK(dn.level() == TXP_5DBM);

  // Failures never raise a level above 11 dBm, and never lower a higher one
  TxPowerPolicy f = connected(t0, TXP_11DBM);
  for( int i = 0; i < 5; i++ ) f.onWifiDisconnect(t0 + i * 100000UL);
  f.onMqttFailure(t0 + 600000UL);
  CHECK(f.level() == TXP_11DBM);
  TxPowerPolicy f2 = connected(t0, TXP_18DBM);
  f2.onWifiDisconnect(t0 + 1000);
  f2.onMqttFailure(t0 + 2000);
  CHECK(f2.level() == TXP_18DBM);

  // Limited after a brown-out
  TxPowerPolicy b;
  b.ceiling = TXP_11DBM;
  b.begin(txpCode(TXP_20DBM), true, t0);
  CHECK(b.level() == TXP_11DBM);
  b.onMqttConnected(t0);
  feed(b, t0, -90, 8);
  CHECK(b.level() == TXP_11DBM);
  b.enabled = false;
  b.manual = TXP_20DBM;
  CHECK(b.level() == TXP_11DBM);

  // Each brown-out: one step below the level in use, not below 8.5 dBm
  CHECK(txpStepDown(TXP_20DBM, TXP_20DBM) == TXP_18DBM);
  CHECK(txpStepDown(TXP_20DBM, TXP_15DBM) == TXP_13DBM);
  CHECK(txpStepDown(TXP_13DBM, TXP_18DBM) == TXP_11DBM);
  CHECK(txpStepDown(TXP_20DBM, TXP_11DBM) == TXP_8_5DBM);
  CHECK(txpStepDown(TXP_8_5DBM, TXP_5DBM) == TXP_8_5DBM);

  // Stored numbers: the old ones keep their meaning
  CHECK(txpFromCode(0, TXP_11DBM) == TXP_5DBM && txpFromCode(1, TXP_11DBM) == TXP_8_5DBM);
  CHECK(txpFromCode(2, TXP_5DBM) == TXP_11DBM && txpFromCode(255, TXP_8_5DBM) == TXP_8_5DBM);
  for( int i = 0; i < TXP_LEVELS; i++ ) CHECK(txpFromCode(txpCode((TxLevel) i), TXP_5DBM) == (TxLevel) i);

  // A reconnect the kit asked for (new network settings) keeps the level
  TxPowerPolicy own = connected(t0, TXP_5DBM);
  own.expectReconnect(t0 + 1000);
  own.onWifiDisconnect(t0 + 1100);
  own.onMqttFailure(t0 + 1200);
  CHECK(own.level() == TXP_5DBM);
  own.onMqttConnected(t0 + 5000);
  CHECK(own.level() == TXP_5DBM && !own.holding);
  own.onWifiDisconnect(t0 + 6000); // A later loss counts again
  CHECK(own.level() == TXP_8_5DBM);

  // MQTT does not come back after it: full power after all
  TxPowerPolicy lost = connected(t0, TXP_5DBM);
  lost.expectReconnect(t0);
  lost.onWifiDisconnect(t0 + 100);
  lost.update(-40, t0 + TXP_PLANNED_MS - 1);
  CHECK(lost.level() == TXP_5DBM);
  lost.update(-40, t0 + TXP_PLANNED_MS);
  CHECK(lost.level() == TXP_11DBM);
}

int main()
{
  run(1000UL);
  run(0xFFFFFFFFUL - 30000UL); // millis() wraps
  if( failed ) return 1;
  printf("OK\n");
  return 0;
}
