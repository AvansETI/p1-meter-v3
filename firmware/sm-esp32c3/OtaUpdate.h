// Automatic over-the-air updates (docs/design/2026-12-02-ota-updates.md, issue #7).
// All OTA logic lives in OtaUpdate.cpp; the sketch only calls the functions below.
// Pure helpers (version, gate, manifest rules) are in OtaVersion.h.
#pragma once

#include <Arduino.h>

// Hardware revision of this board, compared with "hardware_revisions" of the manifest.
// Override at build time with -DHW_REVISION=\"v3.1\".
#ifndef HW_REVISION
#define HW_REVISION "v3.0"
#endif

// Levels of the log callback, same order as ENUM_SM_LOG_LEVEL in the sketch
#define OTA_LOG_DEBUG   0
#define OTA_LOG_INFO    1
#define OTA_LOG_WARNING 2
#define OTA_LOG_ERROR   3

typedef void (*OtaLogFn)(int level, const char *message);

// Early in setup(): loads the NVS settings, detects a rollback and a pending verification
void otaInit(OtaLogFn logFn);

// Settings (NVS namespace "ota", separate from the WiFi and MQTT settings)
bool otaEnabled();
const char *otaChannel();
void otaSaveSettings(bool enabled, const char *channel);

// After WiFi is up and before MQTT starts. Hard 5 s budget, does nothing when auto-update is off.
void otaBootCheck();

// Call every loop(). publishBusy: an MQTT publish is in flight. p1Partial: the P1 buffer holds
// a partial telegram. Downloads and reboots only happen when neither is true.
void otaStep(bool mqttConnected, bool publishBusy, bool p1Partial);

// Provided by the sketch (#144)
void sketchFreeNetworkMemory();    // Before a check or download: stop MQTT, a second TLS connection needs its memory
bool sketchFlushBeforeRestart();   // Call until true: send the waiting telegrams, which a restart would lose

// A complete P1 telegram was read
void otaNotifyTelegram();

// POST /update/check: bypasses the 24 h interval only. Returns false with the reason in message.
bool otaRequestManualCheck(const char **message);

// POST /update/install: installs the version found by the last check (the check button only looks).
// Returns false with the reason in message when nothing is known to install or it is not possible now.
bool otaRequestInstall(const char **message);

// The running image is still unverified (first start after an update)
bool otaPendingVerify();
uint32_t otaPendingLimitMs();
// Give up on the running image: back to the previous version
void otaRollbackNow();

// {"enabled":true,"channel":"stable","last_check":0,"latest":"","available":false,"busy":false,"state":"idle"}
String otaStatusJson();
bool otaIsIdle();                 // no check or download in progress
bool otaIsInstalling();           // an install was accepted and is waiting, downloading or about to restart
