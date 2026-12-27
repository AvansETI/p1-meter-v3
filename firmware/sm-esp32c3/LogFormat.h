// Formatting of event log messages (#126): one size for every log buffer, and a message that does not fit ends
// in "..." instead of being cut off silently. No Arduino dependency (tests/remote_log_host_test.cpp).
#pragma once

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>

#define LOG_MESSAGE_SIZE 160 // Bytes of one message, with terminator

// Marks a cut off message: replaces its end by "...", without splitting a UTF-8 character
static inline void logMarkTruncated(char *out, size_t size)
{
  if( size < 4 ) return;
  size_t at = size - 4;
  while( at > 0 && ( (unsigned char) out[at] & 0xC0 ) == 0x80 ) at--;
  out[at] = out[at + 1] = out[at + 2] = '.';
  out[at + 3] = '\0';
}

static inline void logVFormat(char *out, size_t size, const char *format, va_list args)
{
  int length = vsnprintf(out, size, format, args);
  if( length >= 0 && (size_t) length >= size ) logMarkTruncated(out, size);
}
