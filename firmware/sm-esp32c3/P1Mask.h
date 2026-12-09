// Removes the meter identifiers from a P1 telegram before publishing (docs/design/2026-12-08-mask-meter-ids.md, issue #99).
// No Arduino dependency, so it runs in the host test tests/p1_mask_host_test.cpp.
// Dropped lines: 0-0:96.1.1( (electricity meter) and 0-<digit>:96.1.0( (M-Bus devices). All other lines are
// copied byte for byte. A valid CRC is recalculated for the shortened telegram; a wrong CRC is left as is.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// CRC-16/ARC (polynomial 0xA001 reflected, init 0), as in emon2influx-parser
static inline uint16_t p1MaskCrc16(const char *data, size_t len)
{
  uint16_t crc = 0;
  for( size_t i = 0; i < len; i++ ) {
    crc ^= (uint8_t) data[i];
    for( int b = 0; b < 8; b++ ) {
      crc = ( crc & 1 ) ? (uint16_t) ((crc >> 1) ^ 0xA001) : (uint16_t) (crc >> 1);
    }
  }
  return crc;
}

static inline bool p1MaskIsIdLine(const char *line, size_t len)
{
  if( len >= 11 && memcmp(line, "0-0:96.1.1(", 11) == 0 ) {
    return true;
  }
  return len >= 11 && line[0] == '0' && line[1] == '-' && line[2] >= '0' && line[2] <= '9' &&
         memcmp(line + 3, ":96.1.0(", 8) == 0;
}

static inline int p1MaskHexVal(char c)
{
  if( c >= '0' && c <= '9' ) return c - '0';
  if( c >= 'A' && c <= 'F' ) return c - 'A' + 10;
  if( c >= 'a' && c <= 'f' ) return c - 'a' + 10;
  return -1;
}

// Finds the "!XXXX" line at the end of a telegram. Returns the offset of '!' (and the CRC in *crc),
// or -1 when there is no '!' followed by four hex digits and a line end.
static inline long p1MaskFindCrc(const char *t, size_t len, uint16_t *crc)
{
  size_t pos = 0;
  while( pos < len ) {
    size_t end = pos;
    while( end < len && t[end] != '\n' ) end++;
    if( t[pos] == '!' ) {
      size_t n = end - pos;
      if( n > 0 && t[end - 1] == '\r' ) n--;
      if( n != 5 ) return -1;
      uint16_t v = 0;
      for( size_t i = 1; i < 5; i++ ) {
        int h = p1MaskHexVal(t[pos + i]);
        if( h < 0 ) return -1;
        v = (uint16_t) ((v << 4) | h);
      }
      *crc = v;
      return (long) pos;
    }
    pos = ( end < len ) ? end + 1 : end;
  }
  return -1;
}

static inline bool p1MaskCrcValid(const char *t, size_t len, uint16_t *stored, long *bangPos)
{
  const char *start = (const char *) memchr(t, '/', len);
  *bangPos = p1MaskFindCrc(t, len, stored);
  if( start == NULL || *bangPos < 0 || t + *bangPos < start ) {
    *bangPos = -1;
    return false;
  }
  return p1MaskCrc16(start, (size_t) (t + *bangPos + 1 - start)) == *stored;
}

// Returns the length of the shortened telegram (NUL terminated in out), or 0 when it does not fit in outSize.
static inline size_t p1MaskIds(const char *in, char *out, size_t outSize)
{
  if( in == NULL || out == NULL || outSize == 0 ) {
    return 0;
  }
  size_t inLen = strlen(in);
  size_t o = 0;
  size_t pos = 0;
  while( pos < inLen ) {
    size_t end = pos;
    while( end < inLen && in[end] != '\n' ) end++;
    size_t next = ( end < inLen ) ? end + 1 : end; // include the line ending
    if( !p1MaskIsIdLine(in + pos, end - pos) ) {
      if( o + (next - pos) >= outSize ) {
        out[0] = '\0';
        return 0;
      }
      memcpy(out + o, in + pos, next - pos);
      o += next - pos;
    }
    pos = next;
  }
  out[o] = '\0';

  uint16_t stored;
  long bang;
  if( p1MaskCrcValid(in, inLen, &stored, &bang) ) {
    uint16_t dummy;
    long newBang = p1MaskFindCrc(out, o, &dummy);
    const char *start = (const char *) memchr(out, '/', o);
    if( newBang >= 0 && start != NULL && out + newBang >= start ) {
      uint16_t crc = p1MaskCrc16(start, (size_t) (out + newBang + 1 - start));
      static const char hex[] = "0123456789ABCDEF";
      for( int i = 0; i < 4; i++ ) {
        out[newBang + 1 + i] = hex[(crc >> (12 - 4 * i)) & 0xF];
      }
    }
  }
  return o;
}
