#include "xdma_lib.h"
#include "xdma_cdev.h"


inline void write_register(u32 value, void *iomem, unsigned long off)
{
	iowrite32(value, iomem);
}

inline u32 read_register(void *iomem)
{
	return ioread32(iomem);
}


/* IRQ handlers */

static irqreturn_t xdma_isr(int irq, void *dev_id)
{
	u32 ch_irq;
	struct xdma_dev *xdev;
	dbg_irq("(irq=%d, dev 0x%p) <<<< ISR.\n", irq, dev_id);
	if (!dev_id) {
		printk("INTx invalid dev id!\n");
		return -IRQ_NONE;
	}
	xdev = (struct xdma_dev *)dev_id;
	if (!xdev) {
		printk("INTx invalid PCI device!\n");
		return IRQ_NONE;
	}

	void __iomem *ctrl_bar = xdev->bar[0];

	ch_irq = ioread32(ctrl_bar + 0x2044);
	dbg_irq("IRQ channel = 0x%08x\n", ch_irq);
	iowrite32(cpu_to_le32(0xFFFFFFFF), ctrl_bar + 0x2018);

	printk("Status H2C interrupts (0x0044 reg) 0x%08x\n", ioread32(ctrl_bar + 0x0044));
	printk("Status C2H interrupts (0x0044 reg) 0x%08x\n", ioread32(ctrl_bar + 0x1044));

	printk("Completed H2C descriptor  1 (0x2048) 0x%08x\n", ioread32(ctrl_bar + 0x0048));
	printk("Completed H2C descriptor 1 (0x2048) 0x%08x\n", ioread32(ctrl_bar + 0x1048));

	/* Stop engines */
	iowrite32(cpu_to_le32(0x01), ctrl_bar + 0x000C); // stop engine (W1C register)
	iowrite32(cpu_to_le32(0x01), ctrl_bar + 0x100C); // stop engine (W1C register)

	/* Enable interrupts before next transfer */
	iowrite32(cpu_to_le32(0xFFFFFFFF), ctrl_bar + 0x2014);
	return IRQ_HANDLED;
}




inline void xdma_device_flag_clear(struct xdma_dev *xdev, unsigned int f)
{
	unsigned long flags;
	xdev->flags &= ~f;
}

struct xdma_dev *xdma_device_open(const char *mname, struct pci_dev *pdev)
{
	struct xdma_dev *xdev = NULL;
	int rv = 0;

	xdev = alloc_dev_instance(pdev);
	if(!xdev)
		return NULL;
	
	xdev->mod_name = DRV_NAME;
	xdev->user_max = MAX_USER_IRQ;
	xdev->h2c_channel_max = XDMA_CHANNEL_NUM_MAX;
	xdev->c2h_channel_max = XDMA_CHANNEL_NUM_MAX;

	rv = pci_enable_device(pdev);
	if (rv) {
		dbg_init("pci_enable_device() failed, %d.\n", rv);
		goto err_enable;
	}

	pci_set_master(pdev);

	rv = pci_request_regions(pdev, xdev->mod_name);
	if(rv)
		goto err_regions;

	rv = map_bars(xdev, pdev);
	if(rv)
		goto err_map;

	if(!dma_set_mask_and_coherent(&pdev->dev, DMA_BIT_MASK(32))) {
		dbg_init("Using a 32-bit DMA mask. \n");
	} else {
		dbg_init("No suitable DMA possible. \n");
		return -EINVAL;
	}

	rv = xdma_register_init(xdev);
	if(rv)
		goto err_mask;

	rv = enable_msi_msix(xdev, pdev);
	if(rv < 0)
		goto err_msix;

	rv = irq_setup(xdev, pdev);
	if(rv < 0)
		goto err_msix;

	channel_interrupts_enable(xdev, ~0);
	// read_interrupts(xdev);

	xdma_device_flag_clear(xdev, XDEV_FLAG_OFFLINE);

	return xdev;

	err_msix:
		disable_msi_msix(xdev, pdev);
	err_mask:
		unmap_bars(xdev, pdev);
	err_map:
	if (xdev->got_regions)
		pci_release_regions(pdev);
	err_regions:
		if (!xdev->regions_in_use)
			pci_disable_device(pdev);
	err_enable:
		return NULL;
}

int xdma_register_init(struct xdma_dev* xdev)
{
	int rv;
	xdev->regs = xdev->bar[xdev->config_bar_idx];
	u32 reg_value;
	write_register(XDMA_CTRL_NON_INCR_ADDR, &xdev->regs->control_w1c, 0);

	reg_value = XDMA_CTRL_IE_DESC_ALIGN_MISMATCH;
	reg_value |= XDMA_CTRL_IE_MAGIC_STOPPED;
	reg_value |= XDMA_CTRL_IE_MAGIC_STOPPED;
	reg_value |= XDMA_CTRL_IE_READ_ERROR;
	reg_value |= XDMA_CTRL_IE_DESC_ERROR;
	reg_value |= XDMA_CTRL_IE_DESC_STOPPED;
	reg_value |= XDMA_CTRL_IE_DESC_COMPLETED;

	write_register(reg_value, &xdev->regs->interrupt_enable_mask, 0);
	return rv;
}

struct xdma_dev *alloc_dev_instance(struct pci_dev *pdev)
{
	int i;
	struct xdma_dev *xdev;
	struct xdma_engine *engine;

	xdev = kzalloc(sizeof(struct xdma_dev), GFP_KERNEL);
	if(!xdev) {
		pr_info("OOM, xdma_dev.\n");
		return NULL;
	}

