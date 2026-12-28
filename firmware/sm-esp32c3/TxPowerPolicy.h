// WiFi TX power that follows the RSSI (docs/design/2026-12-26-tx-power-rssi.md, issue #130). Pure logic, no
// Arduino dependency: the sketch feeds it millis() (wrap-safe uint32_t), the RSSI and the connection events.
#pragma once

#include <stdint.h>

#define TXP_SAMPLE_MS       15000UL         // One RSSI sample per interval while WiFi is connected
#define TXP_SAMPLES         8               // Moving average
#define TXP_DOWN_SAMPLES    3               // Samples above a threshold before the power goes down
#define TXP_MIN_LEVEL_MS    60000UL         // A level is kept this long before it goes down
#define TXP_HOLD_MS         (10 * 60000UL)  // Full power after a failure
#define TXP_SILENCE_MS      60000UL         // No telegram published this long counts as a failure
#define TXP_STABLE_MS       (5 * 60000UL)   // A level this old is worth storing for the next start
#define TXP_PLANNED_MS      60000UL         // A reconnect the kit asked for itself is no failure for this long

#define TXP_DOWN_LOW_DBM    -55             // Above: 5 dBm
#define TXP_DOWN_MID_DBM    -65             // Above: 8.5 dBm
#define TXP_UP_MID_DBM      -62             // Below: at least 8.5 dBm
#define TXP_UP_HIGH_DBM     -70             // Below: 11 dBm

enum TxLevel : uint8_t { TXP_5DBM = 0, TXP_8_5DBM = 1, TXP_11DBM = 2 };  // 11 dBm is the ceiling

struct TxPowerPolicy {
  bool enabled = true;           // Off: the chosen level, 11 dBm after a failure (#156)
  TxLevel manual = TXP_11DBM;    // Level while off

  TxLevel current = TXP_8_5DBM;
  bool running = false;          // MQTT connected: the level may follow the RSSI
  bool wifiLost = false;         // WiFi lost and MQTT not yet connected again
  bool holding = false;          // Full power after a failure
  bool planned = false;          // The kit reconnects by itself (changed network settings)
  uint32_t plannedAt = 0;
  uint32_t holdAt = 0;
  uint32_t changedAt = 0;
  uint32_t publishedAt = 0;
  uint32_t sampledAt = 0;
  int8_t samples[TXP_SAMPLES] = {};
  uint8_t count = 0;
  uint8_t next = 0;
  uint8_t aboveLow = 0;          // Consecutive averages above TXP_DOWN_LOW_DBM
  uint8_t aboveMid = 0;          // Consecutive averages above TXP_DOWN_MID_DBM

  // Level of the first connection attempt: the stored one, 8.5 dBm when unknown (stored > 2)
  void begin(uint8_t stored, bool on, uint32_t nowMs)
  {
    enabled = on;
    current = stored <= TXP_11DBM ? (TxLevel) stored : TXP_8_5DBM;
    changedAt = nowMs;
  }

  TxLevel level() const
  {
    if( enabled ) return current;
    return holding || wifiLost ? TXP_11DBM : manual;
  }

  void set(TxLevel wanted, uint32_t nowMs)
  {
    if( wanted == current ) return;
    current = wanted;
    changedAt = nowMs;
  }

  // Something failed: full power, and the policy waits TXP_HOLD_MS before it goes down again
  void fail(uint32_t nowMs)
  {
    set(TXP_11DBM, nowMs);
    holding = true;
    holdAt = nowMs;
    aboveLow = aboveMid = 0;
  }

  // The kit is about to reconnect by itself: the level stays. Without MQTT within TXP_PLANNED_MS it is a failure.
  void expectReconnect(uint32_t nowMs)
  {
    planned = true;
    plannedAt = nowMs;
  }

  bool expected(uint32_t nowMs) const { return planned && (uint32_t) (nowMs - plannedAt) < TXP_PLANNED_MS; }

  // WiFi disconnect event: the first reconnect attempt is one step higher, the next ones use 11 dBm
  void onWifiDisconnect(uint32_t nowMs)
  {
    if( expected(nowMs) ) {
      running = false;
      count = next = 0;
      aboveLow = aboveMid = 0;
      return;
    }
    set(wifiLost || current == TXP_11DBM ? TXP_11DBM : (TxLevel) (current + 1), nowMs);
    wifiLost = true;
    running = false;
    count = next = 0;
    aboveLow = aboveMid = 0;
  }

  // MQTT failed or dropped while WiFi is connected
  void onMqttFailure(uint32_t nowMs)
  {
    running = false;
    if( !expected(nowMs) ) fail(nowMs);
  }

  // MQTT connected: the set-up is over. After a lost WiFi connection the full power is held.
  void onMqttConnected(uint32_t nowMs)
  {
    running = true;
    planned = false;
    publishedAt = nowMs;
    if( wifiLost ) fail(nowMs);
    wifiLost = false;
  }

  void onPublished(uint32_t nowMs) { publishedAt = nowMs; }

  bool haveRssi() const { return count > 0; }

  int rssiAverage() const
  {
    if( count == 0 ) return 0;
    int sum = 0;
    for( uint8_t i = 0; i < count; i++ ) sum += samples[i];
    return sum / count;
  }

  // Call often while WiFi is connected; takes a sample every TXP_SAMPLE_MS
  void update(int rssi, uint32_t nowMs)
  {
    if( holding && (uint32_t) (nowMs - holdAt) >= TXP_HOLD_MS ) holding = false;
    if( planned && !expected(nowMs) ) { // MQTT did not come back after the planned reconnect
      planned = false;
      fail(nowMs);
    }
    if( running && (uint32_t) (nowMs - publishedAt) >= TXP_SILENCE_MS ) fail(nowMs);

    if( count > 0 && (uint32_t) (nowMs - sampledAt) < TXP_SAMPLE_MS ) return;
    if( rssi >= 0 || rssi < -127 ) return; // 0 = no reading
    sampledAt = nowMs;
    samples[next] = (int8_t) rssi;
    next = (uint8_t) ((next + 1) % TXP_SAMPLES);
    if( count < TXP_SAMPLES ) count++;
    if( !running || holding ) return;

    int avg = rssiAverage();
    aboveLow = avg > TXP_DOWN_LOW_DBM ? (uint8_t) (aboveLow < 255 ? aboveLow + 1 : 255) : 0;
    aboveMid = avg > TXP_DOWN_MID_DBM ? (uint8_t) (aboveMid < 255 ? aboveMid + 1 : 255) : 0;

    // Up at once
    if( avg < TXP_UP_HIGH_DBM ) { set(TXP_11DBM, nowMs); return; }
    if( avg < TXP_UP_MID_DBM && current < TXP_8_5DBM ) { set(TXP_8_5DBM, nowMs); return; }

    // Down slowly
    if( (uint32_t) (nowMs - changedAt) < TXP_MIN_LEVEL_MS ) return;
    if( aboveLow >= TXP_DOWN_SAMPLES ) set(TXP_5DBM, nowMs);
    else if( aboveMid >= TXP_DOWN_SAMPLES && current > TXP_8_5DBM ) set(TXP_8_5DBM, nowMs);
  }

  // The level may be stored as the start level of the next start-up
  bool stable(uint32_t nowMs) const { return running && !holding && (uint32_t) (nowMs - changedAt) >= TXP_STABLE_MS; }
};
