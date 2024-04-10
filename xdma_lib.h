#ifndef __LIBX_MOD_H
#define __LIBX_MOD_H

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

inline void xdma_device_flag_clear(struct xdma_dev *xdev, unsigned int f);

inline void write_register(u32 value, void *iomem, unsigned long off);
inline u32 read_register(void *iomem);

void unmap_bars(struct xdma_dev *xdev, struct pci_dev *pdev);

int irq_setup(struct xdma_dev *xdev, struct pci_dev *pdev);
void disable_msi_msix(struct xdma_dev *xdev, struct pci_dev *pdev);
void channel_interrupts_enable(struct xdma_dev *xdev, u32 mask);
void channel_interrupts_disable(struct xdma_dev *xdev, u32 mask);
void user_interrupts_disable(struct xdma_dev *xdev, u32 mask);
int irq_msi_setup(struct xdma_dev *xdev, struct pci_dev *pdev);
int irq_setup(struct xdma_dev *xdev, struct pci_dev *pdev);
int enable_msi_msix(struct xdma_dev *xdev, struct pci_dev *pdev);
int map_single_bar(struct xdma_dev *xdev, struct pci_dev *pdev, int idx);
int map_bars(struct xdma_dev *xdev, struct pci_dev *pdev);

struct xdma_dev *alloc_dev_instance(struct pci_dev *pdev);
int xdma_register_init(struct xdma_dev* xdev);
struct xdma_dev *xdma_device_open(const char *mname, struct pci_dev *pdev);

#endif