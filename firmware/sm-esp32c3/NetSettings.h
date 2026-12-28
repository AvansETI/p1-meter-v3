// DHCP or a fixed IP address (docs/design/2026-12-28-fixed-ip.md, issue #160). Pure logic, no Arduino dependency,
// so it runs in the host test tests/net_settings_host_test.cpp.
#pragma once

#include <stdint.h>
#include <string.h>

#define NET_TRIAL_MS 120000UL // A change of address is undone unless confirmed within this time
#define NET_NAME_DEFAULT "p1-meter"
#define NET_NAME_SIZE 32 // 31 characters: the longest host name the core takes

struct NetConfig {
  bool fixed = false;
  char ip[16] = "";
  char mask[16] = "";
  char gateway[16] = "";
  char dns1[16] = ""; // With DHCP: optional override of the DHCP servers
  char dns2[16] = "";
};

// Device name (mDNS and DHCP host name, #173): a-z, 0-9 and "-", not at the start or end. Writes it in lower case to
// out (NET_NAME_SIZE); false and out unchanged when the name cannot be used.
static inline bool netName(const char *text, char *out)
{
  size_t len = strlen(text);
  if( len == 0 || len >= NET_NAME_SIZE || text[0] == '-' || text[len - 1] == '-' ) return false;
  char lower[NET_NAME_SIZE];
  for( size_t i = 0; i <= len; i++ ) {
    char c = text[i];
    if( c >= 'A' && c <= 'Z' ) c = (char) (c - 'A' + 'a');
    if( i < len && !( (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ) ) return false;
    lower[i] = c;
  }
  memcpy(out, lower, len + 1);
  return true;
}

// Dotted quad to host order number; false for anything else
static inline bool netParseIp(const char *text, uint32_t *out)
{
  uint32_t value = 0;
  for( int part = 0; part < 4; part++ ) {
    unsigned v = 0;
    int digits = 0;
    while( *text >= '0' && *text <= '9' && digits < 4 ) {
      v = v * 10 + (unsigned) (*text++ - '0');
      digits++;
    }
    if( digits == 0 || digits > 3 || v > 255 ) return false;
    value = value << 8 | v;
    if( part < 3 && *text++ != '.' ) return false;
  }
  *out = value;
  return *text == '\0';
}

// An address a host or server can have: not 0.x, loopback, multicast or above
static inline bool netUsableIp(const char *text, uint32_t *out)
{
  return netParseIp(text, out) && (*out >> 24) != 0 && (*out >> 24) != 127 && (*out >> 24) < 224;
}

// NULL when the settings can be used, otherwise what is wrong
static inline const char *netCheck(const NetConfig &c)
{
  uint32_t ip = 0, mask = 0, gw = 0, dns = 0;
  if( c.dns1[0] != '\0' && !netUsableIp(c.dns1, &dns) ) return "DNS servers must be IPv4 addresses such as 8.8.8.8";
  if( c.dns2[0] != '\0' && !netUsableIp(c.dns2, &dns) ) return "DNS servers must be IPv4 addresses such as 8.8.8.8";
  if( c.dns1[0] == '\0' && c.dns2[0] != '\0' ) return "fill in the primary DNS server first";
  if( !c.fixed ) return NULL;
  if( !netUsableIp(c.ip, &ip) ) return "not a usable IP address";
  if( !netParseIp(c.mask, &mask) || (~mask & (~mask + 1)) != 0 || mask < 0xFF000000UL || mask > 0xFFFFFFFCUL ) {
    return "not a usable subnet mask (/8 to /30), for example 255.255.255.0";
  }
  if( !netUsableIp(c.gateway, &gw) ) return "not a usable gateway address";
  if( (ip & mask) != (gw & mask) ) return "the address and the gateway are not in the same subnet";
  if( ip == gw ) return "the address is the same as the gateway";
  if( (ip & ~mask) == 0 || (ip & ~mask) == ~mask ) return "the address is the network or broadcast address";
  if( c.dns1[0] == '\0' ) return "a fixed address needs a DNS server";
  return NULL;
}

// A change that can make the kit unreachable has to be confirmed; DNS servers alone do not
static inline bool netNeedsTrial(const NetConfig &was, const NetConfig &now)
{
  if( was.fixed != now.fixed ) return true;
  return now.fixed && (strcmp(was.ip, now.ip) != 0 || strcmp(was.mask, now.mask) != 0 ||
                       strcmp(was.gateway, now.gateway) != 0);
}

// Seconds left of a trial that started at startMs (wrap-safe); 0 = expired
static inline uint32_t netTrialLeft(uint32_t startMs, uint32_t nowMs)
{
  uint32_t gone = nowMs - startMs;
  return gone >= NET_TRIAL_MS ? 0 : (NET_TRIAL_MS - gone + 999) / 1000;
}
