// Host test of HeavyStepGate (#127).
//   g++ -std=c++17 -Wall -Wextra -Ifirmware/sm-esp32c3 tests/heavy_step_gate_host_test.cpp -o /tmp/heavy_gate_test && /tmp/heavy_gate_test
#include <stdio.h>
#include "HeavyStepGate.h"

static int failed = 0;
#define CHECK(cond) do { if( !(cond) ) { printf("FAIL line %d: %s\n", __LINE__, #cond); failed++; } } while( 0 )

static void run(uint32_t t0)
{
  HeavyStepGate g;
  CHECK(!g.allow(t0));                                    // No IP address yet
  g.reset(t0);
  CHECK(!g.allow(t0));
  CHECK(!g.allow(t0 + HEAVY_STEP_DELAY_MS - 1));
  CHECK(g.allow(t0 + HEAVY_STEP_DELAY_MS));

  uint32_t t = t0 + HEAVY_STEP_DELAY_MS;
  g.start(t);
  CHECK(!g.allow(t + 10 * 1000UL));                       // Busy: nothing else starts
  g.done(t + 3000);
  CHECK(!g.allow(t + 3000));
  CHECK(!g.allow(t + 3000 + HEAVY_STEP_GAP_MS - 1));
  CHECK(g.allow(t + 3000 + HEAVY_STEP_GAP_MS));

  CHECK(!g.stuck(t + 29999, 30000) && g.stuck(t + 30000, 30000));

  // A reconnect resets the delay after the IP address and forgets the last step
  uint32_t r = t + 60000UL;
  g.reset(r);
  CHECK(!g.allow(r + HEAVY_STEP_DELAY_MS - 1));
  CHECK(g.allow(r + HEAVY_STEP_DELAY_MS));
}

int main()
{
  run(5000);
  run(0xFFFFFFFFUL - 2500);  // millis() wraps during the test
  if( failed ) printf("%d checks failed\n", failed);
  else printf("heavy_step_gate_host_test OK\n");
  return failed ? 1 : 0;
}
