// Host test of WebLogic (validation, login rate limit, CSRF/Origin, constant-time compare, sessions, JSON errors).
//   g++ -std=c++17 -Ifirmware/sm-esp32c3 tests/web_logic_host_test.cpp firmware/sm-esp32c3/WebLogic.cpp -o /tmp/web_logic_test && /tmp/web_logic_test
#include <stdio.h>
#include <string.h>
#include <string>
#include "WebLogic.h"

static int failed = 0;
#define CHECK(cond) do { if( !(cond) ) { printf("FAIL line %d: %s\n", __LINE__, #cond); failed++; } } while( 0 )

static void testValidation()
{
  CHECK(webValidDnsAddress("8.8.8.8"));
  CHECK(webValidDnsAddress("192.168.100.1"));
  CHECK(!webValidDnsAddress(""));
  CHECK(!webValidDnsAddress("0.0.0.0"));
  CHECK(!webValidDnsAddress("255.255.255.255"));
  CHECK(!webValidDnsAddress("1.2.3"));
  CHECK(!webValidDnsAddress("1.2.3.4.5"));
  CHECK(!webValidDnsAddress("256.1.1.1"));
  CHECK(!webValidDnsAddress("1.2.3.x"));
  CHECK(!webValidDnsAddress("1.2.3.4 "));
  CHECK(!webValidDnsAddress("1..2.3"));
  CHECK(!webValidDnsAddress(NULL));
  CHECK(!webValidTcpPort(1023));
  CHECK(webValidTcpPort(1024));
  CHECK(webValidTcpPort(3141));
  CHECK(webValidTcpPort(65535));
  CHECK(!webValidTcpPort(65536));
  CHECK(!webValidTcpPort(80));
  CHECK(!webValidTcpPort(-1));

  CHECK(webValidBaud(115200));
  CHECK(webValidBaud(9600));
  CHECK(!webValidBaud(19200));
  CHECK(webValidBaud(0)); // not set
  CHECK(!webValidBaud(-1));

  CHECK(!webValidSsid(""));
  CHECK(webValidSsid("a"));
  CHECK(webValidSsid(std::string(32, 'x').c_str()));
  CHECK(!webValidSsid(std::string(33, 'x').c_str()));
  CHECK(!webValidSsid(NULL));

  CHECK(webValidWifiPassword(""));
  CHECK(!webValidWifiPassword("1234567"));
  CHECK(webValidWifiPassword("12345678"));
  CHECK(webValidWifiPassword(std::string(63, 'x').c_str()));
  CHECK(!webValidWifiPassword(std::string(64, 'x').c_str()));

  CHECK(!webValidPassword("short"));
  CHECK(webValidPassword("longenough"));
  CHECK(!webValidPassword(std::string(65, 'x').c_str()));

  CHECK(webValidMqttHost("mqtt.sendlab.nl"));
  CHECK(webValidMqttHost("192.168.1.5"));
  CHECK(!webValidMqttHost(""));
  CHECK(!webValidMqttHost("host name"));
  CHECK(!webValidMqttHost("host:1883"));
  CHECK(webValidMqttHost(std::string(127, 'a').c_str()));
  CHECK(!webValidMqttHost(std::string(128, 'a').c_str()));
  CHECK(webValidMqttPort(1883));
  CHECK(!webValidMqttPort(0));
  CHECK(!webValidMqttPort(65536));
  CHECK(webValidMqttUser(""));
  CHECK(webValidMqttUser(std::string(31, 'u').c_str()));
  CHECK(!webValidMqttUser(std::string(32, 'u').c_str()));
  CHECK(!webValidMqttUser("a\nb"));
  CHECK(webValidMqttPassword(std::string(31, 'p').c_str()));
  CHECK(!webValidMqttPassword(std::string(32, 'p').c_str()));

  CHECK(webValidChannel("stable"));
  CHECK(webValidChannel("prerelease"));
  CHECK(webValidChannel("beta"));
  CHECK(!webValidChannel(""));

  long v = 0;
  CHECK(webParseUint("3141", &v) && v == 3141);
  CHECK(!webParseUint("", &v));
  CHECK(!webParseUint("-5", &v));
  CHECK(!webParseUint("12a", &v));
  CHECK(!webParseUint("1234567890", &v));
}

