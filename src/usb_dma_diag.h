#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "page.h"

// Generation-checked foreground diagnostic admission and retirement.
bool usb_dma_diag_start(uint32_t generation, paddr_t physical,
    bool input, const uint8_t *data, uint32_t length);
bool usb_dma_diag_retire(uint32_t generation);
