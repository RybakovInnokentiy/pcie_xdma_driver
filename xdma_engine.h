#ifndef __XDMA_ENGINE_H
#define __XDMA_ENGINE_H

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

static struct xdma_transfer *engine_start(struct xdma_engine *engine);
static struct xdma_request_cb *xdma_request_alloc(unsigned int sdesc_nr);
static void xdma_request_free(struct xdma_request_cb *req);
static struct xdma_request_cb *xdma_init_request(struct sg_table *sgt, u64 ep_addr);
static void channel_interrupts_disable(struct xdma_dev *, u32);
static void user_interrupts_disable(struct xdma_dev *xdev, u32 mask);
static struct xdma_pci_dev *xpdev_alloc(struct pci_dev *);
static struct xdma_dev *alloc_dev_instance(struct pci_dev *);
static void unmap_bars(struct xdma_dev *, struct pci_dev *);
static int map_single_bar(struct xdma_dev *, struct pci_dev *, int);
static int map_bars(struct xdma_dev *, struct pci_dev *);
static int get_engine_channel_id(struct engine_regs *);
static int get_engine_id(struct engine_regs *);
static int engine_init(struct xdma_engine *engine, struct xdma_dev *xdev,  int offset, enum dma_data_direction dir, int channel);
static void engine_free_resource(struct xdma_engine *engine);
static int engine_alloc_resource(struct xdma_engine *engine);
static void engine_alignments(struct xdma_engine *engine);
static int engine_init_regs(struct xdma_engine *engine);
static int engine_destroy(struct xdma_dev *xdev, struct xdma_engine *engine);
static void remove_engines(struct xdma_dev *xdev);
static int probe_for_engine(struct xdma_dev *, enum dma_data_direction, int );
static int probe_engines(struct xdma_dev *);
static int enable_msi_msix(struct xdma_dev *, struct pci_dev *);
static void disable_msi_msix(struct xdma_dev *xdev, struct pci_dev *pdev);
static int irq_msi_setup(struct xdma_dev *, struct pci_dev *);
static int irq_setup(struct xdma_dev *, struct pci_dev *);
static void channel_interrupts_enable(struct xdma_dev *, u32);
static u32 read_interrupts(struct xdma_dev *);
void *xdma_device_open(const char*, struct pci_dev*, int*, int*, int*);

static void transfer_destroy(struct xdma_dev *xdev, struct xdma_transfer *xfer);
static int xdma_engine_stop(struct xdma_engine *engine);
static int transfer_abort(struct xdma_engine *engine, struct xdma_transfer *transfer);
static int engine_status_read(struct xdma_engine *engine, bool clear, bool dump);
static int engine_start_mode_config(struct xdma_engine *engine);
static struct xdma_transfer *engine_start(struct xdma_engine *engine);
static int transfer_queue(struct xdma_engine *engine, struct xdma_transfer *transfer);
static void xdma_desc_set(struct xdma_desc *desc, dma_addr_t rc_bus_addr, u64 ep_addr, int len, int dir);
static int transfer_build(struct xdma_engine *engine, struct xdma_request_cb *req, struct xdma_transfer *xfer, unsigned int desc_max);
static int transfer_desc_init(struct xdma_transfer *transfer, int count);
static void xdma_desc_adjacent(struct xdma_desc *desc, u32 next_adjacent);
static u32 xdma_get_next_adj(unsigned int remaining, u32 next_lo);
static int xdma_desc_control_set(struct xdma_desc *first, u32 control_field);
static int transfer_init(struct xdma_engine *engine, struct xdma_request_cb *req, struct xdma_transfer *xfer);
ssize_t xdma_xfer_submit(void *dev_hndl, int channel, bool write, u64 ep_addr, struct sg_table *sgt, bool dma_mapped, int timeout_ms);

#endif