#ifndef __XDMA_ENGINE_H
#define __XDMA_ENGINE_H

#include "xdma_mod.h"

/* bits of the SG DMA control register */
#define XDMA_CTRL_RUN_STOP				       (1UL << 0)
#define XDMA_CTRL_IE_DESC_STOPPED		       (1UL << 1)
#define XDMA_CTRL_IE_DESC_COMPLETED		       (1UL << 2)
#define XDMA_CTRL_IE_DESC_ALIGN_MISMATCH       (1UL << 3)
#define XDMA_CTRL_IE_MAGIC_STOPPED		       (1UL << 4)
#define XDMA_CTRL_IE_IDLE_STOPPED		       (1UL << 6)
#define XDMA_CTRL_IE_READ_ERROR			       (0x1FUL << 9)
#define XDMA_CTRL_IE_DESC_ERROR			       (0x1FUL << 19)
#define XDMA_CTRL_NON_INCR_ADDR			       (1UL << 25)
#define XDMA_CTRL_POLL_MODE_WB			       (1UL << 26)
#define XDMA_CTRL_STM_MODE_WB			       (1UL << 27)


/* obtain the 32 most significant (high) bits of a 32-bit or 64-bit address */
#define PCI_DMA_H(addr) ((addr >> 16) >> 16)
/* obtain the 32 least significant (low) bits of a 32-bit or 64-bit address */
#define PCI_DMA_L(addr) (addr & 0xffffffffUL)

#define XDMA_DESC_BLEN_BITS	28
#define XDMA_DESC_BLEN_MAX	((1 << (XDMA_DESC_BLEN_BITS)) - 1)

void *xdma_device_open(const char*, struct pci_dev*, int*, int*, int*);

static struct xdma_transfer *engine_transfer_completion(struct xdma_engine *engine, struct xdma_transfer *transfer);
static struct xdma_transfer *engine_service_final_transfer(struct xdma_engine *engine, struct xdma_transfer *transfer, u32 *pdesc_completed);
int engine_service_resume(struct xdma_engine *engine);
struct xdma_transfer *engine_service_transfer_list(struct xdma_engine *engine, struct xdma_transfer *transfer, u32 *pdesc_completed);
int engine_service_shutdown(struct xdma_engine *engine);
int engine_service(struct xdma_engine *engine, int desc_writeback);
void engine_service_work(struct xdma_engine *engine);
void char_sgdma_unmap_user_buf(struct xdma_io_cb *cb, bool write);
int char_sgdma_map_user_buf_to_sgl(struct xdma_io_cb *cb, bool write);
u32 xdma_get_next_adj(unsigned int remaining, u32 next_lo);
void remove_engines(struct xdma_dev *xdev);
struct xdma_pci_dev *xpdev_alloc(struct pci_dev *);
void disable_msi_msix(struct xdma_dev *xdev, struct pci_dev *pdev);
void channel_interrupts_disable(struct xdma_dev *xdev, u32 mask);
void user_interrupts_disable(struct xdma_dev *xdev, u32 mask);
u32 read_interrupts(struct xdma_dev *xdev);
void transfer_destroy(struct xdma_dev *xdev, struct xdma_transfer *xfer);
int engine_status_read(struct xdma_engine *engine, bool clear, bool dump);
void xdma_request_free(struct xdma_request_cb *req);
int xdma_engine_stop(struct xdma_engine *engine);
struct xdma_transfer *engine_start(struct xdma_engine *engine);
ssize_t xdma_xfer_submit(void *dev_hndl, int channel, bool write, u64 ep_addr, struct sg_table *sgt, bool dma_mapped, int timeout_ms);
struct xdma_request_cb *xdma_init_request(struct sg_table *sgt, u64 ep_addr);

#endif