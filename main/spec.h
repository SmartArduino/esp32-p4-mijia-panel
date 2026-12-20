#pragma once

#include <stdbool.h>
#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SPEC_MAX_PROPS 24
#define SPEC_MAX_OPTIONS 16

typedef enum { SPEC_BOOL, SPEC_NUMBER, SPEC_ENUM } spec_kind_t;

typedef struct {
    char name[32];
    double value;
} spec_option_t;

typedef struct {
    int siid, piid;
    char name[64], unit[16];
    spec_kind_t kind;
    bool writable, known, primary;
    double value, min, max, step;
    int option_count;
    spec_option_t options[SPEC_MAX_OPTIONS];
} spec_prop_t;

// Allocate in static storage or on the heap, not on a FreeRTOS task stack.
typedef struct {
    int count;
    spec_prop_t props[SPEC_MAX_PROPS];
} spec_t;

// Parse a MIoT instance document. The result owns all strings. Only a unique
// main power switch is marked primary. A real property read sets known/value.
// Returns false if there are no supported, readable properties.
bool spec_parse(const cJSON *json, spec_t *out);

// Validate the requested value against the device's access and constraints.
bool spec_can_write(const spec_prop_t *prop, double value);

#ifdef __cplusplus
}
#endif
