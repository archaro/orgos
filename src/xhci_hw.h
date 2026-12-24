#pragma once

// Internal controller/register/TRB geometry and execution limits.
// xHCI capability register offsets.
#define XHCI_CAPLENGTH_HCIVERSION 0x00U
#define XHCI_HCSPARAMS1           0x04U
#define XHCI_HCSPARAMS2           0x08U
#define XHCI_HCCPARAMS1           0x10U
#define XHCI_DBOFF                0x14U
#define XHCI_RTSOFF               0x18U
#define XHCI_EXT_CAP_PROTOCOL     2U
#define XHCI_EXT_CAP_LIMIT        0x1000U
#define XHCI_EXT_CAP_MAX_HOPS     64U

// Operational registers are relative to CAPLENGTH.
#define XHCI_USBCMD     0x00U
#define XHCI_USBSTS     0x04U
#define XHCI_PAGESIZE   0x08U
#define XHCI_CRCR_LO    0x18U
#define XHCI_CRCR_HI    0x1cU
#define XHCI_DCBAAP_LO  0x30U
#define XHCI_DCBAAP_HI  0x34U
#define XHCI_CONFIG     0x38U
#define XHCI_PORTSC_BASE  0x400U
#define XHCI_PORT_STRIDE  0x10U

// Interrupter registers are relative to the
// interrupter's runtime register block.
#define XHCI_INTR0_OFFSET 0x20U

#define XHCI_IMAN        0x00U
#define XHCI_ERSTSZ      0x08U
#define XHCI_ERSTBA_LO   0x10U
#define XHCI_ERSTBA_HI   0x14U
#define XHCI_ERDP_LO     0x18U
#define XHCI_ERDP_HI     0x1cU

#define XHCI_STS_HALTED   (1U << 0)
#define XHCI_STS_CNR      (1U << 11)
#define XHCI_STS_HOST_ERROR (1U << 2)
#define XHCI_CMD_RUN      (1U << 0)
#define XHCI_CMD_HCRST    (1U << 1)
#define XHCI_CMD_INTE     (1U << 2)
#define XHCI_IMAN_IP      (1U << 0)
#define XHCI_IMAN_IE      (1U << 1)

#define PCI_CMD_BUS_MASTER (1U << 2)

#define XHCI_EP0_TYPE_CONTROL 4U
#define XHCI_EP0_MAX_PACKET 64U

#define XHCI_PORT_CCS     (1U << 0)
#define XHCI_PORT_PED     (1U << 1)
#define XHCI_CONTEXT_SIZE_FLAG (1U << 2)
#define XHCI_PORT_OCA     (1U << 3)
#define XHCI_PORT_PR      (1U << 4)
#define XHCI_PORT_PP      (1U << 9)
#define XHCI_PORT_CSC     (1U << 17)
#define XHCI_PORT_PEC     (1U << 18)
#define XHCI_PORT_WRC     (1U << 19)
#define XHCI_PORT_OCC     (1U << 20)
#define XHCI_PORT_PRC     (1U << 21)
#define XHCI_PORT_PLC     (1U << 22)
#define XHCI_PORT_CEC     (1U << 23)

#define XHCI_RESET_TIMEOUT_US  1000000ULL
#define XHCI_READY_TIMEOUT_US  1000000ULL
#define XHCI_START_TIMEOUT_US 1000000ULL
#define XHCI_PORT_RESET_TIMEOUT_US 1000000ULL

#define XHCI_EP_TYPE_OUT   2U
#define XHCI_EP_TYPE_IN    6U
#define XHCI_EP_TYPE_INTERRUPT_IN 7U
#define XHCI_EP_STATE_RUNNING 1U
#define XHCI_EP_STATE_HALTED 2U
#define XHCI_EP_STATE_STOPPED 3U
#define XHCI_EP_STATE_ERROR  4U

#define XHCI_RING_TRBS 256U
#define XHCI_TRB_CYCLE (1U << 0)
#define XHCI_TRB_TOGGLE_CYCLE (1U << 1)
#define XHCI_TRB_CHAIN (1U << 4)
#define XHCI_TRB_IOC          (1U << 5)
#define XHCI_TRB_IDT          (1U << 6)
#define XHCI_TRB_DIR_IN       (1U << 16)
#define XHCI_SLOT_HUB_FLAG (1U << 26)
#define XHCI_TRB_SETUP_STAGE   2U
#define XHCI_TRB_DATA_STAGE    3U
#define XHCI_TRB_TRT_IN       (3U << 16)
#define XHCI_TRB_STATUS_STAGE  4U
#define XHCI_TRB_LINK          6U
#define XHCI_TRB_NOOP_TRANSFER 8U
#define XHCI_TRB_ENABLE_SLOT   9U
#define XHCI_TRB_DISABLE_SLOT  10U
#define XHCI_TRB_TYPE_SHIFT    10U
#define XHCI_TRB_ADDRESS_DEVICE 11U
#define XHCI_TRB_CONFIGURE_ENDPOINT 12U
#define XHCI_TRB_EVALUATE_CONTEXT 13U
#define XHCI_TRB_STOP_ENDPOINT 15U
#define XHCI_TRB_NOOP_CMD       23U
#define XHCI_TRB_PORT_STATUS_EVENT 34U

#define XHCI_TRANSFER_TIMEOUT_US 1000000ULL
#define XHCI_COMMAND_TIMEOUT_US    1000000ULL

