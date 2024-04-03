#include "xdma_engine.h"
#include "xdma_cdev.h"

static unsigned int desc_blen_max = XDMA_DESC_BLEN_MAX;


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
static int probe_for_engine(struct xdma_dev *, enum dma_data_direction, int );
static int probe_engines(struct xdma_dev *);
static int enable_msi_msix(struct xdma_dev *, struct pci_dev *);
static int irq_msi_setup(struct xdma_dev *, struct pci_dev *);
static int irq_setup(struct xdma_dev *, struct pci_dev *);
static void channel_interrupts_enable(struct xdma_dev *, u32);

static int transfer_abort(struct xdma_engine *engine, struct xdma_transfer *transfer);
static struct xdma_request_cb *xdma_request_alloc(unsigned int sdesc_nr);
static int engine_start_mode_config(struct xdma_engine *engine);
static int transfer_queue(struct xdma_engine *engine, struct xdma_transfer *transfer);
static void xdma_desc_set(struct xdma_desc *desc, dma_addr_t rc_bus_addr, u64 ep_addr, int len, int dir);
static int transfer_build(struct xdma_engine *engine, struct xdma_request_cb *req, struct xdma_transfer *xfer, unsigned int desc_max);
static int transfer_desc_init(struct xdma_transfer *transfer, int count);
static void xdma_desc_adjacent(struct xdma_desc *desc, u32 next_adjacent);
static int xdma_desc_control_set(struct xdma_desc *first, u32 control_field);
static int transfer_init(struct xdma_engine *engine, struct xdma_request_cb *req, struct xdma_transfer *xfer);


inline void write_register(u32 value, void *iomem, unsigned long off)
{
	iowrite32(value, iomem);
}

