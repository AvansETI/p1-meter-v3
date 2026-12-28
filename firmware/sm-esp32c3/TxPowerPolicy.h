// WiFi TX power that follows the RSSI (docs/design/2026-12-26-tx-power-rssi.md, issue #130;
// levels above 11 dBm and 2 dBm: docs/design/2026-12-28-tx-power-range.md, issue #181). Pure logic, no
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

#define TXP_DOWN_MIN_DBM    -45             // Above: 2 dBm
#define TXP_UP_LOW_DBM      -52             // Below: at least 5 dBm
#define TXP_DOWN_LOW_DBM    -55             // Above: 5 dBm
#define TXP_DOWN_MID_DBM    -65             // Above: 8.5 dBm
#define TXP_UP_MID_DBM      -62             // Below: at least 8.5 dBm
#define TXP_UP_HIGH_DBM     -70             // Below: at least 11 dBm
#define TXP_DOWN_GAP_DB     3               // Above 11 dBm: this far above a threshold before going down

// The steps the chip really has (esp_wifi_set_max_tx_power), weakest first
enum TxLevel : uint8_t {
  TXP_2DBM, TXP_5DBM, TXP_8_5DBM, TXP_11DBM, TXP_13DBM, TXP_15DBM, TXP_16_5DBM, TXP_18DBM, TXP_20DBM
};
#define TXP_LEVELS 9

// Power of a level in 0.25 dBm, the unit of wifi_power_t
static inline int txpQuarterDbm(TxLevel level)
{
  static const int8_t quarter[TXP_LEVELS] = { 8, 20, 34, 44, 52, 60, 66, 72, 80 };
  return quarter[level];
}

// dBm as text for a value of wifi_power_t
static inline const char *txpText(int quarter)
{
  static const char *const text[TXP_LEVELS] = { "2", "5", "8.5", "11", "13", "15", "16.5", "18", "20" };
  uint8_t i = 0;
  while( i < TXP_LEVELS - 1 && txpQuarterDbm((TxLevel) i) < quarter ) i++;
  return text[i];
}

// Stored number of a level: 0..2 mean what they meant before there were more levels
static inline uint8_t txpCode(TxLevel level)
{
  if( level == TXP_2DBM ) return 3;
  if( level <= TXP_11DBM ) return (uint8_t) (level - TXP_5DBM);
  return (uint8_t) level;
}

static inline TxLevel txpFromCode(uint8_t code, TxLevel fallback)
{
  if( code <= 2 ) return (TxLevel) (code + TXP_5DBM);
  if( code == 3 ) return TXP_2DBM;
  return code < TXP_LEVELS ? (TxLevel) code : fallback;
}

// The maximum after a brown-out: one step below the level in use then. Never below 8.5 dBm, so the kit stays
// reachable when the brown-outs have another cause.
static inline TxLevel txpStepDown(TxLevel ceiling, TxLevel inUse)
{
  TxLevel from = inUse < ceiling ? inUse : ceiling;
  return from > TXP_8_5DBM ? (TxLevel) (from - 1) : TXP_8_5DBM;
}

// Above 11 dBm: the level is used below this RSSI
static inline int txpUpDbm(TxLevel level)
{
  static const int8_t up[TXP_LEVELS - TXP_13DBM] = { -73, -76, -79, -82, -85 };
  return up[level - TXP_13DBM];
}

struct TxPowerPolicy {
  bool enabled = true;           // Off: the chosen level, 11 dBm after a failure (#156)
  TxLevel manual = TXP_11DBM;    // Level while off
  TxLevel ceiling = TXP_20DBM;   // Lower after brown-outs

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
  uint8_t aboveMin = 0;          // Consecutive averages above TXP_DOWN_MIN_DBM
  uint8_t aboveLow = 0;          // Consecutive averages above TXP_DOWN_LOW_DBM
  uint8_t aboveMid = 0;          // Consecutive averages above TXP_DOWN_MID_DBM
  uint8_t aboveStep = 0;         // Above 11 dBm: consecutive averages that allow one level less

  // Level of the first connection attempt: the stored one (txpCode), 8.5 dBm when unknown
  void begin(uint8_t stored, bool on, uint32_t nowMs)
  {
    enabled = on;
    current = limit(txpFromCode(stored, TXP_8_5DBM));
    changedAt = nowMs;
  }

