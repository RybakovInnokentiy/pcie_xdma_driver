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

static void channel_interrupts_disable(struct xdma_dev *, u32);
inline void write_register(u32, void *, unsigned long);
inline u32 read_register(void *);
static struct xdma_pci_dev *xpdev_alloc(struct pci_dev *);
static struct xdma_dev *alloc_dev_instance(struct pci_dev *);
static void unmap_bars(struct xdma_dev *, struct pci_dev *);
static int map_single_bar(struct xdma_dev *, struct pci_dev *, int);
static int map_bars(struct xdma_dev *, struct pci_dev *);
static int get_engine_channel_id(struct engine_regs *)
static int get_engine_id(struct engine_regs *);
static int engine_init(struct xdma_engine *engine, struct xdma_dev *xdev, 
					   int offset, enum dma_data_direction dir, int channel);
static void engine_free_resource(struct xdma_engine *);
static int engine_alloc_resource(struct xdma_engine *);
static void engine_alignments(struct xdma_engine *);
static int engine_init_regs(struct xdma_engine *);
static int probe_for_engine(struct xdma_dev *, enum dma_data_direction, int );
static int probe_engines(struct xdma_dev *);
static int enable_msi_msix(struct xdma_dev *, struct pci_dev *);
static int irq_msi_setup(struct xdma_dev *, struct pci_dev *);
static int irq_setup(struct xdma_dev *, struct pci_dev *);
static void channel_interrupts_enable(struct xdma_dev *, u32);
static u32 read_interrupts(struct xdma_dev *);
void *xdma_device_open(const char*, struct pci_dev*, int*, int*, int*);

#endif