inline u32 read_register(void *iomem)
{
	return ioread32(iomem);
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

void transfer_destroy(struct xdma_dev *xdev, struct xdma_transfer *xfer)
{
	memset(xfer->desc_virt, 0, xfer->desc_num * sizeof(struct xdma_desc));

	if(xfer->last_in_request && (xfer->flags & XFER_FLAG_NEED_UNMAP)) {
		struct sg_table *sgt = xfer->sgt;

		if(sgt->nents) {
			dma_unmap_sg(&xdev->pdev->dev, sgt->sgl, sgt->nents, xfer->dir);
			sgt->nents = 0;
		}
	}
}

static irqreturn_t xdma_isr(int irq, void *dev_id)
{
	u32 ch_irq;
	u32 user_irq;
	u32 mask;
	struct xdma_dev *xdev;
	struct interrupt_regs *irq_regs;

	dbg_irq("(irq=%d, dev 0x%p) <<<< ISR.\n", irq, dev_id);
	if (!dev_id) {
		pr_err("Invalid dev_id on irq line %d\n", irq);
		return -IRQ_NONE;
	}
	xdev = (struct xdma_dev *)dev_id;
	if (!xdev) {
		WARN_ON(!xdev);
		dbg_irq("%s(irq=%d) xdev=%p ??\n", __func__, irq, xdev);
		return IRQ_NONE;
	}

	irq_regs = (struct interrupt_regs *)(xdev->bar[xdev->config_bar_idx] + XDMA_OFS_INT_CTRL);

	ch_irq = read_register(&irq_regs->channel_int_request);
	dbg_irq("ch_irq = 0x%08x\n", ch_irq);

	if (ch_irq)
		channel_interrupts_disable(xdev, ch_irq);

	user_irq = read_register(&irq_regs->user_int_request);
	dbg_irq("user_irq = 0x%08x\n", user_irq);

	/*Continue of handler */
	xdev->irq_count++;
	return IRQ_HANDLED;
}

static struct xdma_request_cb *xdma_request_alloc(unsigned int sdesc_nr)
{
	struct xdma_request_cb *req;
	unsigned int size = sizeof(struct xdma_request_cb) + sdesc_nr * sizeof(struct sw_desc);

	req = kzalloc(size, GFP_KERNEL);
	if(!req) {
		req = vmalloc(size);
		if(req)
			memset(req, 0, size);
	}
	if(!req) {
		pr_info("OOM, %u sw_desc, %u.\n", sdesc_nr, size);
		return NULL;
	}
	return req;
}



static int engine_start_mode_config(struct xdma_engine *engine)
{
	u32 w;

	w = (u32)XDMA_CTRL_RUN_STOP;
	w |= (u32)XDMA_CTRL_IE_READ_ERROR;
	w |= (u32)XDMA_CTRL_IE_DESC_ERROR;
	w |= (u32)XDMA_CTRL_IE_DESC_ALIGN_MISMATCH;
	w |= (u32)XDMA_CTRL_IE_MAGIC_STOPPED;
	w |= (u32)XDMA_CTRL_IE_DESC_STOPPED;
	w |= (u32)XDMA_CTRL_IE_DESC_COMPLETED;

	if(engine->non_incr_addr)
		w |= (u32)XDMA_CTRL_NON_INCR_ADDR;

	write_register(w, &engine->regs->control, (unsigned long)(&engine->regs->control) - (unsigned long)(&engine->regs));

	w = read_register(&engine->regs->status);
	dbg_tfr("ioread32(0x%p) = 0x%08x (dummy read flushes writes).\n", &engine->regs->status, w);

	return 0;
}

int xdma_engine_stop(struct xdma_engine *engine)
{
	u32 w;

	w = 0;
	w |= (u32)XDMA_CTRL_IE_DESC_ALIGN_MISMATCH;
	w |= (u32)XDMA_CTRL_IE_MAGIC_STOPPED;
	w |= (u32)XDMA_CTRL_IE_READ_ERROR;
	w |= (u32)XDMA_CTRL_IE_DESC_ERROR;
	w |= (u32)XDMA_CTRL_IE_DESC_STOPPED;
	w |= (u32)XDMA_CTRL_IE_DESC_COMPLETED;

	write_register(w, &engine->regs->control, (unsigned long)(&engine->regs->control) - (unsigned long)(&engine->regs));

	engine->running = 0;

	return 0;
}

int engine_status_read(struct xdma_engine *engine, bool clear, bool dump)
{
	int rv = 0;

	if(!engine) {
		pr_err("dma engine NULL\n");
		return -EINVAL;
	}

	if (clear)
		engine->status = read_register(&engine->regs->status_rc);
	else
		engine->status = read_register(&engine->regs->status);

	return rv;
}


struct xdma_transfer *engine_start(struct xdma_engine *engine)
{
	struct xdma_transfer *transfer;
	u32 w, next_adj;
	int rv;

	if(list_empty(&engine->transfer_list)) {
		pr_debug("%s engine transfer queue must not be empty", engine->name);
		return NULL;
	}

	transfer = list_entry(engine->transfer_list.next, struct xdma_transfer, entry);

	if(!transfer) {
		pr_debug("%s queued transfer must not be empty \n", engine->name);
		return NULL;
	}

	engine->shutdown = ENGINE_SHUTDOWN_NONE;
	engine->desc_dequeued = 0;

	w = cpu_to_le32(PCI_DMA_L(transfer->desc_bus));
	write_register(w, &engine->sgdma_regs->first_desc_lo, (unsigned long)(&engine->sgdma_regs->first_desc_lo) - (unsigned long)(&engine->sgdma_regs));

	w = cpu_to_le32(PCI_DMA_H(transfer->desc_bus));
	write_register(w, &engine->sgdma_regs->first_desc_hi, (unsigned long)(&engine->sgdma_regs->first_desc_hi) - (unsigned long)(&engine->sgdma_regs));

	next_adj = xdma_get_next_adj(transfer->desc_adjacent, cpu_to_le32(PCI_DMA_L(transfer->desc_bus)));

	write_register(next_adj, &engine->sgdma_regs->first_desc_adjacent, (unsigned long)(&engine->sgdma_regs->first_desc_adjacent) - (unsigned long)(&engine->sgdma_regs));

	rv = engine_start_mode_config(engine);
	if(rv < 0) {
		pr_err("Failed to start engine mode config\n");
		return NULL;
	}

	rv = engine_status_read(engine, 0, 0);
	if(rv < 0) {
		pr_err("Failed to read engine status");
		return NULL;
	}

	engine->running = 1;

	return transfer;

}

void xdma_request_free(struct xdma_request_cb *req)
{
	if(((unsigned int)req) >= VMALLOC_START && ((unsigned int)req) < VMALLOC_END)
		vfree(req);
	else
		kfree(req);
}


struct xdma_request_cb *xdma_init_request(struct sg_table *sgt, u64 ep_addr)
{
	struct xdma_request_cb *req;
	struct scatterlist *sg = sgt->sgl;
	int max = sgt->nents;
	int extra = 0;
	int i, j = 0;


	for (i = 0; i < max; i++, sg = sg_next(sg)) {
		unsigned int len = sg_dma_len(sg);

		if (unlikely(len > desc_blen_max))
			extra += (len + desc_blen_max - 1) / desc_blen_max;
	}

	max += extra;

	req = xdma_request_alloc(max);

	if (!req)
		return NULL;

	req->sgt = sgt;
	req->ep_addr = ep_addr;

	for(i = 0, sg = sgt->sgl; i < sgt->nents; i++, sg = sg_next(sg)) {
		unsigned int tlen =  sg_dma_len(sg);
		dma_addr_t addr = sg_dma_address(sg);

		req->total_len += tlen;

		while(tlen) {
			req->sdesc[j].addr = addr;
			if(tlen > desc_blen_max) {
				req->sdesc[j].len = desc_blen_max;
				addr += desc_blen_max;
				tlen -= desc_blen_max;
			} else {
				req->sdesc[j].len = tlen;
				tlen = 0;
			}
			j++;
		}
	}

	if(j > max) {
		pr_err("Cannot transfer more than supported length %d\n", desc_blen_max);
		xdma_request_free(req);
		return NULL;
	}
	req->sw_desc_cnt = j;

	return req;

}

struct xdma_pci_dev *xpdev_alloc(struct pci_dev *pdev)
{
        struct xdma_pci_dev *xpdev = kmalloc(sizeof(*xpdev), GFP_KERNEL);
        if(!xpdev)
                return NULL;
        memset(xpdev, 0, sizeof(*xpdev));

        xpdev->pdev = pdev;
        xpdev->user_max = MAX_USER_IRQ;
        xpdev->c2h_channel_max = XDMA_CHANNEL_NUM_MAX;
        xpdev->h2c_channel_max = XDMA_CHANNEL_NUM_MAX;

        return xpdev;

}

static struct xdma_dev *alloc_dev_instance(struct pci_dev *pdev)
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

	engine = xdev->engine_h2c;
	for(i = 0; i < XDMA_CHANNEL_NUM_MAX; i++, engine++) {
		INIT_LIST_HEAD(&engine->transfer_list);
	}

	engine = xdev->engine_c2h;
	for(i = 0; i < XDMA_CHANNEL_NUM_MAX; i++, engine++) {
		INIT_LIST_HEAD(&engine->transfer_list);
	}

	return xdev;
}

