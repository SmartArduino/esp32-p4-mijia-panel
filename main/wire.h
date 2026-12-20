#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "cJSON.h"

// The caller generates 8 random bytes and a big-endian UTC minute counter.
// All returned strings and JSON trees belong to the caller.
char *mi_form(const char *uri, const char *json, const char *security,
              const uint8_t nonce[12], uint8_t response_key[32]);
cJSON *mi_decode(char *body, const uint8_t key[32]);
cJSON *mi_json(const char *text);
bool mi_account_url(const char *url);
bool mi_spec_urn(const char *urn);
