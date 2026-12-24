#pragma once

// Deliberate compiler feature selection; absent configuration is production.
#ifndef ORGOS_DEVELOPMENT
#define ORGOS_DEVELOPMENT 0
#endif
#if ORGOS_DEVELOPMENT != 0 && ORGOS_DEVELOPMENT != 1
#error Invalid development feature selection
#endif
