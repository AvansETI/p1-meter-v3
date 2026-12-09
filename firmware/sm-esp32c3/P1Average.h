// 20 s averages in the published telegram (docs/design/2026-12-08-average-telegram.md, issue #100).
// No Arduino dependency, integer arithmetic only, no heap, so it runs in the host test tests/p1_average_host_test.cpp.
//
// push() is called for every received telegram, build() at publish time, reset() after every publish attempt.
// Instantaneous values (whitelist below) become the mean over the window; every other line is copied from the
// last telegram of the window. The CRC of the result is recalculated.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "P1Crc.h"

#define P1AVG_MAX_TELEGRAM 2048

// Averaged OBIS codes (all "1-0:"). Everything else is "last known".
static const char *const P1AVG_CODES[] = {
  "1-0:1.7.0",  "1-0:2.7.0",  "1-0:3.7.0",  "1-0:4.7.0",
  "1-0:21.7.0", "1-0:22.7.0", "1-0:41.7.0", "1-0:42.7.0", "1-0:61.7.0", "1-0:62.7.0",
  "1-0:31.7.0", "1-0:51.7.0", "1-0:71.7.0",
  "1-0:32.7.0", "1-0:52.7.0", "1-0:72.7.0",
};
#define P1AVG_NCODES ((int) (sizeof(P1AVG_CODES) / sizeof(P1AVG_CODES[0])))

// "(" value "*" unit ")" of a line, value parsed into an integer in the unit of its last digit.
struct P1AvgNumber {
  int64_t value;
  uint8_t decimals;   // digits after the '.'
  uint8_t intDigits;  // digits before the '.'
  size_t  start;      // offset of the first digit in the line
  size_t  len;        // length of the number text (digits and '.')
};

class P1Average {
public:
  P1Average() { reset(); wrongCrc = 0; crcSeen_ = false; }

  // Window start. The number of wrong-CRC samples is a diagnostic and is not cleared.
  void reset() {
    nValid = 0;
    last[0] = '\0';
    for( int i = 0; i < P1AVG_NCODES; i++ ) { sum[i] = 0; cnt[i] = 0; dec[i] = 0; }
  }

  uint32_t wrongCrcCount() const { return wrongCrc; }
  bool crcSeen() const { return crcSeen_; } // false for meters without a CRC (DSMR 2.2/3)
  bool hasWindow() const { return nValid > 0; }
  uint16_t samples() const { return nValid; }

  // Adds a telegram. A telegram with a wrong CRC is counted (diagnostics) but still used for the means.
  void push(const char *telegram) {
    size_t len = strlen(telegram);
    if( len == 0 || len >= sizeof(last) ) return;
    uint16_t stored;
    long bang;
    bool valid = p1CrcValid(telegram, len, &stored, &bang);
    if( bang >= 0 ) {
      crcSeen_ = true;
      if( !valid ) wrongCrc++;
    }
    memcpy(last, telegram, len + 1);
    if( nValid < 0xFFFF ) nValid++;

    uint32_t seen = 0; // every code counts once per telegram
    size_t pos = 0;
    while( pos < len ) {
      size_t end = pos;
      while( end < len && telegram[end] != '\n' ) end++;
      int idx = codeIndex(telegram + pos, end - pos);
      if( idx >= 0 && !(seen & (1UL << idx)) ) {
        P1AvgNumber n;
        if( parseNumber(telegram + pos, end - pos, &n) ) {
          seen |= 1UL << idx;
          if( cnt[idx] == 0 ) dec[idx] = n.decimals;
          if( n.decimals == dec[idx] ) {
            sum[idx] += n.value;
            cnt[idx]++;
          }
        }
      }
      pos = ( end < len ) ? end + 1 : end;
    }
  }

