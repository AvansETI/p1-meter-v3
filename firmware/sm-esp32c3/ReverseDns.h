// Reverse DNS (PTR) query and answer for the TCP client names on the Status page
// (docs/design/2026-12-28-tcp-client-names.md, issue #158). Pure logic, no Arduino dependency, so it runs in the
// host test tests/reverse_dns_host_test.cpp. The answer comes from the network: every read is bounds checked.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RDNS_NAME_SIZE   101 // At most 100 characters and the terminator
#define RDNS_QUERY_SIZE  48  // Header and question of the longest address
#define RDNS_PACKET_SIZE 512
#define RDNS_MAX_JUMPS   10  // Compression pointers followed in one name

enum RdnsResult : uint8_t {
  RDNS_IGNORE, // Not the answer to this query
  RDNS_NONE,   // Answered, without a usable name
  RDNS_FOUND
};

// PTR query for d.c.b.a.in-addr.arpa (ip = a.b.c.d). Returns the length, or 0 when buf is too small.
static inline size_t rdnsBuildQuery(uint8_t *buf, size_t size, uint16_t id, const uint8_t ip[4])
{
  if( size < RDNS_QUERY_SIZE ) return 0;
  const uint8_t header[12] = {(uint8_t) (id >> 8), (uint8_t) id, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0};
  memcpy(buf, header, sizeof(header));
  size_t n = sizeof(header);
  for( int i = 3; i >= 0; i-- ) {
    char octet[4];
    int len = snprintf(octet, sizeof(octet), "%u", (unsigned) ip[i]);
    buf[n++] = (uint8_t) len;
    memcpy(buf + n, octet, (size_t) len);
    n += (size_t) len;
  }
  const uint8_t tail[] = {7, 'i', 'n', '-', 'a', 'd', 'd', 'r', 4, 'a', 'r', 'p', 'a', 0, 0, 12, 0, 1};
  memcpy(buf + n, tail, sizeof(tail));
  return n + sizeof(tail);
}

// Offset behind the name at pos (a pointer ends it), or 0 when it runs outside the packet
static inline size_t rdnsSkipName(const uint8_t *p, size_t len, size_t pos)
{
  while( pos < len ) {
    uint8_t c = p[pos];
    if( c == 0 ) return pos + 1;
    if( (c & 0xC0) == 0xC0 ) return pos + 2 <= len ? pos + 2 : 0;
    if( c & 0xC0 ) return 0;
    pos += 1 + (size_t) c;
  }
  return 0;
}

// Decodes the name at pos as text. False for anything but a complete name of letters, digits, '-' and '_'
// that fits in out.
static inline bool rdnsReadName(const uint8_t *p, size_t len, size_t pos, char *out, size_t outSize)
{
  size_t n = 0;
  int jumps = 0;
  while( pos < len ) {
    uint8_t c = p[pos];
    if( c == 0 ) {
      out[n] = '\0';
      return n > 0;
    }
    if( (c & 0xC0) == 0xC0 ) {
      if( pos + 1 >= len || ++jumps > RDNS_MAX_JUMPS ) break;
      pos = (size_t) (c & 0x3F) << 8 | p[pos + 1];
      continue;
    }
    if( (c & 0xC0) || pos + 1 + c > len || n + (n ? 1 : 0) + c >= outSize ) break;
    if( n ) out[n++] = '.';
    for( uint8_t i = 0; i < c; i++ ) {
      char ch = (char) p[pos + 1 + i];
      bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_';
      if( !ok ) {
        out[0] = '\0';
        return false;
      }
      out[n++] = ch;
    }
    pos += 1 + (size_t) c;
  }
  out[0] = '\0';
  return false;
}

static inline uint16_t rdnsWord(const uint8_t *p) { return (uint16_t) (p[0] << 8 | p[1]); }

// p is the received packet, query the one that was sent. name gets the first PTR record.
static inline RdnsResult rdnsParse(const uint8_t *p, size_t len, const uint8_t *query, size_t queryLen, char *name,
                                   size_t nameSize)
{
  if( nameSize == 0 ) return RDNS_IGNORE;
  name[0] = '\0';
  // Same ID, a response, and our question repeated (servers copy it byte for byte)
  if( len < queryLen || queryLen < 12 || p[0] != query[0] || p[1] != query[1] || !(p[2] & 0x80) ||
      rdnsWord(p + 4) != 1 || memcmp(p + 12, query + 12, queryLen - 12) != 0 ) {
    return RDNS_IGNORE;
  }
  if( p[3] & 0x0F ) return RDNS_NONE; // Error, for example "no such name"
  uint16_t answers = rdnsWord(p + 6);
  size_t pos = queryLen;
  for( uint16_t i = 0; i < answers; i++ ) {
    pos = rdnsSkipName(p, len, pos);
    if( pos == 0 || pos + 10 > len ) break;
    uint16_t type = rdnsWord(p + pos), cls = rdnsWord(p + pos + 2), size = rdnsWord(p + pos + 8);
    pos += 10;
    if( pos + size > len ) break;
    if( type == 12 && cls == 1 ) return rdnsReadName(p, len, pos, name, nameSize) ? RDNS_FOUND : RDNS_NONE;
    pos += size;
  }
  return RDNS_NONE;
}
