// Spreads the heavy network steps (update check, TLS handshake) so their current peaks do not add up on the
// P1 port supply (docs/design/2026-12-15-tls-retry-start-spread.md, issue #127). Pure logic, no Arduino
// dependency: the sketch feeds it millis() (wrap-safe uint32_t).
#pragma once

#include <stdint.h>

#define HEAVY_STEP_DELAY_MS 1000UL  // After the IP address is obtained
#define HEAVY_STEP_GAP_MS   1000UL  // Between the end of one heavy step and the start of the next

struct HeavyStepGate {
  bool haveIp = false;
  bool haveEnd = false;
  bool busy = false;
  uint32_t ipAt = 0;
  uint32_t lastEnd = 0;
  uint32_t startedAt = 0;

  // The kit has an IP address (again): wait HEAVY_STEP_DELAY_MS before the next heavy step
  void reset(uint32_t nowMs)
  {
    haveIp = true;
    haveEnd = false;
    ipAt = nowMs;
  }

  // A heavy step may start now: delay after the IP address and gap after the last step have passed
  bool allow(uint32_t nowMs) const
  {
    if( busy || !haveIp ) return false;
    if( (uint32_t) (nowMs - ipAt) < HEAVY_STEP_DELAY_MS ) return false;
    if( haveEnd && (uint32_t) (nowMs - lastEnd) < HEAVY_STEP_GAP_MS ) return false;
    return true;
  }

  void start(uint32_t nowMs)
  {
    busy = true;
    startedAt = nowMs;
  }

  // A step that never reports its end must not block the others for good
  bool stuck(uint32_t nowMs, uint32_t limitMs) const { return busy && (uint32_t) (nowMs - startedAt) >= limitMs; }

  // The heavy step has ended (also when it failed)
  void done(uint32_t nowMs)
  {
    busy = false;
    haveEnd = true;
    lastEnd = nowMs;
  }
};
