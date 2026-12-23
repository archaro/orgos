#pragma once

// Deliberate compiler feature selection; absent configuration is production.
#ifndef ORGOS_DEVELOPMENT
#define ORGOS_DEVELOPMENT 0
#endif
#if ORGOS_DEVELOPMENT != 0 && ORGOS_DEVELOPMENT != 1
#error Invalid development feature selection
#endif

#ifndef ORGOS_RECOVERY
#define ORGOS_RECOVERY 0
#endif
#if ORGOS_RECOVERY != 0 && ORGOS_RECOVERY != 1
#error Invalid recovery selection
#endif
