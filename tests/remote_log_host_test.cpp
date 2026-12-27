// Host test of RemoteLog (payload, sanitising, rate limit) and a source check that log calls with a secret or
// network detail are local only (issue #82).
//   g++ -std=c++17 -Ifirmware/sm-esp32c3 tests/remote_log_host_test.cpp firmware/sm-esp32c3/RemoteLog.cpp -o /tmp/remote_log_test && /tmp/remote_log_test firmware/sm-esp32c3/sm-esp32c3.ino
#include <stdio.h>
#include <string.h>
#include <string>
#include <fstream>
#include "RemoteLog.h"

static int failed = 0;
#define CHECK(cond) do { if( !(cond) ) { printf("FAIL line %d: %s\n", __LINE__, #cond); failed++; } } while( 0 )

static std::string san(const char *in) { char o[200]; remoteLogSanitize(in, o, sizeof(o)); return o; }

static void testSanitize()
{
  CHECK(san("IP 192.168.1.20, RSSI -60") == "IP <ip>, RSSI -60");
  CHECK(san("NTP server pool.ntp.org is 162.159.200.1") == "NTP server pool.ntp.org is 162.159.200.1");
  CHECK(san("MQTT primary 145.19.1.2:8883 error") == "MQTT primary 145.19.1.2:8883 error");
  CHECK(san("172.16.0.1 172.32.0.1 100.64.0.1 169.254.1.1") == "<ip> 172.32.0.1 <ip> <ip>");
  CHECK(san("gateway 192.168.1.1 mask 255.255.255.0") == "gateway <ip> mask <ip>");
  CHECK(san("MAC aa:BB:cc:11:22:33 and AA-BB-CC-11-22-33") == "MAC <mac> and <mac>");
  remoteLogRememberOwn("145.19.7.8");      // A public address of the own network is hidden too
  CHECK(san("IP 145.19.7.8, NTP 145.19.7.80") == "IP <ip>, NTP 145.19.7.80");
  CHECK(san("version 2026.12.4") == "version 2026.12.4");
  CHECK(san("1.2.3") == "1.2.3");
  CHECK(san("999.1.1.1") == "999.1.1.1");
  CHECK(san("from 10.0.0.5:8080") == "from <ip>:8080");
  CHECK(san("") == "");
  char small[8];
  remoteLogSanitize("192.168.1.1 abcdefgh", small, sizeof(small));
  CHECK(strlen(small) < 8);
}

static void format(char *out, size_t size, const char *fmt, ...)
{
  va_list args;
  va_start(args, fmt);
  logVFormat(out, size, fmt, args);
  va_end(args);
}

static void testPayload()
{
  char out[REMOTE_LOG_PAYLOAD_MAX];
  size_t n = remoteLogBuildPayload(out, sizeof(out), "2026-MNEXT-EMON-V02-AABBCC-DDEEFF", 2, "WiFi connection lost", 123456,
                                   1765190000, "2026.12.4");
  CHECK(n == strlen(out));
  CHECK(std::string(out) == "{\"log\":{\"signature\":\"2026-MNEXT-EMON-V02-AABBCC-DDEEFF\",\"level\":\"warning\","
                            "\"message\":\"WiFi connection lost\",\"uptime_ms\":123456,\"timestamp\":1765190000,\"fw\":\"2026.12.4\"}}");
  remoteLogBuildPayload(out, sizeof(out), "SIG", 3, "x", 5, 0, "dev");
  CHECK(std::string(out) == "{\"log\":{\"signature\":\"SIG\",\"level\":\"error\",\"message\":\"x\",\"uptime_ms\":5,\"fw\":\"dev\"}}");
  remoteLogBuildPayload(out, sizeof(out), "SIG", 1, "say \"hi\"\\\n", 1, 0, "dev");
  CHECK(strstr(out, "say \\\"hi\\\"\\\\\\u000a") != NULL);
  remoteLogBuildPayload(out, sizeof(out), "SIG", 1, "IP 192.168.1.20", 1, 0, "dev");
  CHECK(strstr(out, "192.168") == NULL && strstr(out, "<ip>") != NULL);
  // Small buffer: still valid JSON ending, message shortened
  char small[100];
  n = remoteLogBuildPayload(small, sizeof(small), "SIG", 2, "a long message that does not fit in the small buffer at all", 1, 0, "dev");
  CHECK(n > 0 && n < sizeof(small));
  CHECK(small[n - 1] == '}' && small[n - 2] == '}' && strstr(small, "\"fw\":\"dev\"") != NULL);
  CHECK(remoteLogBuildPayload(small, 20, "SIG", 2, "x", 1, 0, "dev") == 0);
  char medium[130];
  remoteLogBuildPayload(medium, sizeof(medium), "SIG", 2, "a long message that does not fit in this buffer either, not by far", 1, 0, "dev");
  CHECK(strstr(medium, "...\",\"uptime_ms\"") != NULL); // Shortened on purpose, not silently
  // A message longer than the log buffer ends in "..."
  char msg[LOG_MESSAGE_SIZE];
  std::string tooLong(LOG_MESSAGE_SIZE + 40, 'a');
  format(msg, sizeof(msg), "%s", tooLong.c_str());
  CHECK(strlen(msg) == LOG_MESSAGE_SIZE - 1 && strcmp(msg + LOG_MESSAGE_SIZE - 4, "...") == 0);
  char tiny[8];
  format(tiny, sizeof(tiny), "%s", "abc\xc3\xa9zzzz");    // No half UTF-8 character
  CHECK(strcmp(tiny, "abc...") == 0);
  format(tiny, sizeof(tiny), "%s", "fits");
  CHECK(strcmp(tiny, "fits") == 0);
  // The fallback warning with a long server name keeps the port
  format(msg, sizeof(msg), "MQTT %s: plain MQTT on port %s, TLS failed %dx (%s), retried later (%s)", "secondary", "11883", 3,
         "TLS handshake failed", std::string(63, 'h').c_str());
  CHECK(strstr(msg, "port 11883") != NULL);
  // Worst case message of the ring buffer fits the maximum payload
  std::string longMsg(REMOTE_LOG_MESSAGE_MAX - 1, '"');
  n = remoteLogBuildPayload(out, sizeof(out), "2026-MNEXT-EMON-V02-AABBCC-DDEEFF", 2, longMsg.c_str(), 4294967295u, 1765190000, "2026.12.12b4");
  CHECK(n > 0 && n < REMOTE_LOG_PAYLOAD_MAX);
}