static void testRateLimit()
{
  CHECK(webLoginDelaySeconds(0) == 0);
  CHECK(webLoginDelaySeconds(4) == 0);
  CHECK(webLoginDelaySeconds(5) == 30);
  CHECK(webLoginDelaySeconds(6) == 60);
  CHECK(webLoginDelaySeconds(7) == 120);
  CHECK(webLoginDelaySeconds(8) == 240);
  CHECK(webLoginDelaySeconds(9) == 480);
  CHECK(webLoginDelaySeconds(10) == 600);
  CHECK(webLoginDelaySeconds(1000) == 600);

  WebLoginState st = {};
  CHECK(webLoginRetryAfter(&st, 100) == 0);
  for( int i = 0; i < 4; i++ ) webLoginFailure(&st, 100 + i);
  CHECK(webLoginRetryAfter(&st, 104) == 0);
  webLoginFailure(&st, 110); // 5th
  CHECK(webLoginRetryAfter(&st, 110) == 30);
  CHECK(webLoginRetryAfter(&st, 125) == 15);
  CHECK(webLoginRetryAfter(&st, 140) == 0);
  webLoginFailure(&st, 140); // 6th
  CHECK(webLoginRetryAfter(&st, 140) == 60);
  CHECK(webLoginRetryAfter(&st, 100000) == 0); // No reset by time in the delay phase, but the wait is over
  CHECK(st.failures == 6);
  webLoginSuccess(&st);
  CHECK(st.failures == 0 && webLoginRetryAfter(&st, 141) == 0);

  // Failures spread over more than 10 minutes do not add up
  WebLoginState slow = {};
  for( int i = 0; i < 20; i++ ) webLoginFailure(&slow, 1000 + i * 200);
  CHECK(webLoginRetryAfter(&slow, 1000 + 19 * 200) == 0);
  CHECK(slow.failures < WEB_LOGIN_FREE_FAILURES);
}

static void testCsrfOrigin()
{
  CHECK(webCsrfOk("abc123", "abc123"));
  CHECK(!webCsrfOk("abc123", "abc124"));
  CHECK(!webCsrfOk("abc123", "abc12"));
  CHECK(!webCsrfOk("abc123", ""));
  CHECK(!webCsrfOk("abc123", NULL));
  CHECK(!webCsrfOk("", ""));
  CHECK(!webCsrfOk(NULL, "x"));

  CHECK(webOriginOk(NULL, "192.168.1.5"));
  CHECK(webOriginOk("", "192.168.1.5"));
  CHECK(webOriginOk("http://192.168.1.5", "192.168.1.5"));
  CHECK(webOriginOk("http://diy_smartmeter.local", "DIY_smartmeter.local"));
  CHECK(webOriginOk("http://192.168.1.5:8080", "192.168.1.5:8080"));
  CHECK(!webOriginOk("http://evil.example", "192.168.1.5"));
  CHECK(!webOriginOk("http://192.168.1.5.evil.example", "192.168.1.5"));
  CHECK(!webOriginOk("http://192.168.1.5:8080", "192.168.1.5"));
  CHECK(!webOriginOk("null", "192.168.1.5"));
  CHECK(!webOriginOk("ftp://192.168.1.5", "192.168.1.5"));
  CHECK(!webOriginOk("http://192.168.1.5", NULL));
}

static void testConstTime()
{
  const uint8_t a[] = { 1, 2, 3, 4 }, b[] = { 1, 2, 3, 4 }, c[] = { 1, 2, 3, 5 }, d[] = { 1, 2, 3 };
  CHECK(webConstTimeEqual(a, 4, b, 4));
  CHECK(!webConstTimeEqual(a, 4, c, 4));
  CHECK(!webConstTimeEqual(a, 4, d, 3));
  CHECK(webConstTimeEqual(a, 0, b, 0));
}

