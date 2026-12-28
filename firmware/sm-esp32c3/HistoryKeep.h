// The graph history kept over a planned restart (docs/design/2026-12-28-history-over-restart.md). Pure logic, no
// Arduino dependency: the sketch places the block in RTC memory, which a software restart does not clear.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "WebLogic.h"

#define HISTORY_KEEP_MAGIC 0x53494831UL // "1HIS"; raise the digit when a history struct changes its meaning

struct HistoryKeep {
  uint32_t magic;
  uint32_t size;  // sizeof(HistoryKeep): another firmware may have other structs
  uint32_t check; // Over the two histories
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
  return historyKeepHash(historyKeepHash(2166136261UL, &k.power, sizeof(k.power)), &k.hours, sizeof(k.hours));
}

static inline void historyKeepSave(HistoryKeep &k, const WebPowerHistory &power, const WebHourHistory &hours)
{
  memcpy(&k.power, &power, sizeof(power));
  memcpy(&k.hours, &hours, sizeof(hours));
  k.size = sizeof(HistoryKeep);
  k.check = historyKeepCheck(k);
  k.magic = HISTORY_KEEP_MAGIC; // Last
}

// Restores a block written by historyKeepSave() and uses it up; false (histories unchanged) when there is none
static inline bool historyKeepRestore(HistoryKeep &k, WebPowerHistory &power, WebHourHistory &hours)
{
  bool ok = k.magic == HISTORY_KEEP_MAGIC && k.size == sizeof(HistoryKeep) && k.check == historyKeepCheck(k) &&
            k.power.count <= WEB_PW_SIZE && k.hours.count <= WEB_HH_SIZE;
  k.magic = 0; // Only once
  if( !ok ) return false;
  memcpy(&power, &k.power, sizeof(power));
  memcpy(&hours, &k.hours, sizeof(hours));
  return true;
}
