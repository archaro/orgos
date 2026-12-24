#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "usb_abi.h"
#include "usb_topology.h"

#define USB_REQUEST_CAPACITY USB_HUB_PORTS
// Pure cached identity; index 4 means no associated managed record.
typedef struct {
  uint32_t port, epoch, index, generation;
  uint64_t incarnation;
  bool available;
} usb_request_target_t;
typedef struct {
  uint64_t id;
  uint64_t port;
  uint64_t operation;
  uint64_t state;
  uint64_t outcome;
  uint64_t requester_context;
  uint64_t requester_instance;
  uint64_t expected_epoch;
  uint64_t expected_index;
  uint64_t expected_incarnation;
  uint64_t expected_generation;
  uint64_t queued_us;
  uint64_t started_us;
  uint64_t finished_us;
  uint64_t replacements;
  uint64_t unacknowledged_displacements;
  uint64_t acknowledged;
  uint64_t owner_entered;
  uint64_t subsystem_result;
  uint64_t detail;
  uint64_t progress;
  uint64_t observed_index;
  uint64_t observed_incarnation;
  uint64_t observed_generation;
  uint64_t observation_us;
  uint64_t status;
  uint64_t change;
  uint64_t notification_sequence;
  uint64_t notification_status;
  uint64_t notification_change;
  uint64_t connection_owner;
} usb_request_info_t;
typedef struct {
  uint64_t id, submission_us, admission_delay_us, owner_us;
  uint64_t completion_to_inspection_us, inspected, maximum_midi_gap_us;
  uint64_t midi_passes, maximum_midi_gap_valid;
} usb_request_timing_t;
typedef struct { uint32_t admission, reason; uint64_t id; } usb_request_adoption_t;

bool usb_requests_target(uint32_t port, usb_request_target_t *target);
usb_request_adoption_t usb_requests_submit(unsigned int sender,
    uint32_t operation, const usb_request_target_t *target);
uint32_t usb_requests_inspect(unsigned int sender, uint32_t port, uint64_t id,
    bool discover, usb_request_info_t *info);
uint32_t usb_requests_timing(unsigned int sender, uint32_t port, uint64_t id,
    usb_request_timing_t *info);
uint32_t usb_requests_acknowledge(unsigned int sender, uint32_t port,
    uint64_t id, uint32_t *outcome);
void usb_requests_submission_time(uint32_t port, uint64_t id, uint64_t us);
// Return true when one queued request consumed this explicit-operation turn.
bool usb_requests_step(void);
bool usb_requests_dispatch_turn(void);
bool usb_requests_pending(void);
// No hardware work: quiescent revalidation/cancellation and failed service.
void usb_requests_maintenance(bool service_available);
void usb_requests_revoke(unsigned int id, uint64_t instance);
// Called immediately before ordinary MIDI output servicing, even with no work.
void usb_requests_midi_boundary(void);
