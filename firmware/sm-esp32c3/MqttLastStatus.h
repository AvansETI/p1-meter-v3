// Latest connection event per MQTT server for the status page (docs/design/2026-12-08-mqtt-last-status.md, #90).
// No Arduino dependency, so it runs in the host test tests/mqtt_last_status_host_test.cpp.
// Only fixed texts and an age leave this module: never a host, user name, password, SSID or IP.
#pragma once

#include <stdint.h>

enum MqttLastEvent {
  MQTTL_NONE,
  MQTTL_DISCONNECTED,
  MQTTL_LOGGED_IN,
  MQTTL_TELEGRAM_SENT
};

struct MqttLastStatus {
  MqttLastEvent event[2];
  uint32_t at[2];

  void reset() {
    for( uint8_t i = 0; i < 2; i++ ) {
      event[i] = MQTTL_NONE;
      at[i] = 0;
    }
  }

  void record(uint8_t server, MqttLastEvent e, uint32_t nowMs) {
    if( server < 2 ) {
      event[server] = e;
      at[server] = nowMs;
    }
  }

  // nullptr when nothing happened yet on this server (also for a server that is not configured)
  const char *text(uint8_t server) const {
    if( server >= 2 ) return nullptr;
    switch( event[server] ) {
      case MQTTL_DISCONNECTED: return "disconnected";
      case MQTTL_LOGGED_IN: return "logged in";
      case MQTTL_TELEGRAM_SENT: return "telegram sent";
      default: return nullptr;
    }
  }

  // Wrap-safe (uint32_t millis)
  uint32_t ageSeconds(uint8_t server, uint32_t nowMs) const {
    return server < 2 ? (uint32_t) (nowMs - at[server]) / 1000UL : 0;
  }
};