static void fillRandom(uint8_t *r, uint8_t seed)
{
  for( int i = 0; i < WEB_RANDOM_BYTES; i++ ) r[i] = (uint8_t) (seed * 31 + i);
}

static void testSessions()
{
  WebSessionTable t;
  webSessionInit(&t);
  uint8_t r[WEB_RANDOM_BYTES];

  fillRandom(r, 1);
  WebSession *s1 = webSessionCreate(&t, 1000, r);
  CHECK(strlen(s1->token) == 32 && strlen(s1->csrf) == 32);
  CHECK(strcmp(s1->token, s1->csrf) != 0);
  char tok1[WEB_TOKEN_HEX_SIZE];
  strcpy(tok1, s1->token);
  CHECK(webSessionFind(&t, tok1, 1100) != NULL);
  CHECK(webSessionFind(&t, "nonsense", 1100) == NULL);
  CHECK(webSessionFind(&t, NULL, 1100) == NULL);

  // Idle expiry counts from the last use
  CHECK(webSessionFind(&t, tok1, 1100 + WEB_SESSION_IDLE_S - 1) != NULL);
  CHECK(webSessionFind(&t, tok1, 1100 + 2 * WEB_SESSION_IDLE_S - 2) != NULL);
  CHECK(webSessionFind(&t, tok1, 1100 + 3 * WEB_SESSION_IDLE_S) == NULL);

  // Maximum of 3: the oldest is dropped
  webSessionClear(&t);
  char toks[4][WEB_TOKEN_HEX_SIZE];
  for( int i = 0; i < 4; i++ ) {
    fillRandom(r, 10 + i);
    strcpy(toks[i], webSessionCreate(&t, 2000 + i, r)->token);
  }
  CHECK(webSessionFind(&t, toks[0], 2010) == NULL);
  CHECK(webSessionFind(&t, toks[1], 2010) != NULL);
  CHECK(webSessionFind(&t, toks[2], 2010) != NULL);
  CHECK(webSessionFind(&t, toks[3], 2010) != NULL);

  webSessionRemove(&t, toks[2]);
  CHECK(webSessionFind(&t, toks[2], 2011) == NULL);
  CHECK(webSessionFind(&t, toks[3], 2011) != NULL);

  // Expired sessions make room before a live one is dropped
  fillRandom(r, 40);
  webSessionCreate(&t, 2012, r); // Takes the free slot
  fillRandom(r, 41);
  webSessionCreate(&t, 2012 + WEB_SESSION_IDLE_S, r); // Others expired
  CHECK(webSessionFind(&t, toks[1], 2012 + WEB_SESSION_IDLE_S) == NULL);
}

static void testJson()
{
  char buf[128];
  size_t n = webJsonOk(buf, sizeof(buf));
  CHECK(strcmp(buf, "{\"ok\":true}") == 0 && n == strlen(buf));

  n = webJsonError(buf, sizeof(buf), "invalid port", 0);
  CHECK(strcmp(buf, "{\"ok\":false,\"error\":\"invalid port\"}") == 0 && n == strlen(buf));

  webJsonError(buf, sizeof(buf), "too many attempts", 30);
  CHECK(strcmp(buf, "{\"ok\":false,\"error\":\"too many attempts\",\"retry_after\":30}") == 0);

  webJsonError(buf, sizeof(buf), "say \"hi\"\\\n", 0);
  CHECK(strcmp(buf, "{\"ok\":false,\"error\":\"say \\\"hi\\\"\\\\\\u000a\"}") == 0);

  char tiny[24];
  webJsonError(tiny, sizeof(tiny), "a very long message that does not fit", 0);
  size_t tl = strlen(tiny);
  CHECK(tl < sizeof(tiny) && strcmp(tiny + tl - 2, "\"}") == 0); // Truncated, still closed
}

