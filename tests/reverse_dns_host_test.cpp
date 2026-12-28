// Host test of ReverseDns.h (#158).
//   g++ -std=c++17 -Wall -Wextra -Ifirmware/sm-esp32c3 tests/reverse_dns_host_test.cpp -o /tmp/reverse_dns_test && /tmp/reverse_dns_test
#include <stdio.h>
#include <string>
#include <vector>
#include "ReverseDns.h"

static int failed = 0;
#define CHECK(c) do { if( !(c) ) { printf("FAIL line %d: %s\n", __LINE__, #c); failed++; } } while(0)

typedef std::vector<uint8_t> Bytes;

static Bytes encoded(const std::string &name)
{
  Bytes out;
  size_t start = 0;
  while( start <= name.size() ) {
    size_t dot = name.find('.', start);
    if( dot == std::string::npos ) dot = name.size();
    out.push_back((uint8_t) (dot - start));
    out.insert(out.end(), name.begin() + start, name.begin() + dot);
    start = dot + 1;
  }
  out.push_back(0);
  return out;
}

static Bytes query()
{
  const uint8_t ip[4] = {192, 168, 1, 10};
  Bytes q(RDNS_QUERY_SIZE);
  q.resize(rdnsBuildQuery(q.data(), q.size(), 0x1234, ip));
  return q;
}

// Response with one record of the given type; the record name points to the question
static Bytes reply(const Bytes &rdata, uint8_t type = 12, uint8_t rcode = 0)
{
  Bytes p = query();
  p[2] = 0x81;
  p[3] = (uint8_t) (0x80 | rcode);
  p[7] = 1;
  const uint8_t rr[] = {0xC0, 12, 0, type, 0, 1, 0, 0, 0, 60, 0, (uint8_t) rdata.size()};
  p.insert(p.end(), rr, rr + sizeof(rr));
  p.insert(p.end(), rdata.begin(), rdata.end());
  return p;
}

static RdnsResult parse(const Bytes &p, std::string *name = NULL)
{
  Bytes q = query();
  char out[RDNS_NAME_SIZE];
  // An exact size copy lets AddressSanitizer see reads outside the packet
  Bytes copy(p.begin(), p.end());
  RdnsResult r = rdnsParse(copy.data(), copy.size(), q.data(), q.size(), out, sizeof(out));
  if( name ) *name = out;
  return r;
}

int main()
{
  Bytes q = query();
  Bytes arpa = encoded("10.1.168.192.in-addr.arpa");
  CHECK(q.size() == 12 + arpa.size() + 4);
  CHECK(q[0] == 0x12 && q[1] == 0x34 && q[5] == 1);
  CHECK(memcmp(q.data() + 12, arpa.data(), arpa.size()) == 0);
  const uint8_t longest[4] = {255, 255, 255, 255};
  uint8_t buf[RDNS_QUERY_SIZE];
  CHECK(rdnsBuildQuery(buf, sizeof(buf), 1, longest) > 0);
  CHECK(rdnsBuildQuery(buf, 10, 1, longest) == 0);

  std::string name;
  CHECK(parse(reply(encoded("client.example.lan")), &name) == RDNS_FOUND && name == "client.example.lan");

  CHECK(parse(reply(encoded("x.lan"), 12, 3), &name) == RDNS_NONE && name.empty()); // NXDOMAIN
  CHECK(parse(reply(encoded("x.lan"), 5)) == RDNS_NONE);                            // no PTR record
  CHECK(parse(reply(encoded("<b>.lan")), &name) == RDNS_NONE && name.empty());      // odd characters
  CHECK(parse(reply(Bytes{3, 'a', '.', 'b', 0})) == RDNS_NONE);
  std::string label(63, 'a');
  CHECK(parse(reply(encoded(label + "." + label)), &name) == RDNS_NONE && name.empty()); // too long
  CHECK(parse(reply(encoded(label + "." + std::string(36, 'b'))), &name) == RDNS_FOUND && name.size() == 100);

  Bytes wrongId = reply(encoded("x.lan"));
  wrongId[1] ^= 1;
  CHECK(parse(wrongId) == RDNS_IGNORE);
  CHECK(parse(q) == RDNS_IGNORE); // our own query, not a response
  Bytes otherQuestion = reply(encoded("x.lan"));
  otherQuestion[13] ^= 1;
  CHECK(parse(otherQuestion) == RDNS_IGNORE);

  // A pointer to itself must not loop, and every truncation must stay inside the packet
  Bytes loop = reply(Bytes{0, 0});
  loop[loop.size() - 2] = 0xC0;
  loop[loop.size() - 1] = (uint8_t) (loop.size() - 2);
  CHECK(parse(loop) == RDNS_NONE);
  Bytes full = reply(encoded("client.example.lan"));
  for( size_t n = 0; n < full.size(); n++ ) CHECK(parse(Bytes(full.begin(), full.begin() + n), &name) != RDNS_FOUND);

  if( failed ) return 1;
  printf("OK\n");
  return 0;
}
