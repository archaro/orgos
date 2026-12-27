#include "ipc_internal.h"
#include "ipc_abi.h"
#include "el0_context.h"
#include "midi_abi.h"
#include "ipc_midi_codec.h"
#include "application_authority.h"
#include "midi_ports.h"
#include "midi_ports_internal.h"
#include "midi_ports_usb.h"
#include "usb_enumerate.h"
#include "midi_output.h"
#include "observation_wire.h"
#include "timer.h"
#include "syscall_abi.h"

_Static_assert(IPC_MIDI_RESOURCE_SIZE <= IPC_MAX_REPLY, "MIDI reply bound");
_Static_assert(MIDI_PORT_CAPACITY == 32 && MIDI_PORT_MAX_CABLES == 16,
    "MIDI public definition domains");

static uint32_t state(midi_port_state_t value) {
  switch (value) {
    case MIDI_PORT_UNBOUND: return IPC_MIDI_BINDING_UNBOUND;
    case MIDI_PORT_BOUND: return IPC_MIDI_BINDING_BOUND;
    case MIDI_PORT_AMBIGUOUS: return IPC_MIDI_BINDING_AMBIGUOUS;
  }
  return IPC_MIDI_BINDING_UNBOUND;
}
static void publish(unsigned char *reply, size_t size, uint32_t result,
    const uint64_t *values) {
  memset(reply, 0, size);
  obs_put64(reply, result | (uint64_t)(result == IPC_MIDI_OK) << 32);
  if (result == IPC_MIDI_OK)
    for (size_t i = 0; i < (size-8)/8; i++)
      obs_put64(reply+8+i*8, values[i]);
}
static uint32_t definition(uint32_t id, uint32_t serial,
    midi_port_info_t *info) {
  midi_status_t native = midi_port_get_info(id, info);
  if (native != MIDI_STATUS_OK)
    return serial && native == MIDI_STATUS_NOT_DEFINED ? IPC_MIDI_STALE :
        midi_resource_status_code(native);
  return serial && info->definition_serial != serial ? IPC_MIDI_STALE : IPC_MIDI_OK;
}
ipc_result_t ipc_midi_ports(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity) {
  size_t expected = 8, size;
  bool admin = false;
  switch (operation) {
    case IPC_MIDI_DEFINITION_NEXT: case IPC_MIDI_DEFINITION_GET:
      size=IPC_MIDI_DEFINITION_SIZE; break;
    case IPC_MIDI_DEFINE_KEY:
      expected=32; size=IPC_MIDI_DEFINITION_SIZE; admin=true; break;
    case IPC_MIDI_BIND_GENERATION:
      expected=24; size=IPC_MIDI_DEFINITION_SIZE; admin=true; break;
    case IPC_MIDI_REMOVE_DEFINITION:
      size=IPC_MIDI_MUTATION_SIZE; admin=true; break;
    case IPC_MIDI_OPEN:
      expected=16; size=IPC_MIDI_MUTATION_SIZE; break;
    case IPC_MIDI_RESOURCE_NEXT: case IPC_MIDI_RESOURCE_GET:
      size=IPC_MIDI_RESOURCE_SIZE; break;
    case IPC_MIDI_CLOSE:
      size=IPC_MIDI_MUTATION_SIZE; break;
    case IPC_MIDI_CHANGE_DEQUEUE:
      size=IPC_MIDI_CHANGE_SIZE; admin=true; break;
    default: return (ipc_result_t){el0_context_application_claim(sender,NULL) ?
        SYSCALL_ENOSYS : SYSCALL_EACCES,0};
  }
  if (admin ? !application_authority_authorized(APPLICATION_GRANT_MIDI_PROVISION,sender) :
      !el0_context_application_claim(sender,NULL))
    return (ipc_result_t){SYSCALL_EACCES, 0};
  if (length != expected || !request) return (ipc_result_t){SYSCALL_EINVAL, 0};
  if (capacity < size) return (ipc_result_t){SYSCALL_ENOBUFS, 0};
  uint64_t began = timer_now_us(), values[28] = {0};
  uint32_t result = IPC_MIDI_OK;
  bool denied = false;
  if (operation == IPC_MIDI_RESOURCE_NEXT || operation == IPC_MIDI_RESOURCE_GET ||
      operation == IPC_MIDI_CLOSE) {
    uint64_t id = obs_get64(request);
    if (!id && operation != IPC_MIDI_RESOURCE_NEXT)
      return (ipc_result_t){SYSCALL_EINVAL, 0};
    if (operation == IPC_MIDI_CLOSE) {
      midi_resource_result_t r;
      result=ipc_midi_resource_code(midi_resources_close(sender, id, &r, &denied));
      values[0]=r.id; values[1]=r.port; values[2]=r.duration_us;
    } else {
      midi_resource_info_t i;
      result=ipc_midi_resource_code(midi_resources_inspect(sender, id,
          operation == IPC_MIDI_RESOURCE_NEXT, &i, &denied));
      values[0]=i.id;
      values[1]=i.port;
      values[2]=i.serial;
      values[3]=i.generation;
      values[4]=ipc_midi_direction_code(i.direction);
      values[5]=i.cable;
      values[6]=i.root;
      values[7]=i.hub;
      values[8]=i.vendor;
      values[9]=i.product;
      values[10]=ipc_midi_resource_state_code(i.state);
      values[11]=ipc_midi_resource_code(i.native_status);
      values[12]=i.current_serial;
      values[13]=i.current_generation;
      values[14]=ipc_midi_binding_code(i.current_binding);
      values[15]=i.retired_depth;
      values[16]=i.queue_valid;
      values[17]=i.queue_depth;
      values[18]=i.queue_capacity;
      values[19]=i.queue_peak;
      values[20]=i.data_lost;
      values[21]=i.overflow;
      values[22]=i.dropped;
      values[23]=i.open_us;
      values[24]=i.inspect_us;
      values[25]=i.retirement_accounting_valid;
      values[26]=i.definition_retired_dropped;
      values[27]=i.definition_retirement_missed;
    }
  } else {
    uint32_t id=obs_get32(request), serial=obs_get32(request+4);
    if (operation == IPC_MIDI_DEFINITION_NEXT) {
      if (id > MIDI_PORT_CAPACITY || serial)
        return (ipc_result_t){SYSCALL_EINVAL, 0};
      midi_port_info_t info;
      unsigned int cursor=id;
      result=midi_resource_status_code(midi_port_next(&cursor, &info));
      if (result == IPC_MIDI_OK) { id=info.id; serial=info.definition_serial; }
    } else if (!id || id > MIDI_PORT_CAPACITY ||
        ((operation == IPC_MIDI_OPEN || operation == IPC_MIDI_REMOVE_DEFINITION ||
          operation == IPC_MIDI_CHANGE_DEQUEUE) && !serial))
      return (ipc_result_t){SYSCALL_EINVAL, 0};
    if (operation == IPC_MIDI_OPEN) {
      if (obs_get32(request+12)) return (ipc_result_t){SYSCALL_EINVAL, 0};
      midi_resource_result_t r;
      result=ipc_midi_resource_code(midi_resources_open(sender, id, serial, obs_get32(request+8), &r));
      values[0]=r.id; values[1]=r.port; values[2]=r.duration_us;
    } else if (operation == IPC_MIDI_DEFINE_KEY || operation == IPC_MIDI_BIND_GENERATION) {
      // Creation is compare-with-absence; redefinition requires explicit clear.
      uint32_t direction=obs_get32(request+(operation == IPC_MIDI_DEFINE_KEY ? 28 : 16));
      if (direction > IPC_MIDI_DIRECTION_OUT)
        return (ipc_result_t){SYSCALL_EINVAL, 0};
      midi_port_direction_t native_direction = direction == IPC_MIDI_DIRECTION_IN ?
          MIDI_PORT_IN : MIDI_PORT_OUT;
      midi_port_key_t key = {0};
      uint32_t generation=obs_get32(request+8), cable=obs_get32(request+12);
      if (operation == IPC_MIDI_DEFINE_KEY) {
        uint32_t root=obs_get32(request+8), hub=obs_get32(request+12);
        uint32_t vendor=obs_get32(request+16), product=obs_get32(request+20);
        cable=obs_get32(request+24);
        if (!root || root > 255 || !hub || hub > 255 ||
            vendor > 65535 || product > 65535 || cable >= MIDI_PORT_MAX_CABLES)
          return (ipc_result_t){SYSCALL_EINVAL, 0};
        key=(midi_port_key_t){.root_port=root, .hub_port=hub, .vendor_id=vendor,
          .product_id=product, .cable=cable, .direction=native_direction};
      } else if (!generation || cable >= MIDI_PORT_MAX_CABLES ||
          obs_get32(request+20)) return (ipc_result_t){SYSCALL_EINVAL, 0};
      midi_port_info_t current;
      uint32_t existing=definition(id, 0, &current);
      if (existing == IPC_MIDI_OK)
        result=serial && serial != current.definition_serial ? IPC_MIDI_STALE : IPC_MIDI_BUSY;
      else if (existing != IPC_MIDI_NOT_DEFINED) result=existing;
      else if (serial) result=IPC_MIDI_STALE;
      else {
        usb_device_t observed;
        if (operation == IPC_MIDI_BIND_GENERATION &&
            !usb_get_device_by_generation(generation,&observed)) result=IPC_MIDI_STALE;
        else if (operation == IPC_MIDI_BIND_GENERATION &&
            observed.state != USB_DEVICE_ACTIVE) result=IPC_MIDI_DISCONNECTED;
        else {
          bool made = operation == IPC_MIDI_DEFINE_KEY ? midi_ports_define(id, &key) :
              midi_ports_usb_define(id, native_direction, generation, cable);
          result=made ? IPC_MIDI_OK : IPC_MIDI_FAILED;
        }
      }
    } else if (operation == IPC_MIDI_REMOVE_DEFINITION || operation == IPC_MIDI_CHANGE_DEQUEUE) {
      midi_port_info_t current;
      result=definition(id, serial, &current);
      if (result == IPC_MIDI_OK && operation == IPC_MIDI_REMOVE_DEFINITION) {
        midi_port_lifecycle_info_t life;
        midi_status_t native=midi_port_lifecycle_get_info(id, &life);
        if (native != MIDI_STATUS_OK) result=midi_resource_status_code(native);
        else if (life.opened_generation || midi_port_definition_retained(id, serial))
          result=IPC_MIDI_BUSY;
        else result=midi_resource_status_code(midi_port_undefine(id));
        values[0]=id; values[1]=serial; values[2]=timer_now_us()-began;
      } else if (result == IPC_MIDI_OK) {
        midi_port_change_t c;
        result=midi_resource_status_code(midi_port_next_change(id, &c));
        values[0]=c.port; values[1]=state(c.previous); values[2]=state(c.current);
        values[3]=c.previous_generation; values[4]=c.current_generation;
      }
    }
    if (size == IPC_MIDI_DEFINITION_SIZE && result == IPC_MIDI_OK) {
      midi_port_info_t info;
      result=definition(id, serial, &info);
      if (result == IPC_MIDI_OK) {
        midi_port_lifecycle_info_t life;
        midi_status_t native=midi_port_lifecycle_get_info(id, &life);
        if (native != MIDI_STATUS_OK) result=midi_resource_status_code(native);
        else {
          values[0]=info.id; values[1]=info.definition_serial;
          values[2]=info.key.direction == MIDI_PORT_IN ? IPC_MIDI_DIRECTION_IN : IPC_MIDI_DIRECTION_OUT;
          values[3]=info.key.root_port; values[4]=info.key.hub_port;
          values[5]=info.key.vendor_id; values[6]=info.key.product_id;
          values[7]=info.key.cable; values[8]=state(info.state);
          values[9]=info.generation; values[10]=info.state == MIDI_PORT_BOUND;
          values[11]=life.pending_changes; values[12]=life.changes_dropped;
          values[13]=8; values[14]=timer_now_us()-began;
        }
      }
    }
  }
  if (denied) return (ipc_result_t){SYSCALL_EACCES, 0};
  publish(reply, size, result, values);
  return (ipc_result_t){SYSCALL_OK, size};
}
