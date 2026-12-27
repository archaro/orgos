// Actual device construction and commands, with modeled DMA/cache/MMIO edges.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/xhci_device.c"

static _Alignas(PAGE_SIZE) unsigned char pool[24][PAGE_SIZE];
static bool allocated[24];
static uint64_t dcbaa_entries[16];
static dma_buffer_t dcbaa={.virtual=dcbaa_entries};
static xhci_controller_status_t health={.running=true,.verified=true};
static unsigned int allocations,alloc_fail,handoffs,handoff_fail,commands,frees;
static uint8_t next_slot;
static bool timeout_command,clean_fail,invalidate_fail,large_context;
const xhci_controller_status_t *xhci_controller_status(void) {return &health;}
const dma_buffer_t *xhci_controller_dcbaa(void) {return &dcbaa;}
bool xhci_probe(xhci_info_t *i) {
  *i=(xhci_info_t){.max_slots=8};return true;
}
bool xhci_port_read(uint8_t p,xhci_port_t *i) {
  assert(p==1);*i=(xhci_port_t){.connected=true,.enabled=true,.powered=true,.speed=3};
  return true;
}
uint32_t xhci_read(uint32_t offset) {
  assert(offset==XHCI_HCCPARAMS1);return large_context ? XHCI_CONTEXT_SIZE_FLAG : 0;
}
bool dma_alloc(uint64_t size,uint64_t alignment,dma_buffer_t *b) {
  assert(size<=PAGE_SIZE && alignment==64 && !b->pages);
  if (++allocations==alloc_fail) return false;
  for (unsigned int n=0;n<24;n++) if (!allocated[n]) {
    allocated[n]=true;memset(pool[n],0,PAGE_SIZE);
    *b=(dma_buffer_t){.virtual=pool[n],.physical=0x100000+n*PAGE_SIZE,
      .bus=0x100100000ULL+n*PAGE_SIZE,.pages=1,.size=size,.owner=DMA_OWNER_CPU};
    return true;
  }
  assert(!"model pool exhausted");return false;
}
bool dma_free(dma_buffer_t *b) {
  assert(b->pages==1 && b->owner==DMA_OWNER_CPU);
  unsigned int n=((uintptr_t)b->virtual-(uintptr_t)pool)/PAGE_SIZE;
  assert(n<24 && allocated[n]);allocated[n]=false;frees++;*b=(dma_buffer_t){0};
  return true;
}
bool dma_begin_device(dma_buffer_t *b,dma_direction_t direction) {
  assert(b->pages && b->owner==DMA_OWNER_CPU);
  if (++handoffs==handoff_fail) return false;
  b->owner=DMA_OWNER_DEVICE;b->direction=direction;return true;
}
bool xhci_cache_get_page_geometry(cache_info_t *i) {
  *i=(cache_info_t){.data_line_size=64};return true;
}
bool cache_clean(const void *p,size_t n) {assert(p && n);return !clean_fail;}
bool cache_invalidate(const void *p,size_t n) {assert(p && n);return !invalidate_fail;}
void xhci_barrier(void) { }
xhci_command_result_t xhci_command_submit(const xhci_trb_t *command,
    xhci_command_completion_t *completion) {
  commands++;*completion=(xhci_command_completion_t){0};
  if (timeout_command) return XHCI_COMMAND_TIMEOUT;
  unsigned int type=(command->control>>XHCI_TRB_TYPE_SHIFT)&63U;
  if (type==XHCI_TRB_ENABLE_SLOT) completion->slot_id=++next_slot;
  else {
    completion->slot_id=command->control>>24;
    xhci_device_t *d=xhci_device_by_slot(completion->slot_id);
    assert(d && command->parameter==d->input.bus && d->prepared);
    assert(d->input.owner==DMA_OWNER_DEVICE && d->output.owner==DMA_OWNER_DEVICE);
    unsigned char *output=d->output.virtual;
    uint32_t *slot=(uint32_t *)output,*ep0=(uint32_t *)(output+d->context_size);
    if (type==XHCI_TRB_ADDRESS_DEVICE) {
      assert(d->lifecycle.address_attempted);
      slot[3]=(2U<<27)|(completion->slot_id+5U);ep0[0]=1;
    } else {
      assert(type==XHCI_TRB_CONFIGURE_ENDPOINT);
      memcpy(slot,(unsigned char *)d->input.virtual+d->context_size,d->context_size);
    }
  }
  completion->completion_code=XHCI_COMPLETION_SUCCESS;
  return XHCI_COMMAND_OK;
}
static void fresh(bool large) {
  // Reset fixture hardware between independent cold-boot experiments.
  memset(devices,0,sizeof(devices));memset(allocated,0,sizeof(allocated));
  memset(dcbaa_entries,0,sizeof(dcbaa_entries));
  hub_configuration_attempted=hub_configured=false;
  allocations=alloc_fail=handoffs=handoff_fail=commands=frees=0;next_slot=0;
  timeout_command=clean_fail=invalidate_fail=false;large_context=large;
}
static void hub_ready(void) {
  xhci_slot_info_t slot;xhci_device_info_t prepared;xhci_address_info_t addressed;
  assert(xhci_enable_slot(&slot)==XHCI_SLOT_OK && slot.slot_id==1);
  assert(internal_hub.lifecycle.slot_requested && internal_hub.slot_id==1);
  assert(xhci_device_prepare(&prepared)==XHCI_DEVICE_OK);
  assert(prepared.context_size==(large_context ? 64 : 32));
  assert(prepared.slot_dword0==((1U<<27)|(3U<<20)) && prepared.slot_dword1==(1U<<16));
  assert(!prepared.slot_dword2 && prepared.max_packet_size==64);
  assert(xhci_address_device(&addressed)==XHCI_ADDRESS_OK);
  xhci_address_info_t repeated;
  unsigned int before=commands;
  assert(xhci_address_device(&repeated)==XHCI_ADDRESS_ALREADY_ATTEMPTED);
  assert(!memcmp(&repeated,&addressed,sizeof(addressed)) && commands==before);
  xhci_hub_info_t configured;
  assert(xhci_hub_configure(4,1,&configured)==XHCI_HUB_OK);
}
static xhci_device_t *reserved(bool downstream) {
  xhci_slot_info_t slot;
  if (downstream) {
    hub_ready();
    assert(xhci_enable_downstream_slot(2,&slot)==XHCI_SLOT_OK);
    return &devices[1];
  }
  assert(xhci_enable_slot(&slot)==XHCI_SLOT_OK);return &internal_hub;
}
static xhci_device_result_t prepare(bool downstream,xhci_device_info_t *i) {
  return downstream ? xhci_downstream_prepare(2,1,i) : xhci_device_prepare(i);
}
static xhci_address_result_t address(bool downstream,xhci_address_info_t *i) {
  return downstream ? xhci_address_downstream(devices[1].slot_id,i) : xhci_address_device(i);
}
int main(void) {
  for (unsigned int large=0;large<2;large++) {
    for (unsigned int child=0;child<2;child++) {
      fresh(large);xhci_device_t *d=reserved(child);xhci_device_info_t p;
      uint64_t hub_entry=dcbaa_entries[1];
      assert(prepare(child,&p)==XHCI_DEVICE_OK);
      assert(p.slot_dword2==(child ? (1U|(2U<<8)) : 0));
      assert(p.slot_dword0==((1U<<27)|((child ? 1U:3U)<<20)|(child ? 2U:0U)));
      assert(p.max_packet_size==(child ? 8U:64U) && p.dcbaa_entry==d->output.bus);
      if (child) assert(dcbaa_entries[1]==hub_entry);
      xhci_address_info_t a;
      assert(address(child,&a)==XHCI_ADDRESS_OK && a.usb_address);
      unsigned int before=commands;
      assert(address(child,&a)==XHCI_ADDRESS_ALREADY_ATTEMPTED && before==commands);
      assert((child ? xhci_enable_downstream_slot(2,&(xhci_slot_info_t){0}) :
          xhci_enable_slot(&(xhci_slot_info_t){0}))!=XHCI_SLOT_OK && before==commands);
      // Uncertain Address Device cannot be resubmitted for either topology.
      fresh(large);d=reserved(child);assert(prepare(child,&p)==XHCI_DEVICE_OK);
      timeout_command=true;assert(address(child,&a)==XHCI_ADDRESS_COMMAND_FAILED);
      before=commands;assert(address(child,&a)==XHCI_ADDRESS_ALREADY_ATTEMPTED);
      assert(before==commands && d->input.owner==DMA_OWNER_DEVICE && !d->addressed);
      fresh(large);d=reserved(child);assert(prepare(child,&p)==XHCI_DEVICE_OK);
      invalidate_fail=true;assert(address(child,&a)==XHCI_ADDRESS_VERIFY_FAILED);
      before=commands;assert(address(child,&a)==XHCI_ADDRESS_ALREADY_ATTEMPTED);
      assert(before==commands && !d->addressed && d->output.pages);
      // Corrupt prepared topology is refused before a command.
      fresh(large);d=reserved(child);assert(prepare(child,&p)==XHCI_DEVICE_OK);
      ((uint32_t *)d->input.virtual)[1]=0;before=commands;
      assert(address(child,&a)==XHCI_ADDRESS_NOT_READY && before==commands);
      for (unsigned int fail=1;fail<=3;fail++) {
        fresh(large);d=reserved(child);unsigned int freed=frees;
        alloc_fail=allocations+fail;
        assert(prepare(child,&p)==XHCI_DEVICE_ALLOCATION_FAILED);
        assert(frees==freed+fail-1 && !d->input.pages && !d->output.pages && !d->ep0.ring.pages);
        fresh(large);d=reserved(child);handoff_fail=handoffs+fail;freed=frees;
        assert(prepare(child,&p)==XHCI_DEVICE_DMA_FAILED && !d->prepared && frees==freed);
        assert(d->input.pages && d->output.pages && d->ep0.ring.pages);
        assert(d->input.owner==(fail==1 ? DMA_OWNER_CPU:DMA_OWNER_DEVICE));
      }
      fresh(large);d=reserved(child);clean_fail=true;
      assert(prepare(child,&p)==XHCI_DEVICE_DMA_FAILED && !d->prepared);
      assert(d->input.owner==DMA_OWNER_DEVICE && dcbaa_entries[d->slot_id]==d->output.bus);
    }
    fresh(large);timeout_command=true;xhci_slot_info_t slot;
    assert(xhci_enable_slot(&slot)==XHCI_SLOT_COMMAND_FAILED);
    unsigned int before=commands;
    assert(xhci_enable_slot(&slot)==XHCI_SLOT_ALREADY_REQUESTED && before==commands);
    fresh(large);devices[1].slot_id=1;
    assert(xhci_enable_slot(&slot)==XHCI_SLOT_INVALID_ID);
    assert(!internal_hub.slot_id && internal_hub.lifecycle.slot_requested);
  }
  puts("xHCI device construction: shared hub/child contexts, 32/64-byte geometry, DMA failure retention and command attempt barriers PASS");
  puts("DMA/cache/MMIO and controller completion modeled; no hardware claim.");
}
