# Remove meter identifiers from the published telegram (#99)

## Goal
The P1 telegram contains the equipment identifiers of the meters: `0-0:96.1.1` (EAN of the electricity meter, hex
encoded) and `0-n:96.1.0` (M-Bus devices such as the gas meter). They identify the connection point and so the
household, but are published unencrypted in every message on `smartmeter/raw`. They are removed from the telegram
before publishing. The meter type must stay recognisable.

## Current behaviour
`mqtt_heartbeat()` copies `p1_buf` unchanged into `datagram["p1"]`. `p1_buf` is also used by the web interface,
the meter identification (`webParseMeterIdent`) and the TCP server; those keep working on the complete telegram.
`emon2influx-parser` never reads or stores these two lines, so nothing downstream depends on them.

## Design
A pure function in a new `P1Mask.h` (no Arduino dependency, host-testable like `MqttFailover`):

`size_t p1MaskIds(const char *in, char *out, size_t outSize)` returns the length of the shortened telegram, or 0
when the output does not fit.

- The telegram is processed line by line (`\r\n` or `\n`). A line is dropped when it starts with `0-0:96.1.1(` or
  with `0-<n>:96.1.0(` (any channel digit). All other lines are copied byte for byte, so the identification line
  (`/Ene5\T211 ESMR 5.0`), `1-3:0.2.8` (version) and `0-n:24.1.0` (device type) stay.
- The result is written to a separate buffer in the publish path. `p1_buf` is not changed.
- DSMR 2.2 gas (`0-1:24.3.0(...)` followed by a value line) has no `96.1.0` between its lines, so removing whole
  lines is safe.

### CRC
DSMR 4/5 telegrams end with `!XXXX`, CRC-16/ARC over `/` up to and including `!`. The parser stores a mismatch as
`crc_valid=false`, so a shortened telegram with the old CRC would be flagged invalid everywhere.

1. Compute the CRC over the original. If it matches the CRC in the telegram, compute it over the shortened
   telegram and replace the four hex digits.
2. If the original CRC does not match (the parser sees this in about 7.7 % of old telegrams, cause unknown), leave
   the original CRC as it is. The shortened telegram then stays invalid and the diagnostics keep their meaning;
   recomputing would hide the problem.
3. A telegram without `!XXXX` (DSMR 2.2/3, or `!` without CRC) gets no CRC.

The CRC routine is the same as the one in the parser (`src/` of `emon2influx-parser`, CRC-16/ARC, polynomial
0xA001, init 0); the host test uses a telegram from `testdata.h` with a known-good CRC.

## Local copy
The web interface, `webParseMeterIdent` and the TCP server (local network, owner's own data) keep using the
complete `p1_buf`. Only the published payload is shortened.

## Privacy
- Nothing is logged about the removed lines; no new log lines.
- No identifier is written to flash or shown remotely.

## Open question
Other lines that can carry personal data: `0-0:96.13.0` (text message, normally empty) and `0-n:96.1.0` variants
such as `0-n:96.1.4`. Proposal: only the two identifier lines now; extend the list in `P1Mask.h` if a meter is
found that puts personal text in another line.

## Out of scope
Encryption or signing of the payload; changes in `emon2influx-parser`.

## Tests
`tests/p1_mask_host_test.cpp`:
- DSMR 5.0 (`testdata.h`): `96.1.1` and `96.1.0` gone, all other lines identical, CRC valid for the new text;
- DSMR 4 with gas, DSMR 2.2 with gas (no CRC): lines removed, rest unchanged;
- original with wrong CRC: CRC left as is;
- telegram without the lines: output equal to input;
- output buffer too small: returns 0, no overflow;
- identification line and `0-n:24.1.0` still present.

Command: `g++ -std=c++17 -Ifirmware/sm-esp32c3 tests/p1_mask_host_test.cpp -o /tmp/p1_mask_test && /tmp/p1_mask_test`

## Release
Changelog entry; released as a numbered beta first, with a note in the README "What changed" that the published
telegram no longer contains the equipment identifiers.