static int map_single_bar(struct xdma_dev *xdev, struct pci_dev *pdev, int idx)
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

static void unmap_bars(struct xdma_dev *xdev, struct pci_dev *pdev)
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

static int map_bars(struct xdma_dev *xdev, struct pci_dev *pdev)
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

static int get_engine_channel_id(struct engine_regs *regs)
{
	int value;

	if (!regs) {
		pr_err("Invalid engine registers\n");
		return -EINVAL;
	}

	value = read_register(&regs->identifier);

	return (value & 0x00000f00U) >> 8;
}

static int get_engine_id(struct engine_regs *regs)
{
	int value;

	if(!regs) {
		pr_err("Invalid engine register \n");
		return -EINVAL;
	}

	value = read_register(&regs->identifier);
 
	return (value & 0xffff0000U) >> 8;
}

static int engine_init(struct xdma_engine *engine, struct xdma_dev *xdev, int offset, enum dma_data_direction dir, int channel)
{
	int rv;

	engine->magic = MAGIC_ENGINE;
	engine->channel = channel;
	engine->irq_bitmask = (1 << XDMA_ENG_IRQ_NUM) - 1;
	engine->xdev = xdev;
	engine->regs = xdev->bar[xdev->config_bar_idx] + offset;
	engine->sgdma_regs = xdev->bar[xdev->config_bar_idx] + offset + SGDMA_OFFSET_FROM_CHANNEL;

	engine->dir = dir;
	snprintf(engine->name, sizeof(engine->name), "%d-%s%d-%s", xdev->idx, (dir == DMA_TO_DEVICE) ? "H2C" : "C2H", channel, "MM");
	engine->desc_max = XDMA_ENGINE_XFER_MAX_DESC;

	// INIT_WORK(&engine->work, engine_service_work);

	rv = engine_alloc_resource(engine);
	if(rv)
		return rv;

	rv = engine_init_regs(engine);
		if (rv)
			return rv;

	return 0;
}

static void engine_free_resource(struct xdma_engine *engine)
{
	struct xdma_dev *xdev = engine->xdev;

	if(engine->desc) {
		dbg_init("device %s, engine %s pre-alloc desc 0x%p, 0x%llx.\n", dev_name(&xdev->pdev->dev), engine->name, engine->desc, engine->desc_bus);
		dma_free_coherent(&xdev->pdev->dev, engine->desc_max * sizeof(struct xdma_desc), engine->desc, engine->desc_bus);
		engine->desc = NULL;
	}
}

