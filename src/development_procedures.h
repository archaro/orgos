#pragma once
#include <stdbool.h>
#include <stdint.h>

// Fixed trusted development entries, never an application service API.
void development_space_factory(void);
void development_page(void);
void development_page_run(void);
void development_svc(void);
void development_el0(void);
void development_mapping(void);
void development_usermem(void);
void development_syscall(void);
void development_ipc(void);
void ipc_client_integration(void);
void development_watchdog(unsigned int id);
void development_contexts(unsigned int variant);
void development_evidence_faults(void);
void development_pcie_dma(void);
void development_msi_software(void);
void development_msi_physical(void);
void development_dma_owner(void);
void development_dma_cache(void);
void development_dma_edge(void);
void development_dma_status(void);
void development_midiout(uint32_t generation, unsigned int cable);
void development_midiwrap(uint32_t generation, unsigned int cable);

void development_processes(void);
bool development_staged_step(void);

bool development_multiprocess_step(void);

void development_console_peers_prepare(void);
bool development_console_peers_step(void);
