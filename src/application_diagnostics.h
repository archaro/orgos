#pragma once

// Trusted kernel build input; never inferred from application symbols.
#ifndef APPLICATION_ACCEPTANCE_DIAGNOSTICS
#error "Select the application diagnostic contract explicitly"
#endif
#if APPLICATION_ACCEPTANCE_DIAGNOSTICS != 0 && \
    APPLICATION_ACCEPTANCE_DIAGNOSTICS != 1
#error "Invalid application diagnostic contract"
#endif

// Undefined means unavailable in native fixtures without a selected build.
#if defined(APPLICATION_STARTUP_DIAGNOSTICS) && \
    APPLICATION_STARTUP_DIAGNOSTICS != 0 && \
    APPLICATION_STARTUP_DIAGNOSTICS != 1
#error "Invalid startup diagnostic contract"
#endif
#if APPLICATION_ACCEPTANCE_DIAGNOSTICS && APPLICATION_STARTUP_DIAGNOSTICS
#error "Only one application diagnostic contract may be selected"
#endif
