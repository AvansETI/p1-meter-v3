// The graph history and the state of the time sync kept over a planned restart (docs/design/2026-12-28-history-over-restart.md). Pure logic, no
// Arduino dependency: the sketch places the block in RTC memory, which a software restart does not clear.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "WebLogic.h"

#define HISTORY_KEEP_MAGIC 0x53494831UL // "1HIS"; raise the digit when a history struct changes its meaning

#define TIME_KEEP_SYNCED 1 // The clock was synchronised at the restart
#define TIME_KEEP_DRIFT  2 // driftPpm is measured

struct TimeKeep { // No padding: it is part of the checksum
  uint32_t ageS;  // Since the last sync
  float driftPpm;
  uint32_t flags;
};

struct HistoryKeep {
  uint32_t magic;
  uint32_t size;  // sizeof(HistoryKeep): another firmware may have other structs
  uint32_t check; // Over everything below
  TimeKeep time;
  WebPowerHistory power;
  WebHourHistory hours;
};

// FNV-1a
static inline uint32_t historyKeepHash(uint32_t hash, const void *data, size_t len)
{
  const uint8_t *p = (const uint8_t *) data;
  while( len-- ) hash = (hash ^ *p++) * 16777619UL;
  return hash;
}

static inline uint32_t historyKeepCheck(const HistoryKeep &k)
{
  uint32_t hash = historyKeepHash(2166136261UL, &k.time, sizeof(k.time));
  return historyKeepHash(historyKeepHash(hash, &k.power, sizeof(k.power)), &k.hours, sizeof(k.hours));
}

static inline void historyKeepSave(HistoryKeep &k, const WebPowerHistory &power, const WebHourHistory &hours,
                                   const TimeKeep &time)
{
  memcpy(&k.time, &time, sizeof(time));
  memcpy(&k.power, &power, sizeof(power));
  memcpy(&k.hours, &hours, sizeof(hours));
  k.size = sizeof(HistoryKeep);
  k.check = historyKeepCheck(k);
  k.magic = HISTORY_KEEP_MAGIC; // Last
}

// Restores a block written by historyKeepSave() and uses it up; false (nothing changed) when there is none
static inline bool historyKeepRestore(HistoryKeep &k, WebPowerHistory &power, WebHourHistory &hours, TimeKeep &time)
{
  bool ok = k.magic == HISTORY_KEEP_MAGIC && k.size == sizeof(HistoryKeep) && k.check == historyKeepCheck(k) &&
            k.power.count <= WEB_PW_SIZE && k.hours.count <= WEB_HH_SIZE;
  k.magic = 0; // Only once
  if( !ok ) return false;
  memcpy(&time, &k.time, sizeof(time));
  memcpy(&power, &k.power, sizeof(power));
  memcpy(&hours, &k.hours, sizeof(hours));
  return true;
}
