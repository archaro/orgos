#pragma once
#include <stdbool.h>
#include <stdint.h>

// One independent trusted grant for endpoint 5's address-bearing operations.
bool memory_observation_authority_grant(unsigned int id);
void memory_observation_authority_revoke(unsigned int id, uint64_t instance);
bool memory_observation_authority_authorized(unsigned int id);
void memory_observation_authority_step(void);
