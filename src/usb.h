#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "usb_device.h"

typedef enum {
  USB_INIT_OK,
  USB_INIT_PORT_CLEAR_FAILED,
  USB_INIT_PORT_READ_FAILED,
  USB_INIT_PORT_RESET_FAILED,
  USB_INIT_PORT_STATE_FAILED,
  USB_INIT_EVENT_FAILED,
  USB_INIT_EVENT_TIMEOUT,
  USB_INIT_SLOT_FAILED,
  USB_INIT_CONTEXT_FAILED,
  USB_INIT_ADDRESS_FAILED
} usb_init_result_t;

typedef struct {
  usb_init_result_t result;
  uint32_t detail;
  uint8_t root_port;
  uint8_t speed;
  uint8_t slot_id;
  uint8_t address;
  uint8_t slot_state;
  uint8_t ep0_state;
} usb_init_info_t;

usb_init_result_t usb_init(usb_init_info_t *info);
bool usb_get_init_info(usb_init_info_t *info);
void usb_service(void);
bool usb_service_available(void);

typedef struct {
  uint32_t irq_sequence;
  uint32_t last_observed;
  uint32_t notifications;
  uint32_t service_passes;
} usb_msi_notification_info_t;

bool usb_msi_notification_get_info(usb_msi_notification_info_t *info);

typedef struct {
  bool enabled;
  bool faulted;
  bool disarm_failed;
  uint32_t last_rearmed;
  uint32_t rearms;
  uint32_t failures;
  uint32_t fault_stage;
  uint32_t fault_host_pending;
  uint32_t pending_deferrals;
  uint32_t unexpected_pending;
  uint32_t irq_dispatches;
  uint32_t catchup_dispatches;
  uint32_t fallback_dispatches;
  uint32_t skipped_dispatches;
  uint32_t response_samples;
  uint64_t response_total_us;
  uint64_t response_max_us;
  uint32_t fallback_progress;
  uint32_t fallback_idle;
  uint32_t rearm_iman_pending;
  uint32_t rearm_ehb_busy;
  uint32_t rearm_both_clear;
  uint32_t rearm_state_failures;
  uint32_t last_rearm_iman;
  uint64_t last_rearm_erdp;
  bool last_rearm_valid;
  bool fault_host_valid;
  uint32_t post_rearm_checks;
  uint32_t post_rearm_idle;
  uint32_t post_rearm_progress;
  uint32_t post_rearm_failures;
  uint32_t post_rearm_irq_changes;
} usb_msi_mode_info_t;

bool usb_msi_mode_set(bool enabled);
bool usb_msi_mode_get_info(usb_msi_mode_info_t *info);

typedef struct {
  uint64_t total_us;
  uint64_t max_us;
  uint32_t calls;
  uint32_t idle;
  uint32_t progress;
  uint32_t errors;
  uint32_t zero_us;
} usb_event_dispatch_stats_t;

bool usb_event_dispatch_get_stats(usb_event_dispatch_stats_t *stats);

typedef struct {
  bool enabled;
  bool pending;
  bool last_result_valid; // Sticky after a counted automatic result.
  uint32_t attempts;
  uint32_t successes;
  uint32_t failures;
  uint32_t last_result;
} usb_auto_enum_info_t;

bool usb_auto_enum_get_info(usb_auto_enum_info_t *info);

// The initial hub scan uses bit (port - 1).
// Translate connected ports into pending requests.
// This never invokes enumeration.
bool usb_auto_enum_ports_seed(uint8_t ports, uint16_t connected);

// Called only after an enumeration attempt has
// been recorded against its physical connection.
// This updates request bookkeeping, not hardware.
uint32_t usb_auto_enum_port_request_epoch(uint8_t port);
void usb_auto_enum_attempt_recorded(uint8_t port, uint32_t epoch);

void usb_auto_enum_set_enabled(bool enabled);

