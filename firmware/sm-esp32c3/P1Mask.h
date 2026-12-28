// Removes the meter identifiers from a P1 telegram before publishing (docs/design/2026-12-08-mask-meter-ids.md, issue #99).
// No Arduino dependency, so it runs in the host test tests/p1_mask_host_test.cpp.
// Dropped lines: 0-0:96.1.1( (electricity meter) and 0-<digit>:96.1.0( (M-Bus devices). All other lines are
// copied byte for byte. A valid CRC is recalculated for the shortened telegram; a wrong CRC is left as is.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "P1Crc.h"

static inline bool p1MaskIsIdLine(const char *line, size_t len)
{
  if( len >= 11 && memcmp(line, "0-0:96.1.1(", 11) == 0 ) {
    return true;
  }
  return len >= 11 && line[0] == '0' && line[1] == '-' && line[2] >= '0' && line[2] <= '9' &&
         memcmp(line + 3, ":96.1.0(", 8) == 0;
}

// Returns the length of the shortened telegram (NUL terminated in out), or 0 when it does not fit in outSize.
// out may be the same buffer as in: a line only ever moves towards the start.
static inline size_t p1MaskIds(const char *in, char *out, size_t outSize)
{
  if( in == NULL || out == NULL || outSize == 0 ) {
    return 0;
  }
  size_t inLen = strlen(in);
  uint16_t stored;
  long bang;
  bool crcValid = p1CrcValid(in, inLen, &stored, &bang); // before writing: out may be in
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
      memmove(out + o, in + pos, next - pos);
      o += next - pos;
    }
    pos = next;
  }
  out[o] = '\0';

  if( crcValid ) {
    p1CrcRewrite(out, o);
  }
  return o;
}
