# MQTT reconnect button on the Status page (#141)

Status: approved 2026-12-28, built; not yet tested on a kit.

## Design

| Topic | Decision |
|---|---|
| API | `POST /api/mqtt/reconnect`, with the same checks as the other actions (`webCheckPost`, `webRequireAuth`). Answers 202; 429 within 10 s of the previous request. |
| Action | The same start as after saving the MQTT settings: `mqttFailover.init`, `mqtt_policy_begin` and `mqtt_init`. So: primary server, TLS first, a new client that connects at once, whether the old connection was up or broken. |
| Buffer | Kept. The message in flight is sent again (#14). |
| Heavy steps | The new TLS handshake goes through `heavyGate` (#127): during an update check it starts right after it. During an OTA installation the request is refused (409). |
| WiFi down | Refused (409) with "no WiFi connection": there is nothing to connect with. |
| Time unknown | With TLS the client still waits for the network time, as at start-up; the button cannot skip that. |
| UI | Button "Reconnect" below the MQTT server table, with a line that says the result of the request. The table shows the progress. |
| Log | "MQTT reconnect requested". |

## Tests

`web_ui_ids` host test. On a kit: broker stopped and started (connects at once after pressing), working connection,
kit on the secondary server, password set and not logged in, two presses within 10 s.
