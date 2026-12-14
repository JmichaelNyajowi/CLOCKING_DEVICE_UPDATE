#include "Timing.h"
#include <assert.h>
#include <stdio.h>
#include <initializer_list>

int main() {
  constexpr uint32_t missing = 600000U;
  constexpr uint32_t forgotten = 7U * 24U * 3600000U;
  // Reproduce the original immediate-expiry failure on an even tick.
  const uint32_t tick = 1000U;
  assert(uint32_t(tick - (tick | 1U)) >= forgotten);
  // Newly recorded timestamps must stay present and fresh on the same tick.
  for (uint32_t now : {0U, 1U, 2U, 1000U, 1001U, UINT32_MAX - 1U, UINT32_MAX}) {
    const uint32_t stamp = nonzeroTimestamp(now);
    assert(stamp != 0U);
    assert(uint32_t(now - stamp) <= 1U);
    assert(uint32_t(now - stamp) < missing);
    assert(uint32_t(now - stamp) < forgotten);
  }
  // A real timeout still expires exactly at its threshold, across rollover too.
  for (uint32_t start : {1U, 1000U, UINT32_MAX - 100U}) {
    const uint32_t stamp = nonzeroTimestamp(start);
    for (uint32_t threshold : {missing, forgotten}) {
      assert(uint32_t(uint32_t(start + threshold - 1U) - stamp) < threshold);
      assert(uint32_t(uint32_t(start + threshold) - stamp) >= threshold);
    }
  }
  puts("PASS: immediate expiry, nonzero sentinel, timeout boundaries and rollover");
}