static void testLevels()
{
  int l = -1;
  CHECK(remoteLogLevelFromName("debug", &l) && l == 0);
  CHECK(remoteLogLevelFromName("error", &l) && l == 3);
  CHECK(!remoteLogLevelFromName("warn", &l));
  CHECK(!remoteLogLevelFromName(NULL, &l));
  CHECK(std::string(remoteLogLevelName(2)) == "warning");
}

static void testLimiter()
{
  RemoteLogLimiter lim;
  uint32_t t = 1000;
  CHECK(lim.allow(t));                     // a single send is not delayed
  CHECK(!lim.allow(t + SEND_GAP_MS - 1));  // queued sends are spaced
  CHECK(lim.allow(t + SEND_GAP_MS) && lim.allow(t + 2 * SEND_GAP_MS));
  CHECK(!lim.allow(t + 3 * SEND_GAP_MS));  // burst used up
  CHECK(!lim.allow(t + 1999));
  CHECK(lim.allow(t + 2000));              // one token after the interval
  CHECK(!lim.allow(t + 2001));
  int n = 0;                               // refilled to the burst, not more
  for( uint32_t u = t + 100000; u < t + 101500; u += SEND_GAP_MS ) if( lim.allow(u) ) n++;
  CHECK(n == REMOTE_LOG_BURST);
  RemoteLogLimiter wrap;                   // millis() wrap-around
  uint32_t near = 0xFFFFFF00u;
  CHECK(wrap.allow(near) && !wrap.allow(near + 10));
  CHECK(wrap.allow(near + SEND_GAP_MS) && wrap.allow(near + 2 * SEND_GAP_MS) && !wrap.allow(near + 3 * SEND_GAP_MS));
  CHECK(wrap.allow(near + 2000));
}

// Every smLog call whose format or arguments mention a secret or the WiFi name must be smLogLocal
static void testSourceHasNoSecretsInRemoteLog(const char *path)
{
  std::ifstream in(path);
  CHECK(in.good());
  std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  size_t pos = 0;
  int calls = 0;
  while( ( pos = text.find("smLog(", pos) ) != std::string::npos ) {
    bool definition = pos >= 5 && text.compare(pos - 5, 5, "void ") == 0;
    size_t end = text.find(';', pos);
    std::string call = text.substr(pos, end - pos);
    pos += 6;
    if( definition ) continue;
    calls++;
    std::string lower;
    for( char c : call ) lower += (char) tolower((unsigned char) c);
    const char *bad[] = { "password", "passwd", "token", "psk", "secret", "ssid", "credential", "hash" };
    for( const char *word : bad ) {
      // "Web password changed" style texts without a value are fine: only a %s/%d argument list is a leak
      size_t at = lower.find(word);
      if( at == std::string::npos ) continue;
      bool hasArgs = lower.find(",", lower.find("\"", lower.find("\"") + 1)) != std::string::npos;
      if( hasArgs ) {
        printf("FAIL remote log call with '%s' and arguments: %s\n", word, call.c_str());
        failed++;
      }
    }
  }
  CHECK(calls > 20);
}