static void testWifiChange()
{
  CHECK(webWifiNext(WEB_WIFI_IDLE, WEB_WIFI_EV_START) == WEB_WIFI_PENDING);
  CHECK(webWifiNext(WEB_WIFI_IDLE, WEB_WIFI_EV_TIMEOUT) == WEB_WIFI_IDLE);
  CHECK(webWifiNext(WEB_WIFI_PENDING, WEB_WIFI_EV_START) == WEB_WIFI_PENDING); // Busy
  CHECK(webWifiNext(WEB_WIFI_PENDING, WEB_WIFI_EV_SETTLED) == WEB_WIFI_TRYING_NEW);
  CHECK(webWifiNext(WEB_WIFI_TRYING_NEW, WEB_WIFI_EV_CONNECTED) == WEB_WIFI_IDLE);
  CHECK(webWifiNext(WEB_WIFI_TRYING_NEW, WEB_WIFI_EV_TIMEOUT) == WEB_WIFI_RESTORING_OLD);
  CHECK(webWifiNext(WEB_WIFI_TRYING_NEW, WEB_WIFI_EV_START) == WEB_WIFI_TRYING_NEW);
  CHECK(webWifiNext(WEB_WIFI_RESTORING_OLD, WEB_WIFI_EV_CONNECTED) == WEB_WIFI_IDLE);
  CHECK(webWifiNext(WEB_WIFI_RESTORING_OLD, WEB_WIFI_EV_TIMEOUT) == WEB_WIFI_GIVE_UP);
  CHECK(webWifiNext(WEB_WIFI_GIVE_UP, WEB_WIFI_EV_CONNECTED) == WEB_WIFI_GIVE_UP);
}

static void testMeterIdent()
{
  char code[WEB_METER_CODE_SIZE], model[WEB_METER_MODEL_SIZE];
  CHECK(webParseMeterIdent("/ISk5\\2ME382-1003\r\n\r\n0-0:96.1.1(4B)\r\n", code, model));
  CHECK(strcmp(code, "ISk") == 0);
  CHECK(strcmp(model, "ME382-1003") == 0);
  CHECK(strcmp(webMeterBrand(code), "Iskra") == 0);
  CHECK(webParseMeterIdent("/KFM5KAIFA-METER\r\n", code, model));
  CHECK(strcmp(code, "KFM") == 0);
  CHECK(strcmp(model, "KAIFA-METER") == 0);
  CHECK(strcmp(webMeterBrand(code), "Kaifa") == 0);
  CHECK(webParseMeterIdent("/XMX5LGBBFFB231234567\r\n", code, model));
  CHECK(webMeterBrand(code) == NULL);       // Unknown id: the UI shows the code itself
  CHECK(strcmp(model, "LGBBFFB231234567") == 0);
  CHECK(!webParseMeterIdent("ISk5\\2ME382", code, model));
  CHECK(!webParseMeterIdent("/IS", code, model));
  CHECK(!webParseMeterIdent("/12k5abc", code, model));
  CHECK(!webParseMeterIdent(NULL, code, model));
  CHECK(webMeterBrand("isk") != NULL);
  CHECK(webMeterBrand("") == NULL);
}

