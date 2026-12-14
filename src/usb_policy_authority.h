#pragma once

#include <stdbool.h>
#include <stdint.h>

// Kernel-private, core-0 foreground permission for SET_AUTO_ENABLED only.
// Grant reads trusted instance identity; requires quiescent READY/YIELDED
// APPLICATION admission. An existing live association cannot be replaced.
bool usb_policy_authority_grant(unsigned int id);
// Matching cleanup only; stale cleanup cannot revoke a replacement instance.
void usb_policy_authority_revoke(unsigned int id, uint64_t instance);
// Observational: live instance plus APPLICATION eligibility and owned claim.
// Neither denial nor success reconciles authority or changes USB policy.
bool usb_policy_authority_authorized(unsigned int id);
// Bounded stale-record cleanup at quiescent foreground boundaries only.
// Never resets a context, touches terminal input or restores USB policy.
void usb_policy_authority_step(void);