static int engine_alloc_resource(struct xdma_engine *engine)
{
	struct xdma_dev *xdev = engine->xdev;

	engine->desc = dma_alloc_coherent(&xdev->pdev->dev, engine->desc_max * sizeof(struct xdma_desc), &engine->desc_bus, GFP_KERNEL);

	if(!engine->desc) {
		pr_warn("dev %s, %s pre-alloc desc OOM.\n", dev_name(&xdev->pdev->dev), engine->name);
		goto err_out;
	}

	return 0;

	err_out:
		engine_free_resource(engine);
		return -ENOMEM;
}

static void engine_alignments(struct xdma_engine *engine)
{
	u32 w;
	u32 align_bytes;
	u32 granularity_bytes;
	u32 address_bits;

	w = read_register(&engine->regs->alignments);
	align_bytes = (w & 0x00ff0000U) >> 16;
	granularity_bytes = (w & 0x0000ff00U) >> 8;
	address_bits = (w & 0x000000ffU);

	if(w) {
		engine->addr_align = align_bytes;
		engine->len_granularity = granularity_bytes;
		engine->addr_bits = address_bits;
	} else {
		engine->addr_align = 1;
		engine->len_granularity = 1;
		engine->addr_bits = 64;
	}
}

static int engine_init_regs(struct xdma_engine *engine)
{
	u32 reg_value;

	write_register(XDMA_CTRL_NON_INCR_ADDR, &engine->regs->control_w1c, (unsigned long) (&engine->regs->control_w1c) - (unsigned long) (&engine->regs));

	engine_alignments(engine);

	reg_value = XDMA_CTRL_IE_DESC_ALIGN_MISMATCH;
	reg_value |= XDMA_CTRL_IE_MAGIC_STOPPED;
	reg_value |= XDMA_CTRL_IE_MAGIC_STOPPED;
	reg_value |= XDMA_CTRL_IE_READ_ERROR;
	reg_value |= XDMA_CTRL_IE_DESC_ERROR;
	reg_value |= XDMA_CTRL_IE_DESC_STOPPED;
	reg_value |= XDMA_CTRL_IE_DESC_COMPLETED;

	write_register(reg_value, &engine->regs->interrupt_enable_mask, (unsigned long)(&engine->regs->interrupt_enable_mask) - (unsigned long)(&engine->regs));

	engine->interrupt_enable_mask_value = reg_value;

	return 0;
}

static int engine_destroy(struct xdma_dev *xdev, struct xdma_engine *engine)
{
	if(!xdev) {
		pr_err("Invalid xdev\n");
		return -EINVAL;
	}

	if(!engine) {
		pr_err("dma engine NULL\n");
		return -EINVAL;
	}

	dbg_sg("Shutting down engine %s%d\n", engine->name, engine->channel);

	/* Disable interrupts to stop processing new events during shutdown */
	write_register(0x0, &engine->regs->interrupt_enable_mask, (unsigned long)(&engine->regs->interrupt_enable_mask) - (unsigned long)(&engine->regs));

	engine_free_resource(engine);

	memset(engine, 0, sizeof(struct xdma_engine));

	return 0;
}

void remove_engines(struct xdma_dev *xdev)
{
	struct xdma_engine *engine;
	int i;
	int rv;

	if(!xdev) {
		pr_err("Invalid xdev \n");
		return;
	}

	for(i = 0; i < xdev->h2c_channel_max; i++) {
		engine = &xdev->engine_h2c[i];
		if(engine->magic == MAGIC_ENGINE) {
			dbg_sg("Remove %s, %d", engine->name, i);
			rv = engine_destroy(xdev, engine);
			if(rv < 0)
				pr_err("Failed to destroy H2C engine %d \n", i);
			dbg_sg("%s, %d removed", engine->name, i);
		}
	}

	for(i = 0; i < xdev->c2h_channel_max; i++) {
		engine = &xdev->engine_c2h[i];
		if(engine->magic == MAGIC_ENGINE) {
			dbg_sg("Remove %s, %d", engine->name, i);
			rv = engine_destroy(xdev, engine);
			if(rv < 0)
				pr_err("Failed to destroy C2H engine %d \n", i);
			dbg_sg("%s, %d removed", engine->name, i);
		}
	}
}

