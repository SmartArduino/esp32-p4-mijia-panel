#pragma once
#include "spec.h"

// Transport returns an owned result array. Only the caller owns the request.
typedef cJSON *(*mi_transport_t)(const char *uri, const char *payload);
typedef void (*mi_delay_t)(unsigned milliseconds);
const char *write_and_read(const char *did, spec_t *spec, int index, double value,
                           mi_transport_t send, mi_delay_t delay);
