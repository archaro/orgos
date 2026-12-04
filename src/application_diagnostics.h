#pragma once

// Trusted kernel build input; never inferred from application symbols.
#ifndef APPLICATION_ACCEPTANCE_DIAGNOSTICS
#error "Select the application diagnostic contract explicitly"
#endif
#if APPLICATION_ACCEPTANCE_DIAGNOSTICS != 0 && \
    APPLICATION_ACCEPTANCE_DIAGNOSTICS != 1
#error "Invalid application diagnostic contract"
#endif
