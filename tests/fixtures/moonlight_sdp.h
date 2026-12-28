// Test-only adapter to the pinned Moonlight SDP generator.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The caller owns the generated buffer and releases it with free().
char *generate_moonlight_sdp(uint32_t supported, uint32_t requested, uint32_t preference, int *length);

#ifdef __cplusplus
}
#endif