  // Writes the averaged telegram. Returns its length, or 0 when there is no valid sample or it does not fit.
  size_t build(char *out, size_t outSize) const {
    if( nValid == 0 || out == NULL || outSize == 0 ) return 0;
    size_t len = strlen(last);
    size_t o = 0;
    size_t pos = 0;
    while( pos < len ) {
      size_t end = pos;
      while( end < len && last[end] != '\n' ) end++;
      size_t next = ( end < len ) ? end + 1 : end;
      const char *line = last + pos;
      size_t lineLen = end - pos;

      int idx = codeIndex(line, lineLen);
      P1AvgNumber n;
      if( idx >= 0 && cnt[idx] > 1 && parseNumber(line, lineLen, &n) && n.decimals == dec[idx] ) {
        // line text up to the number, the formatted mean, then the rest of the line (unit and line ending)
        int64_t c = cnt[idx];
        int64_t mean = (2 * sum[idx] + c) / (2 * c); // half up (values are not negative)
        char num[32];
        size_t numLen = formatNumber(mean, n.intDigits, n.decimals, num, sizeof(num));
        size_t restLen = next - pos - n.start - n.len;
        if( numLen == 0 || o + n.start + numLen + restLen >= outSize ) { out[0] = '\0'; return 0; }
        memcpy(out + o, line, n.start);
        memcpy(out + o + n.start, num, numLen);
        memcpy(out + o + n.start + numLen, line + n.start + n.len, restLen);
        o += n.start + numLen + restLen;
      } else {
        if( o + (next - pos) >= outSize ) { out[0] = '\0'; return 0; }
        memcpy(out + o, line, next - pos);
        o += next - pos;
      }
      pos = next;
    }
    out[o] = '\0';
    p1CrcRewrite(out, o); // the text is no longer the one the meter signed
    return o;
  }

  // Index in P1AVG_CODES of the OBIS code at the start of a line, or -1.
  static int codeIndex(const char *line, size_t len) {
    const char *paren = (const char *) memchr(line, '(', len);
    if( paren == NULL ) return -1;
    size_t n = (size_t) (paren - line);
    for( int i = 0; i < P1AVG_NCODES; i++ ) {
      if( strlen(P1AVG_CODES[i]) == n && memcmp(line, P1AVG_CODES[i], n) == 0 ) return i;
    }
    return -1;
  }

  // Parses the first "(digits[.digits]*unit)" of a line. Anything else (sign, letters) is rejected.
  static bool parseNumber(const char *line, size_t len, P1AvgNumber *n) {
    const char *paren = (const char *) memchr(line, '(', len);
    if( paren == NULL ) return false;
    size_t i = (size_t) (paren - line) + 1;
    n->start = i;
    n->value = 0;
    n->decimals = 0;
    n->intDigits = 0;
    bool dot = false;
    size_t digits = 0;
    for( ; i < len; i++ ) {
      char c = line[i];
      if( c >= '0' && c <= '9' ) {
        if( ++digits > 15 ) return false;
        n->value = n->value * 10 + (c - '0');
        if( dot ) n->decimals++; else n->intDigits++;
      } else if( c == '.' && !dot ) {
        dot = true;
      } else {
        break;
      }
    }
    if( digits == 0 || i >= len || (line[i] != '*' && line[i] != ')') ) return false;
    n->len = i - n->start;
    return true;
  }

  // value / 10^decimals with at least intDigits integer digits (zero padded) and exactly `decimals` decimals.
  static size_t formatNumber(int64_t v, uint8_t intDigits, uint8_t decimals, char *out, size_t outSize) {
    char digits[24];
    size_t nd = 0;
    do { digits[nd++] = (char) ('0' + v % 10); v /= 10; } while( v > 0 && nd < sizeof(digits) );
    while( nd < (size_t) decimals + intDigits && nd < sizeof(digits) ) digits[nd++] = '0';
    size_t need = nd + ( decimals > 0 ? 1 : 0 );
    if( need + 1 > outSize ) return 0;
    size_t o = 0;
    for( size_t k = nd; k > 0; k-- ) {
      if( decimals > 0 && k == (size_t) decimals ) out[o++] = '.';
      out[o++] = digits[k - 1];
    }
    out[o] = '\0';
    return o;
  }

private:
  char     last[P1AVG_MAX_TELEGRAM];
  int64_t  sum[P1AVG_NCODES];
  uint16_t cnt[P1AVG_NCODES];
  uint8_t  dec[P1AVG_NCODES];
  uint16_t nValid;
  uint32_t wrongCrc;
  bool     crcSeen_;
};
