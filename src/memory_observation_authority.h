#pragma once

#include "process_ref.h"
#include <stdbool.h>
#include <stdint.h>

// Independent trusted grant for restricted memory/system/USB/MIDI views.
bool memory_observation_authority_grant(process_ref_t reference);
void memory_observation_authority_revoke(unsigned int id, uint64_t instance);
bool memory_observation_authority_authorized(unsigned int id);
void memory_observation_authority_step(void);
