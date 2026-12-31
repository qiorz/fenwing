// Host-only regression for the OHOS hardware VSync budget estimator.
#include <cassert>
#include "OHOSFramePeriod.h"

int main() {
  using mozilla::gfx::OHOSFramePeriod;
  constexpr long long fast = 8333333, slow = 16666667, mid = 11111111;
  OHOSFramePeriod p;
  long long ts = 1000000000;
  auto tick = [&](long long delta, long long report = 0) {
    return p.Sample(ts += delta, report);
  };
  assert(p.NeedsQuery());
  assert(tick(fast, -1) == fast);
  for (int i = 1; i < 8; ++i) assert(tick(slow) == fast);
  assert(tick(slow) == slow);
  assert(tick(2 * slow) == slow);
  assert(tick(900000000) == slow && p.NeedsQuery());
  assert(tick(fast, fast) == fast);
  for (int i = 1; i < 24; ++i) assert(tick(slow) == fast);
  assert(tick(slow) == slow);
  assert(tick(slow) == slow);
  assert(tick(2 * slow) == slow);  // Stale report must not win on one miss.
  for (int i = 0; i < 150; ++i) assert(tick(slow, fast) == slow);
  for (int i = 1; i < 24; ++i) assert(tick(fast) == slow);
  assert(tick(fast) == fast);
  assert(tick(250000000) == fast && p.NeedsQuery());
  assert(tick(mid, mid) == mid);
  assert(tick(2 * mid) == mid);
  for (int i = 0; i < 80; ++i) assert(tick(mid + (i % 2 ? 10000 : -10000), mid) == mid);
}
