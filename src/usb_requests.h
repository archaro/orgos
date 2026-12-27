#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "usb_enumerate.h"
#include "usb_hub.h"
#include "usb_topology.h"

typedef enum { USB_REQUEST_OPERATION_NONE=0,
  USB_REQUEST_ENUMERATION=1,
  USB_REQUEST_RECOVERY=2,
  USB_REQUEST_HUB=3,
  USB_REQUEST_LIFECYCLE=4,
} usb_request_operation_t;
typedef enum { USB_REQUEST_STATE_NONE=0,
  USB_REQUEST_QUEUED=1,
  USB_REQUEST_RUNNING=2,
  USB_REQUEST_COMPLETE=3,
  USB_REQUEST_FAILED=4,
  USB_REQUEST_STALE=5,
  USB_REQUEST_CANCELLED=6,
} usb_request_state_t;
typedef enum {
  USB_REQUEST_NONE=0,
  USB_REQUEST_SUCCESS=1,
  USB_REQUEST_RECORDED=2,
  USB_REQUEST_NOT_READY=3,
  USB_REQUEST_INELIGIBLE=4,
  USB_REQUEST_GATE_FAILED=5,
  USB_REQUEST_GATE_CLOSED_UNARMED=6,
  USB_REQUEST_LIFECYCLE_ARMED=7,
  USB_REQUEST_REFRESH_FAILED=8,
  USB_REQUEST_TARGET_CHANGED=9,
  USB_REQUEST_AUTHORITY_LOST=10,
  USB_REQUEST_UNAVAILABLE=11,
  USB_REQUEST_ENUMERATION_FAILED=12,
} usb_request_outcome_t;
typedef enum {
  USB_REQUEST_ACCEPTED=0,
  USB_REQUEST_BUSY=1,
  USB_REQUEST_TARGET_STALE=2,
  USB_REQUEST_REJECTED=3,
  USB_REQUEST_EXHAUSTED=4,
} usb_request_admission_t;
typedef enum {
  USB_REQUEST_ACK_NEW=0,
  USB_REQUEST_ACK_AGAIN=1,
  USB_REQUEST_ACK_BUSY=2,
} usb_request_ack_t;
#define USB_REQUEST_GATE_CLOSED 1U
#define USB_REQUEST_ARMED 2U
#define USB_REQUEST_ATTEMPT_RECORDED 4U
#define USB_REQUEST_OBSERVATION_VALID 8U
#define USB_REQUEST_SLOT_ATTEMPTED 16U
#define USB_REQUEST_SLOT_CONFIRMED 32U
#define USB_REQUEST_PREPARE_ATTEMPTED 64U
#define USB_REQUEST_ADDRESS_ATTEMPTED 128U
#define USB_REQUEST_BULK_ATTEMPTED 256U
#define USB_REQUEST_EP0_FAILED 512U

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
  usb_request_operation_t operation;
  usb_request_state_t state;
  usb_request_outcome_t outcome;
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
  union {
    usb_enum_result_t enumeration;
    usb_recovery_result_t recovery;
    usb_hub_result_t hub;
    bool lifecycle_valid;
  } result; // Selected by operation.
  usb_enum_stage_t stage;
  xhci_control_result_t transfer_result;
  uint8_t completion_code;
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
typedef struct { usb_request_admission_t admission; uint32_t reason; uint64_t id; } usb_request_adoption_t;

bool usb_requests_target(uint32_t port, usb_request_target_t *target);
usb_request_adoption_t usb_requests_submit(unsigned int sender,
    usb_request_operation_t operation, const usb_request_target_t *target);
uint32_t usb_requests_inspect(unsigned int sender, uint32_t port, uint64_t id,
    bool discover, usb_request_info_t *info);
uint32_t usb_requests_timing(unsigned int sender, uint32_t port, uint64_t id,
    usb_request_timing_t *info);
uint32_t usb_requests_acknowledge(unsigned int sender, uint32_t port,
    uint64_t id, usb_request_ack_t *outcome);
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
