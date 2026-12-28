# DNS names of TCP clients on the Status page (#158)

Status: approved 2026-12-28, built; not yet tested on a kit.

| Topic | Decision |
|---|---|
| Lookup | lwIP offers no reverse lookup, so the kit sends its own PTR query (UDP port 53) to the DNS server it uses, then the second one. |
| Code | New `ReverseDns.h`: building the query and parsing the answer as pure logic (host testable); the sketch does the UDP from `loop()` without waiting. |
| When | Once when a client connects. One query at a time, 2 s timeout, one retry per server. The result (or "none") stays with the client slot until it disconnects. |
| Checks | The answer must come from the queried server and match a random query ID and the question. Lengths are bounded and compression pointers cannot loop. |
| Name | At most 100 characters of letters, digits, `-`, `_` and `.`; anything else is treated as no name. |
| API | `/api/status` keeps the list of addresses and adds a list of names in the same order (empty string when unknown). |
| Web interface | `address (name)`, written as text, never as HTML. |
| Privacy | The Status page needs no password, so anyone on the network sees the name. Names are not logged or published. |

## Tests

Host test of query and parser: valid answer, no record, wrong ID, truncated and looping packets, long and odd names. On a kit: a client with and without a PTR record.
