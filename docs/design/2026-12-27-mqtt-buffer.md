# Keep timed telegrams on the kit until the broker has acknowledged them (#14)

Status: approved 2026-12-27, built; not yet tested on a kit. Related: #8 (payload), #12 (two servers), #13 (timestamps), #126 (log), #130 (send spacing).

## Current behaviour

- A telegram with a `timestamp` is published with QoS 1, without one with QoS 0, never retained.
- Nothing is queued while the kit is disconnected: the telegram of that moment is lost and an error is logged every 20 s.
- Messages in flight live in the outbox of the ESP-IDF MQTT client. That outbox is lost when the client is replaced
  (failover, TLS probe or fallback) and its entries expire after 30 s.

## Decisions (proposal)

| Topic | Decision |
|---|---|
| Buffer | Own ring in RAM, `PublishBuffer.h` (pure logic, host test). It holds timestamp and masked telegram; the JSON is built when sending. Fixed 48 KB, statically allocated: at least 23 telegrams of the maximum size (7.5 min at one per 20 s), usually about 10 min. Full: the oldest is dropped. |
| What goes in | Only telegrams with a timestamp and QoS setting 1. Every such telegram goes into the buffer, also while connected. |
| Sending | Oldest first, one in flight. It leaves the buffer at its PUBACK (`MQTT_EVENT_PUBLISHED`). After a reconnect, a new client or 20 s without PUBACK it is sent again. At least `SEND_GAP_MS` (250 ms) between sends, so emptying 30 messages takes 8 s or more. |
| Untimed | QoS 0, sent once if connected, never buffered; counted. |
| Setting | "Delivery: at least once (QoS 1, default) / once (QoS 0)" in the web interface and `POST /api/settings/mqtt` (`qos`). QoS 0 sends everything once and uses no buffer. |
| Order | New telegrams wait behind the backlog, so the broker receives them in order. |
| Failover | The buffer is independent of the client, so it moves to the other server. A failed publish still counts for failover (#12): a disconnected attempt or a PUBACK time-out. |
| Session | Clean session stays on. The kit resends from its own buffer, so no broker session is needed for the kit. |
| Duplicates | Possible (PUBACK lost). Same `signature` and `timestamp`; a consumer that stores by those two overwrites the point. |
| Status | `/api/status`, `mqtt`: `queued`, `dropped`, `untimed` (since start-up), `last_ack_s`. Status page: queued and dropped. |
| Log | One line when buffering starts, one when the buffer is empty again (number sent, number dropped), one per PUBACK time-out at most once a minute. This replaces the error every 20 s. No telegram content (#99). |
| Lost on restart | The buffer is RAM only. A restart, power loss or update empties it (flash is out of scope). |

## Consumer and broker (outside this repo)

Messages only stay on the broker for an offline consumer with a persistent session and a QoS 1 subscription:
AvansETI/emon2influx-parser#4. The kit side does not depend on it. Decided 2026-12-27: the acceptance criterion about a
stopped consumer is handled there, and #14 does not wait for it.

## Memory

48 KB of static RAM; 264 KB is free now. To check on a kit: free and minimum free heap during a TLS handshake and
during an OTA download with a full buffer.

## Tests

- Host test `tests/publish_buffer_host_test.cpp`: order, drop of the oldest, maximum size telegram, wrap-around,
  PUBACK of the right message only, resend after time-out and after a new client, send gap, wrap-safe time.
- On a kit: broker stopped for 5 minutes (all telegrams arrive, in order), NTP blocked (QoS 0, not buffered),
  connection cut during a send, 7-day run.

## Documentation and release

README (QoS behaviour, buffer limit, status fields, consumer settings), CHANGELOG. First as a beta. Built on top of
#130 (send spacing) and #126 (log size), so those are merged first.

## Change: memory (#144)

The static 48 KB left too little heap for a second TLS connection: update checks failed and MQTT fell back to
plain. Records now live in blocks of 4 KB that are allocated only while something waits (12 at most), and the buffer
stops growing below 60 KB free heap. During an update check and download MQTT is paused; before the restart into a
new version the waiting telegrams are sent (30 s at most).