static int probe_for_engine(struct xdma_dev *xdev, enum dma_data_direction dir, int channel)
{
	struct engine_regs *regs;
	struct xdma_engine *engine;
	int offset = channel * CHANNEL_SPACING;
	u32 engine_id;
	u32 engine_id_expected;
	u32 channel_id;
	int rv;

	if(dir == DMA_TO_DEVICE) {
		engine = &xdev->engine_h2c[channel];
	} else {
		offset += H2C_CHANNEL_OFFSET;
		engine = &xdev->engine_c2h[channel];
	}

	regs = xdev->bar[xdev->config_bar_idx] + offset;
	engine_id = get_engine_id(regs);
	channel_id = get_engine_channel_id(regs);

	rv = engine_init(engine, xdev, offset, dir, channel);
	if(rv != 0) {
		pr_info("failed to create AXI %s %d engine.\n", dir == DMA_TO_DEVICE ? "H2C" : "C2H", channel);
		return rv;
	}

	pr_info("Engines succesfully created\n");

	return 0;

}

static int probe_engines(struct xdma_dev *xdev)
{
	int i;
	int rv = 0;

	if(!xdev) {
		pr_err("Invalid xdev\n");
		return -EINVAL;
	}

	/* iterate over channels */

	for(i = 0; i < xdev->h2c_channel_max; i++) {
		rv = probe_for_engine(xdev, DMA_TO_DEVICE, i);
		if(rv)
			break;
	}
	xdev->h2c_channel_max = i;

	for(i = 0; i < xdev->c2h_channel_max; i++) {
		rv = probe_for_engine(xdev, DMA_FROM_DEVICE, i);
		if(rv)
			break;
	}
	xdev->c2h_channel_max = i;

	return 0;
}

void disable_msi_msix(struct xdma_dev *xdev, struct pci_dev *pdev)
{
	if (xdev->msi_enabled) {
		pci_disable_msi(pdev);
		xdev->msi_enabled = 0;
	}
}

static int enable_msi_msix(struct xdma_dev *xdev, struct pci_dev *pdev)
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

u32 xdma_get_next_adj(unsigned int remaining, u32 next_lo)
{
	unsigned int next_index;

	if(remaining <= 1)
		return 0;

	next_index = ((next_lo & (XDMA_PAGE_SIZE - 1)) >> 5) % XDMA_MAX_ADJ_BLOCK_SIZE;

	return min(XDMA_MAX_ADJ_BLOCK_SIZE - next_index - 1, remaining - 1);
}

static int irq_msi_setup(struct xdma_dev *xdev, struct pci_dev *pdev)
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


static int irq_setup(struct xdma_dev *xdev, struct pci_dev *pdev)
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

static void channel_interrupts_enable(struct xdma_dev *xdev, u32 mask)
{
	struct interrupt_regs *reg = (struct interrupt_regs *)(xdev->bar[xdev->config_bar_idx] + XDMA_OFS_INT_CTRL);

	write_register(mask, &reg->channel_int_enable_w1s, XDMA_OFS_INT_CTRL);
}

static inline u32 build_u32(u32 hi, u32 lo)
{
	return ((hi & 0xFFFFUL) << 16) | (lo & 0xFFFFUL);
}

u32 read_interrupts(struct xdma_dev *xdev)
{
	struct interrupt_regs *reg = (struct interrupt_regs *)(xdev->bar[xdev->config_bar_idx] + XDMA_OFS_INT_CTRL);

	u32 lo;
	u32 hi;

    hi = read_register(&reg->user_int_request);
	dbg_io("ioread32(0x%p) returned 0x%08x (user_int_request).\n", &reg->user_int_request, hi);
	lo = read_register(&reg->channel_int_request);
	dbg_io("ioread32(0x%p) returned 0x%08x (channel_int_request)\n", &reg->channel_int_request, lo);

	return build_u32(hi, lo);
}

static inline void xdma_device_flag_clear(struct xdma_dev *xdev, unsigned int f)
{
	unsigned long flags;
	xdev->flags &= ~f;
}

void *xdma_device_open(const char *mname, struct pci_dev *pdev, int *user_max, int *h2c_channel_max, int *c2h_channel_max)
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

	rv = probe_engines(xdev);
	if(rv)
		goto err_mask;

	rv = enable_msi_msix(xdev, pdev);
	if(rv < 0)
		goto err_engines;

	rv = irq_setup(xdev, pdev);
	if(rv < 0)
		goto err_msix;

	channel_interrupts_enable(xdev, ~0);
	read_interrupts(xdev);

	*user_max = xdev->user_max;
	*h2c_channel_max = xdev->h2c_channel_max;
	*c2h_channel_max = xdev->c2h_channel_max;

	xdma_device_flag_clear(xdev, XDEV_FLAG_OFFLINE);

	return (void *) xdev;

	err_msix:
		disable_msi_msix(xdev, pdev);
	err_engines:
		remove_engines(xdev);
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
