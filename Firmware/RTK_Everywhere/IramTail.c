/*------------------------------------------------------------------------------
IramTail.c

  Keep the unused end of the IRAM region out of the heap.

  At boot, heap_caps_init() turns the IRAM left after the code
  (_iram_end - 0x400A0000) into a heap. When only a few hundred bytes are
  left, the region is too small for the heap's control structure and
  tlsf_add_pool() faults before the console is up, so the unit reboots
  forever. Whether a build hits this depends only on how much code lands in
  IRAM, so any change can trigger it. Reserving the tail costs at most the
  size of the tail, in memory that only allows 32-bit accesses.
------------------------------------------------------------------------------*/

#include "heap_memory_layout.h"

extern int _iram_end;

// The IDF reserves _iram_start to _iram_end (rounded up to a word). Start one word later so the regions can't
// overlap, and end one word past the IRAM-only region so the range is valid even when the code fills it.
SOC_RESERVE_MEMORY_REGION((intptr_t)&_iram_end + 4, 0x400A0004, rtk_iram_tail);
