#pragma once
#include <stdint.h>

// Zero means "not recorded". At tick zero, use the preceding tick modulo
// uint32_t so elapsed-time subtraction stays valid, including at rollover.
inline uint32_t nonzeroTimestamp(uint32_t now) {
  return now ? now : UINT32_MAX;
}
