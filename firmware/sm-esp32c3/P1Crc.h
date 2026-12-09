// CRC handling of DSMR 4/5 telegrams, shared by P1Mask.h (#99) and P1Average.h (#100).
// No Arduino dependency, so it runs in the host tests.
// A telegram ends with "!XXXX": CRC-16/ARC (polynomial 0xA001 reflected, init 0) over '/' up to and including '!'.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static inline uint16_t p1Crc16(const char *data, size_t len)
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

static inline int p1HexVal(char c)
{
  if( c >= '0' && c <= '9' ) return c - '0';
  if( c >= 'A' && c <= 'F' ) return c - 'A' + 10;
  if( c >= 'a' && c <= 'f' ) return c - 'a' + 10;
  return -1;
}

// Finds the "!XXXX" line at the end of a telegram. Returns the offset of '!' (and the CRC in *crc),
// or -1 when there is no '!' followed by four hex digits and a line end.
static inline long p1FindCrc(const char *t, size_t len, uint16_t *crc)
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
        int h = p1HexVal(t[pos + i]);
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

// True when the telegram has a "!XXXX" CRC that matches its content. *bangPos is the offset of '!' or -1
// when the telegram has no CRC (DSMR 2.2/3).
static inline bool p1CrcValid(const char *t, size_t len, uint16_t *stored, long *bangPos)
{
  const char *start = (const char *) memchr(t, '/', len);
  *bangPos = p1FindCrc(t, len, stored);
  if( start == NULL || *bangPos < 0 || t + *bangPos < start ) {
    *bangPos = -1;
    return false;
  }
  return p1Crc16(start, (size_t) (t + *bangPos + 1 - start)) == *stored;
}

// Replaces the four hex digits after '!' by the CRC of the current content. No-op without "!XXXX".
static inline void p1CrcRewrite(char *t, size_t len)
{
  uint16_t dummy;
  long bang = p1FindCrc(t, len, &dummy);
  const char *start = (const char *) memchr(t, '/', len);
  if( bang < 0 || start == NULL || t + bang < start ) {
    return;
  }
  uint16_t crc = p1Crc16(start, (size_t) (t + bang + 1 - start));
  static const char hex[] = "0123456789ABCDEF";
  for( int i = 0; i < 4; i++ ) {
    t[bang + 1 + i] = hex[(crc >> (12 - 4 * i)) & 0xF];
  }
}
