#pragma once

#include "spec.h"

#ifdef __cplusplus
extern "C" {
#endif

// Request strings are owned by the caller. Release with cJSON_free().
// A batch starts at a zero-based index and stops at the end of the spec.
char *props_get(const char *did, const spec_t *spec, int start, int count);
char *props_set(const char *did, const spec_prop_t *prop, double value);

// Pass the unwrapped result array. A failed read (including NULL) invalidates
// the entire requested batch. Returns the number of confirmed values.
int props_read(const cJSON *result, const char *did, spec_t *spec, int start, int count);

// An accepted write must still be confirmed by a separate props_read().
bool props_accepted(const cJSON *result, const char *did, const spec_prop_t *prop);

#ifdef __cplusplus
}
#endif