typedef enum {
  USB_LIFECYCLE_IDLE,
  USB_LIFECYCLE_RECONCILE_IN,
  USB_LIFECYCLE_STOP_OUT,
  USB_LIFECYCLE_STOP_IN,
  USB_LIFECYCLE_DISABLE,
  USB_LIFECYCLE_RETIRE_IN,
  USB_LIFECYCLE_CLEANUP,
  USB_LIFECYCLE_DETACH,
  USB_LIFECYCLE_RECYCLE,
  USB_LIFECYCLE_REARM,
  USB_LIFECYCLE_BLOCKED
} usb_lifecycle_action_t;

typedef struct {
  usb_lifecycle_action_t next;
  uint32_t generation;
  uint8_t slot_id;
  uint8_t waiters;
  bool quiesced;
  bool slot_disabled;
  bool cleaned;
  bool in_started;
  bool in_pending;
  bool in_completed;
} usb_lifecycle_info_t;

// Inspect the lifecycle of a specific device incarnation
bool usb_lifecycle_inspect_generation(
    uint32_t generation, usb_lifecycle_info_t *info);

typedef enum {
  USB_LIFECYCLE_RUN_DISARMED,
  USB_LIFECYCLE_RUN_ARMED,
  USB_LIFECYCLE_RUN_COMPLETE,
  USB_LIFECYCLE_RUN_FAILED
} usb_lifecycle_run_state_t;

typedef enum {
  USB_LIFECYCLE_FAULT_NONE,
  USB_LIFECYCLE_FAULT_INSPECTION,
  USB_LIFECYCLE_FAULT_GENERATION,
  USB_LIFECYCLE_FAULT_BLOCKED,
  USB_LIFECYCLE_FAULT_OPERATION,
  USB_LIFECYCLE_FAULT_XHCI_SERVICE,
  USB_LIFECYCLE_FAULT_ROOT_PORT,
  USB_LIFECYCLE_FAULT_HUB
} usb_lifecycle_fault_t;

typedef struct {
  usb_lifecycle_run_state_t state;
  usb_lifecycle_action_t last_action;
  uint32_t generation;
  uint32_t steps;
  uint32_t last_result;
  bool last_succeeded;
  usb_lifecycle_fault_t fault;
  uint8_t slot_id;
  uint8_t command_result;
  uint8_t completion_code;
  uint32_t observed_generation;
} usb_lifecycle_run_info_t;

// Arm lifecycle teardown for a specific device
// incarnation.
//
// Independent generations may own separate
// executors. Hardware operations remain serial.
bool usb_lifecycle_arm_generation(uint32_t generation);

// Read-only inspection of a lifecycle executor
// belonging to a specific device incarnation.
bool usb_lifecycle_get_run_info_generation(
    uint32_t generation, usb_lifecycle_run_info_t *info);

typedef struct {
  uint32_t processed;
  uint32_t failures;
  uint32_t last_portsc;
  uint8_t last_port;
  uint8_t last_completion_code;
  bool root_fault;
} usb_port_monitor_info_t;

bool usb_get_port_monitor_info(usb_port_monitor_info_t *result);

// Compatibility counters for the retained notification observations.
// There is no destructive reader; consumed is always zero. queued/dropped
// retain the former unread retention accounting, even on history exhaustion.
typedef struct {
  uint32_t recorded;
  uint32_t consumed;
  uint32_t dropped;
  uint32_t acknowledgements;
  uint32_t errors;
  uint8_t queued;
  uint8_t last_error_port;
  bool failed;
} usb_change_stats_t;

bool usb_change_get_stats(usb_change_stats_t *stats);

typedef struct {
  uint32_t generation;
  uint32_t last_sequence;
  uint8_t port;
  uint16_t last_status;
  uint16_t last_change;
  uint16_t current_status;
  uint16_t current_change;
  bool notification_seen;
  bool connected;
  bool powered;
} usb_lifecycle_port_info_t;

// Inspect the physical hub port associated with
// a specific managed device incarnation.
bool usb_lifecycle_port_inspect_generation(
    uint32_t generation, usb_lifecycle_port_info_t *info);