static void testHours()
{
  const char *tg = "/ISk5\\2ME382-1003\r\n1-0:1.8.1(60985.361*kWh)\r\n1-0:1.8.2(30173.668*kWh)\r\n"
                   "1-0:2.8.1(11489.888*kWh)\r\n1-0:2.8.2(25271.330*kWh)\r\n!\r\n";
  uint32_t c, p;
  CHECK(webParseP1Totals(tg, &c, &p));
  CHECK(c == 91159029u);
  CHECK(p == 36761218u);
  CHECK(!webParseP1Totals("/ISk5\\2X\r\n1-0:1.8.1(1.000*kWh)\r\n!\r\n", &c, &p));
  CHECK(webParseP1Totals("1-0:1.8.1(0001.5*kWh)1-0:1.8.2(2*kWh)1-0:2.8.1(0*kWh)1-0:2.8.2(0.25*kWh)", &c, &p));
  CHECK(c == 3500u && p == 250u);

  WebHourHistory q;
  webHhInit(&q);
  uint32_t t0 = 3600u * 2000 + 100;                 // 100 s into hour 2000
  webHhUpdate(&q, 0, 1000, 0);                     // No clock: ignored
  CHECK(!q.started);
  webHhUpdate(&q, t0, 1000, 50);
  CHECK(q.started && q.first == 2000 && q.count == 0);
  CHECK(webHhRunning(&q, 1100, false) == WEB_HH_GAP);   // Partial first hour
  webHhUpdate(&q, t0 + 1600, 1100, 50);                  // Same hour: nothing
  CHECK(q.count == 0);
  webHhUpdate(&q, t0 + 3500, 1200, 60);                  // Hour 2001: the first hour was partial, a gap
  CHECK(q.count == 1 && q.cons[0] == WEB_HH_GAP);
  CHECK(webHhRunning(&q, 1250, false) == 50);
  webHhUpdate(&q, t0 + 3600 + 3500, 1500, 90);            // Hour 2002: 300 Wh and 30 Wh
  CHECK(q.count == 2 && q.cons[1] == 300 && q.prod[1] == 30);
  webHhUpdate(&q, t0 + 4 * 3600 + 3500, 2000, 100);       // Hour 2005: 2002 was complete only to 2003 -> gaps
  CHECK(q.count == 5);
  CHECK(q.cons[2] == WEB_HH_GAP && q.cons[3] == WEB_HH_GAP && q.cons[4] == WEB_HH_GAP);
  webHhUpdate(&q, t0 + 6 * 3600, 1900, 100);             // Hour 2006, but totals went down: gap, no wrap
  CHECK(q.count == 6 && q.cons[5] == WEB_HH_GAP);
  webHhUpdate(&q, (q.first + q.count) * 3600u - 5, 1900, 100);  // A few seconds back over the hour: ignored
  CHECK(q.count == 6);
  webHhUpdate(&q, t0 - 20000, 100, 100);                 // Clock stepped back: start again
  CHECK(q.count == 0 && q.started);
  // Window of 24 bars: the oldest drops out
  webHhInit(&q);
  uint32_t t = 3600u * 5000;
  webHhUpdate(&q, t, 0, 0);
  for( int i = 1; i <= 100; i++ ) webHhUpdate(&q, t + 3600u * i, 100u * i, 0);
  CHECK(q.count == WEB_HH_SIZE);
  CHECK(q.first == 5000 + 100 - WEB_HH_SIZE);
  CHECK(q.cons[WEB_HH_SIZE - 1] == 100);
  // A huge forward step does not loop for ever and keeps the window
  webHhUpdate(&q, t + 3600u * 1000000, 99999, 0);
  CHECK(q.count == WEB_HH_SIZE && q.first + q.count == 5000 + 1000000);

  // Net power: average per step, gaps, window, clock steps
  int32_t w = 0;
  CHECK(webParseP1NetPower("1-0:1.7.0(00.670*kW)\r\n1-0:2.7.0(00.000*kW)\r\n", &w) && w == 670);
  CHECK(webParseP1NetPower("1-0:1.7.0(00.000*kW)1-0:2.7.0(01.5*kW)", &w) && w == -1500);
  CHECK(!webParseP1NetPower("1-0:1.7.0(00.670*kW)", &w));

  static WebPowerHistory pw;
  webPwInit(&pw);
  uint32_t s0 = (uint32_t) WEB_PW_STEP_S * 1000;
  webPwUpdate(&pw, 0, 100);                           // No clock: ignored
  CHECK(!pw.started && webPwRunning(&pw) == WEB_PW_GAP);
  webPwUpdate(&pw, s0, 1000);
  webPwUpdate(&pw, s0 + 10, 2000);
  CHECK(pw.count == 0 && webPwRunning(&pw) == 150);
  webPwUpdate(&pw, s0 + WEB_PW_STEP_S, -505);         // Next step: the average is stored
  CHECK(pw.count == 1 && pw.net[0] == 150 && webPwRunning(&pw) == -51);
  webPwUpdate(&pw, s0 + 3 * WEB_PW_STEP_S, 0);        // One step without telegrams
  CHECK(pw.count == 3 && pw.net[2] == WEB_PW_GAP);
  webPwUpdate(&pw, s0 + 2 * WEB_PW_STEP_S, 9999);     // One step back: ignored
  CHECK(pw.count == 3 && pw.samples == 1);
  webPwUpdate(&pw, s0, 0);                            // Further back: start again
  CHECK(pw.count == 0 && pw.first == 1000);
  webPwUpdate(&pw, s0 + 10, 2000000);                 // Saturates
  CHECK(webPwRunning(&pw) == INT16_MAX);
  for( int i = 1; i <= WEB_PW_SIZE + 5; i++ ) webPwUpdate(&pw, s0 + (uint32_t) WEB_PW_STEP_S * i, 10 * i);
  CHECK(pw.count == WEB_PW_SIZE && pw.first == 1000 + 5 && pw.net[WEB_PW_SIZE - 1] == WEB_PW_SIZE + 4);
  webPwUpdate(&pw, s0 + (uint32_t) WEB_PW_STEP_S * 3000000, 40);
  CHECK(pw.count == WEB_PW_SIZE && pw.first + pw.count == 1000 + 3000000 && pw.net[0] == WEB_PW_GAP);
}