// WiFi name markers (#96): the name stays in the local text, published text gets the placeholder
static void testSsidRedaction()
{
  char msg[96];
  uint8_t start, len;
  char out[160];

  snprintf(msg, sizeof(msg), "WiFi connected to " REMOTE_LOG_SSID_BEGIN "Homenet-IoT" REMOTE_LOG_SSID_END ", IP 192.168.100.64, RSSI -40 dBm");
  remoteLogExtractSsid(msg, &start, &len);
  CHECK(strcmp(msg, "WiFi connected to Homenet-IoT, IP 192.168.100.64, RSSI -40 dBm") == 0);
  CHECK(start == 18 && len == 11);
  remoteLogRedactSsid(msg, start, len, out, sizeof(out));
  CHECK(strcmp(out, "WiFi connected to <wifi ssid>, IP 192.168.100.64, RSSI -40 dBm") == 0);
  CHECK(san(out) == "WiFi connected to <wifi ssid>, IP <ip>, RSSI -40 dBm");

  // No markers: unchanged
  snprintf(msg, sizeof(msg), "Time synchronised");
  remoteLogExtractSsid(msg, &start, &len);
  CHECK(len == 0 && strcmp(msg, "Time synchronised") == 0);
  remoteLogRedactSsid(msg, start, len, out, sizeof(out));
  CHECK(strcmp(out, "Time synchronised") == 0);

  // Empty name: nothing to redact, markers are gone
  snprintf(msg, sizeof(msg), "stored WiFi yes (" REMOTE_LOG_SSID_BEGIN REMOTE_LOG_SSID_END ")");
  remoteLogExtractSsid(msg, &start, &len);
  CHECK(len == 0 && strcmp(msg, "stored WiFi yes ()") == 0);

  // Message cut off before the end marker: the rest is the name
  snprintf(msg, sizeof(msg), "stored WiFi yes (" REMOTE_LOG_SSID_BEGIN "Homenet-I");
  remoteLogExtractSsid(msg, &start, &len);
  remoteLogRedactSsid(msg, start, len, out, sizeof(out));
  CHECK(strcmp(out, "stored WiFi yes (<wifi ssid>") == 0);
  CHECK(strstr(out, "Homenet") == NULL);

  // A stray end marker never stays in the text
  snprintf(msg, sizeof(msg), "a" REMOTE_LOG_SSID_END "b");
  remoteLogExtractSsid(msg, &start, &len);
  CHECK(strcmp(msg, "ab") == 0 && len == 0);

  // Small output buffer is terminated
  char tiny[8];
  snprintf(msg, sizeof(msg), "to " REMOTE_LOG_SSID_BEGIN "Homenet" REMOTE_LOG_SSID_END);
  remoteLogExtractSsid(msg, &start, &len);
  remoteLogRedactSsid(msg, start, len, tiny, sizeof(tiny));
  CHECK(strlen(tiny) < sizeof(tiny));
}

// smLogSsid() calls must wrap the name in the markers (directly or in the variable built with them)
static void testSsidCallsAreMarked(const char *path)
{
  std::ifstream in(path);
  std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  size_t pos = 0;
  int calls = 0;
  while( ( pos = text.find("smLogSsid(", pos) ) != std::string::npos ) {
    bool definition = pos >= 5 && text.compare(pos - 5, 5, "void ") == 0;
    size_t end = text.find(';', pos);
    std::string call = text.substr(pos, end - pos);
    pos += 10;
    if( definition ) continue;
    calls++;
    bool marked = call.find("REMOTE_LOG_SSID_BEGIN") != std::string::npos || call.find("storedSsid") != std::string::npos;
    if( !marked ) { printf("FAIL smLogSsid call without marker: %s\n", call.c_str()); failed++; }
  }
  CHECK(calls >= 2);
}

int main(int argc, char **argv)
{
  testSanitize();
  testPayload();
  testLevels();
  testLimiter();
  testSsidRedaction();
  if( argc > 1 ) { testSourceHasNoSecretsInRemoteLog(argv[1]); testSsidCallsAreMarked(argv[1]); }
  if( failed == 0 ) printf("remote_log_host_test: all ok\n");
  return failed == 0 ? 0 : 1;
}