  TxLevel limit(TxLevel wanted) const { return wanted > ceiling ? ceiling : wanted; }

  TxLevel level() const
  {
    if( enabled ) return limit(current);
    return limit(( holding || wifiLost ) && manual < TXP_11DBM ? TXP_11DBM : manual);
  }

  void set(TxLevel wanted, uint32_t nowMs)
  {
    wanted = limit(wanted);
    if( wanted == current ) return;
    current = wanted;
    changedAt = nowMs;
    aboveStep = 0;
  }

  void forget() { aboveMin = aboveLow = aboveMid = aboveStep = 0; }

  // Something failed: at least 11 dBm, and the policy waits TXP_HOLD_MS before it goes down again. More than that
  // only follows from the RSSI: a broker or router that is away must not drive the power up.
  void fail(uint32_t nowMs)
  {
    if( current < TXP_11DBM ) set(TXP_11DBM, nowMs);
    holding = true;
    holdAt = nowMs;
    forget();
  }

  // The kit is about to reconnect by itself: the level stays. Without MQTT within TXP_PLANNED_MS it is a failure.
  void expectReconnect(uint32_t nowMs)
  {
    planned = true;
    plannedAt = nowMs;
  }

  bool expected(uint32_t nowMs) const { return planned && (uint32_t) (nowMs - plannedAt) < TXP_PLANNED_MS; }

  // WiFi disconnect event: the first reconnect attempt is one step higher, the next ones use 11 dBm; a level
  // above 11 dBm stays
  void onWifiDisconnect(uint32_t nowMs)
  {
    if( expected(nowMs) ) {
      running = false;
      count = next = 0;
      forget();
      return;
    }
    if( current < TXP_11DBM ) set(wifiLost ? TXP_11DBM : (TxLevel) (current + 1), nowMs);
    wifiLost = true;
    running = false;
    count = next = 0;
    forget();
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
    if( !running ) return;

    int avg = rssiAverage();
    TxLevel needed = TXP_2DBM;
    for( uint8_t i = TXP_13DBM; i < TXP_LEVELS; i++ ) {
      if( avg < txpUpDbm((TxLevel) i) ) needed = (TxLevel) i;
    }
    if( needed == TXP_2DBM ) {
      if( avg < TXP_UP_HIGH_DBM ) needed = TXP_11DBM;
      else if( avg < TXP_UP_MID_DBM ) needed = TXP_8_5DBM;
      else if( avg < TXP_UP_LOW_DBM ) needed = TXP_5DBM;
    }
    // Up at once, also while holding
    if( needed > current ) { set(needed, nowMs); return; }
    if( holding ) return;

    // Down slowly
    aboveMin = count3(aboveMin, avg > TXP_DOWN_MIN_DBM);
    aboveLow = count3(aboveLow, avg > TXP_DOWN_LOW_DBM);
    aboveMid = count3(aboveMid, avg > TXP_DOWN_MID_DBM);
    if( current > TXP_11DBM ) {
      aboveStep = count3(aboveStep, avg >= txpUpDbm(current) + TXP_DOWN_GAP_DB);
    }
    if( (uint32_t) (nowMs - changedAt) < TXP_MIN_LEVEL_MS ) return;
    if( current > TXP_11DBM ) { // One level at a time
      if( aboveStep >= TXP_DOWN_SAMPLES ) set((TxLevel) (current - 1), nowMs);
    }
    else if( aboveMin >= TXP_DOWN_SAMPLES ) set(TXP_2DBM, nowMs);
    else if( aboveLow >= TXP_DOWN_SAMPLES && current > TXP_5DBM ) set(TXP_5DBM, nowMs);
    else if( aboveMid >= TXP_DOWN_SAMPLES && current > TXP_8_5DBM ) set(TXP_8_5DBM, nowMs);
  }

  static uint8_t count3(uint8_t n, bool above) { return above ? (uint8_t) (n < 255 ? n + 1 : 255) : 0; }

  // The level may be stored as the start level of the next start-up
  bool stable(uint32_t nowMs) const { return running && !holding && (uint32_t) (nowMs - changedAt) >= TXP_STABLE_MS; }
};