static void testMqttServersDistinct()
{
  CHECK(!webMqttServersDistinct("broker.example.com", 1883, "broker.example.com", 1883));
  CHECK(!webMqttServersDistinct("Broker.Example.COM", 1883, "broker.example.com", 1883));
  CHECK(webMqttServersDistinct("broker.example.com", 1883, "broker.example.com", 8883));
  CHECK(webMqttServersDistinct("broker.example.com", 1883, "broker2.example.com", 1883));
  CHECK(webMqttServersDistinct("broker", 1883, "broker.example.com", 1883)); // prefix is not equal
  CHECK(webMqttServersDistinct("broker.example.com", 1883, "broker", 1883));
}

static void testMeterScan()
{
  CHECK(webP1MeterConnected(true, 0, 60000));
  CHECK(webP1MeterConnected(true, 60000, 60000));
  CHECK(!webP1MeterConnected(true, 60001, 60000));
  CHECK(!webP1MeterConnected(false, 0, 60000)); // never a telegram
  CHECK(webP1ScanBaud(0) == 115200 && webP1ScanBaud(1) == 9600);
  CHECK(webP1ScanBaud(2) == 115200 && webP1ScanBaud(3) == 9600);
  CHECK(WEB_P1_SCAN_STEPS * WEB_P1_SCAN_STEP_MS == 80000UL);
}

static void testAutoScan()
{
  const uint32_t d = WEB_P1_AUTOSCAN_DELAY_MS, r = WEB_P1_AUTOSCAN_RETRY_MS;
  // baudEmpty, wifi, portal, otaIdle, scanActive, meterConnected, uptime, hadRun, sinceLastRun
  CHECK(webP1AutoScanDue(true, true, false, true, false, false, d, false, 0));
  CHECK(!webP1AutoScanDue(true, true, false, true, false, false, d - 1, false, 0));
  CHECK(!webP1AutoScanDue(false, true, false, true, false, false, d, false, 0));
  CHECK(!webP1AutoScanDue(true, false, false, true, false, false, d, false, 0));
  CHECK(!webP1AutoScanDue(true, true, true, true, false, false, d, false, 0));
  CHECK(!webP1AutoScanDue(true, true, false, false, false, false, d, false, 0));
  CHECK(!webP1AutoScanDue(true, true, false, true, true, false, d, false, 0));
  CHECK(!webP1AutoScanDue(true, true, false, true, false, true, d, false, 0));
  CHECK(!webP1AutoScanDue(true, true, false, true, false, false, d + r, true, r - 1));
  CHECK(webP1AutoScanDue(true, true, false, true, false, false, d + r, true, r));
}

int main()
{
  testValidation();
  testRateLimit();
  testCsrfOrigin();
  testConstTime();
  testSessions();
  testJson();
  testWifiChange();
  testMeterIdent();
  testHours();
  testMeterScan();
  testAutoScan();
  testMqttServersDistinct();
  if( failed == 0 ) printf("All web logic tests passed\n");
  return failed == 0 ? 0 : 1;
}