// Read-only preflight for independent port enumeration.
// Checks local eligibility, managed-record capacity,
// xHCI resources and current lifecycle restrictions.
// The caller must still perform final record selection.
bool usb_enum_port_dispatch_ready(uint8_t port);

// Port-local enumeration prerequisites.
//
// Eligibility describes the physical connection.
// Enumeration additionally requires managed-record,
// resource and lifecycle admission.
typedef enum {
  USB_ENUM_PORT_ELIGIBLE,
  USB_ENUM_PORT_SERVICE_FAILED,
  USB_ENUM_PORT_HUB_FAILED,
  USB_ENUM_PORT_HUB_NOT_READY,
  USB_ENUM_PORT_INVALID,
  USB_ENUM_PORT_STATUS_FAILED,
  USB_ENUM_PORT_CHANGE_PENDING,
  USB_ENUM_PORT_DISCONNECTED,
  USB_ENUM_PORT_NOT_POWERED,
  USB_ENUM_PORT_OVERCURRENT,
  USB_ENUM_PORT_RESETTING,
  USB_ENUM_PORT_AMBIGUOUS,
  USB_ENUM_PORT_ALREADY_ATTEMPTED,
  USB_ENUM_PORT_DEVICE_OWNED,
  USB_ENUM_PORT_UNSAFE_HISTORY,
  USB_ENUM_PORT_XHCI_OWNED,
  USB_ENUM_PORT_XHCI_UNCERTAIN
} usb_enum_port_result_t;

typedef struct {
  usb_enum_port_result_t result;
  uint8_t port;
  uint16_t status;
  uint16_t change;
  uint32_t generation;
  uint8_t slot_id;
} usb_enum_port_info_t;

// Inspect one downstream port without changing
// enumeration, lifecycle or ownership state.
bool usb_enum_port_inspect(uint8_t port, usb_enum_port_info_t *info);

// Read-only snapshot of independent per-port
// automatic enumeration scheduling.
//
// This is diagnostic information, not permission
// to enumerate. Final admission is checked again
// immediately before hardware operations.
typedef struct {
  uint16_t pending_ports;
  uint16_t eligible_ports;
  uint16_t record_ready_ports;
  uint8_t next_port;
  uint8_t selected_port;
  unsigned int free_contexts;
  unsigned int waiter_headroom;
  bool resources_ready;
  bool would_admit;
} usb_auto_enum_select_info_t;
bool usb_auto_enum_select_inspect(usb_auto_enum_select_info_t *info);

bool usb_lifecycle_fault_selftest(void);
bool usb_lifecycle_disable_fault_selftest(void);

// Non-consuming retained history. Sequence exhaustion invalidates history
// without stopping operational notifications or compatibility accounting.
#define USB_CHANGE_HISTORY_CAPACITY 16U
typedef struct {
  uint64_t oldest, latest, displaced;
  unsigned int retained;
  bool exhausted;
} usb_history_info_t;
typedef struct {
  uint64_t sequence, observed_us;
  uint32_t epoch;
  uint8_t port;
  uint16_t status, change;
} usb_history_record_t;
typedef enum { USB_HISTORY_PRESENT, USB_HISTORY_FUTURE, USB_HISTORY_LOST }
    usb_history_result_t;
void usb_history_get_info(usb_history_info_t *info);
usb_history_result_t usb_history_inspect(uint64_t sequence,
    usb_history_record_t *record);
// Retained normal-owner observations; these perform no live hub transfer.
typedef struct {
  bool valid, pending;
  uint32_t epoch, observed_epoch;
  uint64_t observed_us;
  usb_enum_port_info_t admission;
} usb_cached_port_info_t;
bool usb_cached_port_get(uint8_t port, usb_cached_port_info_t *info);
bool usb_cached_hub_port_get(uint8_t port, usb_history_record_t *info);
bool usb_cached_selection_get(usb_auto_enum_select_info_t *info,
    uint64_t *observed_us);
void usb_auto_observation(uint16_t *pending, uint8_t *next_port);

// Retained connection epoch, independent of a pending enumeration request.
uint32_t usb_connection_epoch(uint8_t port);