	xdev->magic = MAGIC_DEVICE;
	xdev->config_bar_idx = -1;
	xdev->user_bar_idx = -1;
	xdev->irq_line = -1;

	xdev->pdev = pdev;

	return xdev;
}

int map_bars(struct xdma_dev *xdev, struct pci_dev *pdev)
{
	int rv;

	/*Map config BAR*/
	rv = map_single_bar(xdev, pdev, XDMA_CONFIG_BAR_NUM);

	if(rv <= 0) {
		pr_info("%s, map config bar %d failed, %d.\n", dev_name(&pdev->dev), XDMA_CONFIG_BAR_NUM, rv);
		goto fail;
	}
	
	xdev->config_bar_idx = XDMA_CONFIG_BAR_NUM;


	/* Map DMA bar*/
	rv = map_single_bar(xdev, pdev, XDMA_DMA_BAR_NUM);

	if(rv <= 0) {
		pr_info("%s, map DMA bar %d failed, %d.\n", dev_name(&pdev->dev), XDMA_DMA_BAR_NUM, rv);
		goto fail;
	}
	
	xdev->user_bar_idx = XDMA_DMA_BAR_NUM;

	return 0;

	fail:
		unmap_bars(xdev, pdev);
		return rv;

}

int map_single_bar(struct xdma_dev *xdev, struct pci_dev *pdev, int idx)
{
	resource_size_t bar_start;
	resource_size_t bar_len;
	resource_size_t map_len;

	bar_start = pci_resource_start(pdev, idx);
	bar_len = pci_resource_len(pdev, idx);
	map_len = bar_len;

	xdev->bar[idx] = NULL;

	if(!bar_len)
		return 0;

	xdev->bar[idx] = pci_iomap(pdev, idx, map_len);

	if(!xdev->bar[idx]) {
		pr_info("Could not map BAR %d. \n", idx);
		return -1;
	}

	pr_info("BAR%d at 0x%llx mapped at 0x%p, length=%llu(/%llu)\n", idx, (u64)bar_start, xdev->bar[idx], (u64)map_len, (u64)bar_len);

	return (int)map_len;

}

int enable_msi_msix(struct xdma_dev *xdev, struct pci_dev *pdev)
{
	int rv = 0;

	if (!xdev) {
		pr_err("Invalid xdev\n");
		return -EINVAL;
	}

	if (!pdev) {
		pr_err("Invalid pdev\n");
		return -EINVAL;
	}

	rv = pci_enable_msi(pdev);
	if(rv < 0)
		dbg_init("Couldn't enable MSI mode: %d \n", rv);

	xdev->msi_enabled = 1;

	return rv;

}

int irq_msi_setup(struct xdma_dev *xdev, struct pci_dev *pdev)
{
	int rv;

	xdev->irq_line = (int)pdev->irq;
	rv = request_irq(pdev->irq, xdma_isr, 0, xdev->mod_name, xdev);
	if (rv)
		dbg_init("Couldn't use IRQ#%d, %d\n", pdev->irq, rv);
	else
		dbg_init("Using IRQ#%d with 0x%p\n", pdev->irq, xdev);

	return rv;
}



int irq_setup(struct xdma_dev *xdev, struct pci_dev *pdev)
{
	u16 pcmd, pcmd_new;

	pci_read_config_word(pdev, PCI_COMMAND, &pcmd);

	pcmd_new = pcmd & ~PCI_COMMAND_INTX_DISABLE;

	if(pcmd_new != pcmd) {
		pr_info("%s: clear INTX_DISABLE, 0x%x -> 0x%x.\n", dev_name(&pdev->dev), pcmd, pcmd_new);
		pci_write_config_word(pdev, PCI_COMMAND, pcmd_new);
	}

	return irq_msi_setup(xdev, pdev);
}


void channel_interrupts_enable(struct xdma_dev *xdev, u32 mask)
{
	struct interrupt_regs *reg = (struct interrupt_regs *)(xdev->bar[xdev->config_bar_idx] + XDMA_OFS_INT_CTRL);

	write_register(mask, &reg->channel_int_enable_w1s, XDMA_OFS_INT_CTRL);
}

void channel_interrupts_disable(struct xdma_dev *xdev, u32 mask)
{
	struct interrupt_regs *reg = (struct interrupt_regs *)(xdev->bar[xdev->config_bar_idx] + XDMA_OFS_INT_CTRL);

	write_register(mask, &reg->channel_int_enable_w1c, XDMA_OFS_INT_CTRL);
}

void user_interrupts_disable(struct xdma_dev *xdev, u32 mask)
{
	struct interrupt_regs *reg = (struct interrupt_regs *)(xdev->bar[xdev->config_bar_idx] + XDMA_OFS_INT_CTRL);

	write_register(mask, &reg->user_int_enable_w1c, XDMA_OFS_INT_CTRL);
}



void disable_msi_msix(struct xdma_dev *xdev, struct pci_dev *pdev)
{
	if (xdev->msi_enabled) {
		pci_disable_msi(pdev);
		xdev->msi_enabled = 0;
	}
}


void unmap_bars(struct xdma_dev *xdev, struct pci_dev *pdev)
{
	int i;

	for(i = 0; i < XDMA_BAR_NUM; i++) {
		if(xdev->bar[i]) {
			pci_iounmap(pdev, xdev->bar[i]);
			xdev->bar[i] = NULL;
		}
	}

	xdev->config_bar_idx = -1;
	xdev->config_bar_idx = -1;
}
