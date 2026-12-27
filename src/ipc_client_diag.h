#pragma once

// Diagnostic-only private page layout, shared by C and preprocessed asm.
// This register/continuation oracle deliberately orchestrates a fixed pair.
// General capacity/dispatch coverage belongs to the multiprocess procedure.
#define IPC_CLIENT_PARTICIPANTS 2U
#define IPC_CLIENT_CASES 31
#define IPC_CLIENT_ROW_BYTES 64
#define IPC_CLIENT_NZCV 248
#define IPC_CLIENT_SP 256
#define IPC_CLIENT_SNAPSHOT_BYTES 264
#define IPC_CLIENT_AFTER 0
#define IPC_CLIENT_BEFORE 272
#define IPC_CLIENT_TEMPLATE 544
#define IPC_CLIENT_RECORD 800
#define IPC_CLIENT_INDEX 800
#define IPC_CLIENT_COMPLETED 808
#define IPC_CLIENT_FAILURE 816
#define IPC_CLIENT_DETAIL 824
#define IPC_CLIENT_DONE 832
#define IPC_CLIENT_SEED 840
#define IPC_CLIENT_BASE_SEED 848
#define IPC_CLIENT_FAULT_AFTER 856
#define IPC_CLIENT_VERIFIED 864
#define IPC_CLIENT_CONTINUATIONS 872
#define IPC_CLIENT_STATUS 880
#define IPC_CLIENT_LENGTH 888
#define IPC_CLIENT_TABLE 960
#define IPC_CLIENT_EXPECTED 3072
#define IPC_CLIENT_ARENA 3584
#define IPC_CLIENT_ARENA_BYTES 512
#define IPC_CLIENT_REPLY_OFFSET 241
#define IPC_CLIENT_DERIVED_CASE 1
#define IPC_CLIENT_DONE_VALUE 0x4950
#define IPC_CLIENT_FAIL_REG 1
#define IPC_CLIENT_FAIL_SP 2
#define IPC_CLIENT_FAIL_NZCV 3
#define IPC_CLIENT_FAIL_STATUS 4
#define IPC_CLIENT_FAIL_LENGTH 5
#define IPC_CLIENT_FAIL_BYTES 6
#define IPC_CLIENT_FAIL_VECTOR 7
// Ten normal client instances, two 3-entry fault variants, one 2-entry
// client-verifier calibration. All orchestration loops are bounded too.
#define IPC_CLIENT_MAX_STEPS (10 * (IPC_CLIENT_CASES + 1) + 6 + 2)

#ifndef __ASSEMBLER__
#include <stdint.h>
typedef struct {
  uint64_t arguments[6];
  int64_t status;
  uint64_t length;
} ipc_client_vector_t;

typedef struct {
  uint64_t index, completed, failure, detail, done, seed, base_seed;
  uint64_t fault_after, verified, continuations, status, length;
  uint64_t reserved[4];
} ipc_client_record_t;

void ipc_client_integration(void);
#endif
