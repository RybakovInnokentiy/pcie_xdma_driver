#include "xdma_cdev.h"
#include "xdma_engine.h"

unsigned int h2c_timeout = 10;
module_param(h2c_timeout, uint, 0644);
MODULE_PARM_DESC(h2c_timeout, "H2C sgdma timeout in seconds, default is 10 sec.");

unsigned int c2h_timeout = 10;
module_param(c2h_timeout, uint, 0644);
MODULE_PARM_DESC(c2h_timeout, "C2H sgdma timeout in seconds, default is 10 sec.");

int xcdev_check(const char *fname, struct xdma_cdev *xcdev, bool check_engine)
{
	struct xdma_dev *xdev;

	if(!xcdev || xcdev->magic != MAGIC_CHAR) {
		pr_info("%s, xcdev 0x%p, magic 0x%lx.\n", fname, xcdev, xcdev ? xcdev->magic : 0xFFFFFFFF);
		return -EINVAL;
	}

	xdev = xcdev->xdev;
	if (!xdev || xdev->magic != MAGIC_DEVICE) {
		pr_info("%s, xdev 0x%p, magic 0x%lx.\n", fname, xdev, xdev ? xdev->magic : 0xFFFFFFFF);
		return -EINVAL;
	}

	if(check_engine) {
		struct xdma_engine *engine = xcdev->engine;
		if(!engine || engine->magic != MAGIC_ENGINE) {
			pr_info("%s, engine 0x%p, magic 0x%lx.\n", fname, engine, engine ? engine->magic : 0xFFFFFFFF);
			return -EINVAL;
		}
	}

	return 0;
}

static int check_transfer_align(struct xdma_engine *engine, const char __user *buf, size_t count, loff_t pos, int sync)
{
	if(!engine) {
		pr_err("Invalid DMA engine \n");
		return -EINVAL;
	}

	if(engine->non_incr_addr) {
		int buf_lsb = (int)((uintptr_t) buf) & (engine->addr_align -1);
		size_t len_lsb = count & ((size_t)engine->len_granularity - 1);
		int pos_lsb = (int)pos & (engine->addr_align - 1);

		dbg_tfr("AXI ST or MM non-incremental");
		dbg_tfr("buf_lsb = %d, pos_lsb = %d, len_lsb =  %ld\n", buf_lsb, pos_lsb, len_lsb);
	} else {

	}

	return 0;
}

static int xdma_desc_control_set(struct xdma_desc *first, u32 control_field)
{
	u32 control = le32_to_cpu(first->control) & ~(LS_BYTE_MASK);
	printk("CONTROL READ VALUE is 0x%08x\n", control);
	if(control_field & ~(LS_BYTE_MASK)) {
		pr_err("Invalid control field \n");
		return -EINVAL;
	}

	control |= control_field;

	first->control = cpu_to_le32(control);
	return 0;
}


static void xdma_desc_adjacent(struct xdma_desc *desc, u32 next_adjacent)
{
	u32 control = le32_to_cpu(desc->control) & 0x0000f0ffUL;

	control |= 0xAD4B0000UL | (next_adjacent << 8);

	desc->control = cpu_to_le32(control);
}

static int transfer_desc_init(struct xdma_transfer *transfer, int count)
{
	struct xdma_desc *desc_virt = transfer->desc_virt;
	dma_addr_t desc_bus = transfer->desc_bus;
	printk("DESC BUS addres is 0x%08x\n", desc_bus);
	int i;

	for(i = 0; i < count - 1; i++) {

		desc_bus += sizeof(struct xdma_desc);

		desc_virt[i].next_lo = cpu_to_le32(PCI_DMA_L(desc_bus));
		desc_virt[i].next_hi = cpu_to_le32(PCI_DMA_H(desc_bus));
		desc_virt[i].bytes = cpu_to_le32(0);

		desc_virt[i].control = cpu_to_le32(DESC_MAGIC);
	}

	desc_virt[i].next_lo = cpu_to_le32(PCI_DMA_L(desc_bus));
	desc_virt[i].next_hi = cpu_to_le32(PCI_DMA_H(desc_bus));
	desc_virt[i].bytes = cpu_to_le32(0);
	desc_virt[i].control = cpu_to_le32(DESC_MAGIC);

	return 0;
}

static void xdma_desc_set(struct xdma_desc *desc, dma_addr_t rc_bus_addr, u64 ep_addr, int len, int dir)
{
	printk("END POINT high addr is 0x%08x\n", PCI_DMA_H(ep_addr));
	printk("END POINT low addr is 0x%08x\n", PCI_DMA_L(ep_addr));
	desc->bytes = cpu_to_le32(len);
	if(dir == DMA_TO_DEVICE){
		desc->src_addr_lo = cpu_to_le32(PCI_DMA_L(rc_bus_addr));
		desc->src_addr_hi = cpu_to_le32(PCI_DMA_H(rc_bus_addr));
		desc->dst_addr_lo = cpu_to_le32(PCI_DMA_L(ep_addr));
		desc->dst_addr_hi = cpu_to_le32(PCI_DMA_H(ep_addr));	
	} else {
		desc->src_addr_lo = cpu_to_le32(PCI_DMA_L(ep_addr));
		desc->src_addr_hi = cpu_to_le32(PCI_DMA_H(ep_addr));
		desc->dst_addr_lo = cpu_to_le32(PCI_DMA_L(rc_bus_addr));
		desc->dst_addr_hi = cpu_to_le32(PCI_DMA_H(rc_bus_addr));
	}
}

static int transfer_build(struct xdma_engine *engine, struct xdma_request_cb *req, struct xdma_transfer *xfer, unsigned int desc_max)
{
	struct sw_desc *sdesc = &(req->sdesc[req->sw_desc_idx]);
	int i = 0;
	int j = 0;
	dma_addr_t bus = xfer->res_bus;

	printk("DESC MAX is %d\n", desc_max);
	for(; i < desc_max; i++, j++, sdesc++) {
		xdma_desc_set(xfer->desc_virt + j, sdesc->addr, req->ep_addr, sdesc->len, xfer->dir);

		xfer->len += sdesc->len;

		if(!engine->non_incr_addr)
			req->ep_addr += sdesc->len;

	}

	req->sw_desc_idx += desc_max;
	return 0;
}

static int transfer_abort(struct xdma_engine *engine, struct xdma_transfer *transfer)
{
	struct xdma_transfer *head;

	head = list_entry(engine->transfer_list.next, struct xdma_transfer, entry);
	if(head == transfer)
		list_del(engine->transfer_list.next);
	else
		pr_info("engine %s, transfer 0x%p NOT found, 0x%p.\n", engine->name, transfer, head);

	if (transfer->state == TRANSFER_STATE_SUBMITTED)
		transfer->state = TRANSFER_STATE_ABORTED;

	return 0;
}

static int transfer_init(struct xdma_engine *engine, struct xdma_request_cb *req, struct xdma_transfer *xfer)
{
	unsigned int desc_max = min_t(unsigned int, req->sw_desc_cnt - req->sw_desc_idx, engine->desc_max);

	int i = 0;
	int last = 0;
	u32 control;
	unsigned long flags;

	memset(xfer, 0, sizeof(*xfer));

	xfer->dir = engine->dir;
	xfer->desc_virt = engine->desc + engine->desc_idx;
	xfer->desc_bus = engine->desc_bus + (sizeof(struct xdma_desc) * engine->desc_idx);
	xfer->desc_index = engine->desc_idx;

	if((engine->desc_idx + desc_max) >= engine->desc_max)
		desc_max = engine->desc_max - engine->desc_idx;

	transfer_desc_init(xfer, desc_max);

	transfer_build(engine, req, xfer, desc_max);

	last = desc_max - 1;

	control = XDMA_DESC_STOPPED;
	control |= XDMA_DESC_EOP;
	control |= XDMA_DESC_COMPLETED;
	xdma_desc_control_set(xfer->desc_virt + last, control);

	xfer->desc_num = desc_max;
	engine->desc_idx = (engine->desc_idx + desc_max) % engine->desc_max;
	engine->desc_used += desc_max;

	for(i = 0; i < xfer->desc_num; i++) {
		u32 next_adj = xdma_get_next_adj(xfer->desc_num - i - 1, (xfer->desc_virt + i)->next_lo);
		xdma_desc_adjacent(xfer->desc_virt + i, next_adj);
	}

	return 0;
}

static int transfer_queue(struct xdma_engine *engine, struct xdma_transfer *transfer)
{
	int rv = 0;
	struct xdma_transfer *transfer_started;
	struct xdma_dev *xdev;
	unsigned long flags;

	if(!engine) {
		pr_err("dma engine NULL \n");
		return -EINVAL;
	}

	if(!engine->xdev){
		pr_err("Invalid xdev \n");
		return -EINVAL;
	}

	if(!transfer){
		pr_err("%s Invalid DMA transfer\n", engine->name);
		return -EINVAL;
	}

	if(transfer->desc_num == 0){
		pr_err("%s void descriptors in the transfer list\n", engine->name);
		return -EINVAL;
	}

	xdev = engine->xdev;

	printk("Transfer queued\n");
	transfer->state = TRANSFER_STATE_SUBMITTED;
	list_add_tail(&transfer->entry, &engine->transfer_list);

	if(!engine->running) {
		transfer_started = engine_start(engine);
		if(!transfer_started){
			pr_err("Failed to start dma engine\n");
			goto shutdown;
		}
		dbg_tfr("transfer=0x%p started %s engine with transfer 0x%p.\n", transfer, engine->name, transfer_started);
	} else {
		dbg_tfr("transfer=0x%p queued, with %s engine running.\n", transfer, engine->name);
	}

shutdown:
	return rv;
}

ssize_t xdma_xfer_submit(void *dev_hndl, int channel, bool write, u64 ep_addr, struct sg_table *sgt, bool dma_mapped, int timeout_ms)
{
	struct xdma_dev *xdev = (struct xdma_dev *) dev_hndl;
	struct xdma_engine *engine;
	int rv = 0, tfer_idx = 0, i;
	ssize_t done = 0;
	struct scatterlist *sg = sgt->sgl;
	int nents;
	enum dma_data_direction dir = write ? DMA_TO_DEVICE : DMA_FROM_DEVICE;
	struct xdma_request_cb *req = NULL;

	if(!dev_hndl)
		return -EINVAL;

	if(write == 1) {
		if(channel >= xdev->h2c_channel_max){
			pr_err("H2C channel %d >= %d.\n", channel, xdev->h2c_channel_max);
			return -EINVAL;
		}
		engine = &xdev->engine_h2c[channel];
	} else if ( write == 0 ) {
		if(channel >= xdev->c2h_channel_max){
			pr_err("H2C channel %d >= %d.\n", channel, xdev->c2h_channel_max);
			return -EINVAL;
		}
		engine = &xdev->engine_c2h[channel];
	}

	if(!engine){
		pr_err("dma engine NULL\n");
		return -EINVAL;
	}


	printk("ENGINE DESC BUS is 0x%08x\n", engine->desc_bus);

	if(engine->magic != MAGIC_ENGINE){
		pr_err("%s has invalid magic number %lx\n", engine->name, engine->magic);
		return -EINVAL;
	}

	xdev = engine->xdev;

	if(engine->dir != dir) {
		pr_info("0x%p, %s, %d, W %d, 0x%x/0x%x mismatch.\n", engine, engine->name, channel, write, engine->dir, dir);
		return -EINVAL;
	}

	if(!dma_mapped) {
		nents = dma_map_sg(&xdev->pdev->dev, sg, sgt->orig_nents, dir);
		if (!nents) {
			pr_info("map sgl failed, sgt 0x%p.\n", sgt);
			return -EIO;
		}
		sgt->nents = nents;
	} else {
		if (!sgt->nents) {
			pr_err("sg table has invalid number of entries 0x%p.\n", sgt);
			return -EIO;
		}
	}

	req = xdma_init_request(sgt, ep_addr);
	if (!req) {
		rv = -ENOMEM;
		goto unmap_sgl;
	}

	dbg_tfr("%s, len %u sg cnt %u.\n", engine->name, req->total_len, req->sw_desc_cnt);

	sg = sgt->sgl;
	nents = req->sw_desc_cnt;

	while(nents) {
		unsigned long flags;
		struct xdma_transfer *xfer;

		rv = transfer_init(engine, req, &req->tfer[0]);
		if(rv < 0) {
			goto unmap_sgl;
		}	
		xfer = &req->tfer[0];

		if(!dma_mapped)
			xfer->flags = XFER_FLAG_NEED_UNMAP;

		nents -= xfer->desc_num;
		if(!nents) {
			xfer->last_in_request = 1;
			xfer->sgt = sgt;
		}

		dbg_tfr("xfer, %u, ep 0x%llx, done %lu, sg %u/%u.\n", xfer->len, req->ep_addr, done, req->sw_desc_idx, req->sw_desc_cnt);

	    rv = transfer_queue(engine, xfer);
	    if(rv < 0){
	    	pr_info("unable to submit %s, %d.\n", engine->name, rv);
	    	goto unmap_sgl;
	    }

	    printk("State is %d\n", xfer->state);
	    switch(xfer->state) {
	    case TRANSFER_STATE_COMPLETED:

	    	rv = 0;
	    	dbg_tfr("transfer %p, %u, ep 0x%llx compl, +%lu.\n", xfer, xfer->len, req->ep_addr - xfer->len, done);
	    	done += xfer->len;
	    	break;

	    case TRANSFER_STATE_FAILED:

	    	pr_info("xfer 0x%p,%u, failed, ep 0x%llx.\n", xfer, xfer->len, req->ep_addr - xfer->len);
			rv = -EIO;
			break;

		default:
			pr_info("xfer 0x%p, %u, s 0x%x timed out, ep 0x%llx.\n", xfer, xfer->len, xfer->state, req->ep_addr);
			rv = engine_status_read(engine, 0, 1);
			if(rv < 0) {
				pr_err("Failed to read engine status \n");
			} else if (rv == 0) {
				rv = transfer_abort(engine, xfer);
				if(rv < 0) {
					pr_err("Failed to stop transfer\n");
				} else if(rv == 0) {
					rv = xdma_engine_stop(engine);
					if(rv < 0)
						pr_err("Failed to stop engine\n");
				}
			}
			rv = -ERESTARTSYS;
			break;

	    }

	    engine->desc_used -= xfer->desc_num;

	    transfer_destroy(xdev, xfer);

	    tfer_idx++;

	    if(rv < 0)
	    	goto unmap_sgl;

	}

unmap_sgl:
	if(!dma_mapped && sgt->nents) {
		dma_unmap_sg(&xdev->pdev->dev, sgt->sgl, sgt->orig_nents, dir);
		sgt->nents = 0;
	}

	if(req)
		xdma_request_free(req);

	return done ? done : rv;

}

/* funtions for file operations */

/* CTRL BAR */

int char_open(struct inode *inode, struct file *file)
{
	struct xdma_cdev *xcdev;

	xcdev = container_of(inode->i_cdev, struct xdma_cdev, cdev);
	if(xcdev->magic != MAGIC_CHAR) {
		pr_err("xcdev 0x%p inode 0x%lx magic mismatch 0x%lx\n", xcdev, inode->i_ino, xcdev->magic);
		return -EINVAL;
	}	

	file->private_data = xcdev;

	return 0;
}

int char_close(struct inode *inode, struct file *file)
{
	struct xdma_dev *xdev;
	struct xdma_cdev *xcdev = (struct xdma_cdev *) file->private_data;

	if(!xcdev) {
		pr_err("char device with inode 0x%lx xcdev NULL\n", inode->i_ino);
		return -EINVAL;
	}

	if(xcdev->magic != MAGIC_CHAR) {
		pr_err("xcdev 0x%p magic mismatch 0x%lx\n", xcdev, xcdev->magic);
		return -EINVAL;
	}

	xdev = xcdev->xdev;
	if (!xdev) {
		pr_err("char device with inode 0x%lx xdev NULL\n",
			inode->i_ino);
		return -EINVAL;
	}

	if (xdev->magic != MAGIC_DEVICE) {
		pr_err("xdev 0x%p magic mismatch 0x%lx\n", xdev, xdev->magic);
		return -EINVAL;
	}

	return 0;
}

ssize_t char_ctrl_read(struct file *fp, char __user *buf, size_t count, loff_t *pos)
{
	struct xdma_cdev *xcdev = (struct xdma_cdev *) fp->private_data;
	struct xdma_dev *xdev;
	void __iomem *reg;
	u32 w;
	int rv;

	xdev = xcdev->xdev;

	if(*pos & 3)
		return -EPROTO;

	reg = xdev->bar[xcdev->bar] + *pos;
	w = ioread32(reg);
	rv = copy_to_user(buf, &w, 4);
	printk("Read reg is 0x%08x \n", w);
	if(rv)
		dbg_sg("Copy to userspace failed but continuing\n");
	*pos += 4;
	return 4;
}

ssize_t char_ctrl_write(struct file *file, const char __user *buf, size_t count, loff_t *pos)
{
	struct xdma_cdev *xcdev = (struct xdma_cdev *)file->private_data;
	struct xdma_dev *xdev;
	void __iomem *reg;
	u32 w;
	int rv;

	xdev = xcdev->xdev;

	if (*pos & 3)
		return -EPROTO;

	reg = xdev->bar[xcdev->bar] + *pos;
	rv = copy_from_user(&w, buf, 4);
	if (rv)
		pr_info("copy from user failed %d/4, but continuing.\n", rv);

	iowrite32(w, reg);
	*pos += 4;
	return 4;


}

/* SGDMA */

int char_sgdma_open(struct inode *inode, struct file *file)
{
	struct xdma_cdev *xcdev;
	struct xdma_engine *engine;

	printk("SGDMA device opened\n");
	char_open(inode, file);

	xcdev = (struct xdma_cdev *) file->private_data;
	engine = xcdev->engine;

	return 0;
}

int char_sgdma_close(struct inode *inode, struct file *file)
{
	struct xdma_cdev *xcdev = (struct xdma_cdev *)file->private_data;
	struct xdma_engine *engine;
	int rv;

	engine = xcdev->engine;
	
	return 0;
}

ssize_t char_sgdma_read_write(struct file *file, const char __user *buf, size_t count, loff_t *pos, bool write)
{
	resource_size_t bar_start;
	resource_size_t bar_len;
	resource_size_t map_len;
	int rv;
	ssize_t res = 0;
	struct xdma_cdev *xcdev = (struct xdma_cdev *) file->private_data;
	struct xdma_dev *xdev = xcdev->xdev;
	struct pci_dev *pdev_sgdma = xdev->pdev;
	struct xdma_engine *engine;
	struct xdma_io_cb cb;
	struct engine_regs* io_regs = kmalloc(sizeof(struct engine_regs), GFP_KERNEL);
	dma_addr_t resource_bus_addr;
	dma_addr_t desc_bus_addr = 0;
	dma_addr_t bus_bar_1 = 0;
	dma_addr_t buffer_bus_addr = 0;
	struct xdma_desc *x_desc = dma_alloc_coherent(&pdev_sgdma->dev, sizeof(struct xdma_desc), &desc_bus_addr, GFP_KERNEL | GFP_USER);
	printk("DESCRIPTOR BUFFER BUS 0x%08x VIRT ADR 0x%p\n", desc_bus_addr, x_desc);
	void __iomem *user_buf = kmalloc(PAGE_SIZE, GFP_KERNEL | GFP_USER);
	void __iomem *ctrl_bar = NULL;
	void __iomem *user_buf_char = dma_alloc_coherent(&pdev_sgdma->dev, PAGE_SIZE, &buffer_bus_addr, GFP_KERNEL | GFP_USER);

	memset(x_desc, 0, sizeof(struct xdma_desc));
	// memset(io_regs, 0, sizeof(struct engine_regs));

	x_desc->control = cpu_to_le32(0xAD4B0002);
	// x_desc->control = cpu_to_le32(0xAD4B0000);
	x_desc->bytes = cpu_to_le32(4096);
	// engine = xcdev->engine;

	// if ((write && engine->dir != DMA_TO_DEVICE) || (!write && engine->dir != DMA_FROM_DEVICE)) {
	// 	pr_err("r/w mismatch. W %d, dir %d.\n", write, engine->dir);
	// 	return -EINVAL;
	// }

	// printk("CHAR SGDMA funciton executing \n");

	// memset(&cb, 0, sizeof(struct xdma_io_cb));
	// cb.buf = (char __user *) buf;
	// cb.len = count;
	// cb.ep_addr = (u64)*pos;
	// cb.write = write;

	// rv = char_sgdma_map_user_buf_to_sgl(&cb, write);
	// if(rv < 0)
	// 	return rv;

	// res = xdma_xfer_submit(xdev, engine->channel, write, *pos, &cb.sgt, 0, write ? h2c_timeout * 1000 : c2h_timeout * 1000);

	bar_start = pci_resource_start(xdev->pdev, 0);
	bus_bar_1 = pci_resource_start(xdev->pdev, 1);
	bar_len = pci_resource_len(xdev->pdev, 0);

	ctrl_bar = pci_iomap(pdev_sgdma, 0, bar_len);

	iowrite32(cpu_to_le32(0x00000003), ctrl_bar + 0x0090);
	iowrite32(cpu_to_le32(0x00000003), ctrl_bar + 0x1090);
	iowrite32(cpu_to_le32(0x08FFFE06), ctrl_bar + 0x0004);
	iowrite32(cpu_to_le32(0x08FFFE06), ctrl_bar + 0x1004);
	iowrite32(cpu_to_le32(0x00000003), ctrl_bar + 0x2010);
	printk("-------------\n");
	printk("-------------\n");
	printk("-------------\n");



	printk("Control register before start 1 is 0x%08x\n", ioread32(ctrl_bar + 0x0004));
	printk("H2C Completed descriptors before start is %08x\n", ioread32(ctrl_bar + 0x0048));
	printk("H2C Channel status before start is %08x\n", ioread32(ctrl_bar + 0x0040));
	printk("C2H Completed descriptors before start is %08x\n", ioread32(ctrl_bar + 0x1048));
	printk("C2H Channel status before start is %08x\n", ioread32(ctrl_bar + 0x1040));
	iowrite32(cpu_to_le32(0x01), ctrl_bar + 0x000C); // stop engine (W1C register)
	iowrite32(cpu_to_le32(0x01), ctrl_bar + 0x100C); // stop engine (W1C register)

	printk("Control register before start 2 is 0x%08x\n", ioread32(ctrl_bar + 0x0004));

	x_desc->next_lo = 0x00000000;
	x_desc->next_hi = 0x00000000;

	if(write == 1) {
	// 	//for write
		printk("H2C write\n");
		copy_from_user(user_buf_char, buf, PAGE_SIZE);
		x_desc->dst_addr_lo = cpu_to_le32(0x00000000);
		x_desc->dst_addr_hi = cpu_to_le32(0x00000000);
		x_desc->src_addr_lo = cpu_to_le32(PCI_DMA_L(buffer_bus_addr));
		x_desc->src_addr_hi = cpu_to_le32(PCI_DMA_H(buffer_bus_addr));
		iowrite32(cpu_to_le32(PCI_DMA_L(desc_bus_addr)), ctrl_bar + 0x4080);
		iowrite32(cpu_to_le32(PCI_DMA_H(desc_bus_addr)), ctrl_bar + 0x4084);
		iowrite32(cpu_to_le32(0x00000000), ctrl_bar + 0x4088);
		iowrite32(cpu_to_le32(0x01), ctrl_bar + 0x0008); // start engine (W1S register)
	} else {
		printk("C2H read\n");
		x_desc->src_addr_lo = cpu_to_le32(0x00000000);
		x_desc->src_addr_hi = cpu_to_le32(0x00000000);
		x_desc->dst_addr_lo = cpu_to_le32(PCI_DMA_L(buffer_bus_addr));
		x_desc->dst_addr_hi = cpu_to_le32(PCI_DMA_H(buffer_bus_addr));
		iowrite32(cpu_to_le32(PCI_DMA_L(desc_bus_addr)), ctrl_bar + 0x5080);
		iowrite32(cpu_to_le32(PCI_DMA_H(desc_bus_addr)), ctrl_bar + 0x5084);
		iowrite32(cpu_to_le32(0x00000000), ctrl_bar + 0x5088);		
		iowrite32(cpu_to_le32(0x01), ctrl_bar + 0x1008); // start engine (W1S register)	
	}



	printk("-----------------------\n");
	printk("-----------------------\n");
	printk("-----------------------\n");
	printk("-----------------------\n");

	printk("Control register after start 1 is 0x%08x\n", ioread32(ctrl_bar + 0x0004));
	printk("H2C Completed descriptors after start is %08x\n", ioread32(ctrl_bar + 0x0048));
	printk("H2C Channel status after start is %08x\n", ioread32(ctrl_bar + 0x0040));
	printk("C2H Completed descriptors after start is %08x\n", ioread32(ctrl_bar + 0x1048));
	printk("C2H Channel status after start is %08x\n", ioread32(ctrl_bar + 0x1040));

	if(write == 1) {
		printk("H2C write done\n");
		iowrite32(cpu_to_le32(0x01), ctrl_bar + 0x000C); // stop engine (W1C register)
		copy_from_user(user_buf_char, buf, PAGE_SIZE);
		printk("Data write is %s\n", user_buf_char);
		printk("BUFFER write virt addres is 0x%p bus addr is 0x%08x\n", user_buf_char, buffer_bus_addr);
		rv = PAGE_SIZE;
	} else {
		printk("C2H read done\n");
		iowrite32(cpu_to_le32(0x01), ctrl_bar + 0x100C); // stop engine (W1C register)
		copy_to_user(buf, user_buf_char, PAGE_SIZE);
		printk("Data read is %s\n", user_buf_char);
		printk("BUFFER read virt addres is 0x%p bus addr is 0x%08x\n", user_buf_char, buffer_bus_addr);
		rv = count;
		(*pos) += count;
	}
	printk("-----------------------------\n");
	printk("-----------------------------\n");
	printk("-----------------------------\n");
	printk("-----------------------------\n");
	printk("-----------------------------\n");

	printk("Control register after start 1 is 0x%08x\n", ioread32(ctrl_bar + 0x0004));
	printk("H2C Completed descriptors LAST is %08x\n", ioread32(ctrl_bar + 0x0048));
	ioread32(ctrl_bar + 0x0044);
	printk("H2C Channel status LAST is %08x\n", ioread32(ctrl_bar + 0x0040));
	printk("C2H Completed descriptors LAST is %08x\n", ioread32(ctrl_bar + 0x1048));
	printk("C2H Channel status LAST is %08x\n", ioread32(ctrl_bar + 0x1040));
	ioread32(ctrl_bar + 0x1044);


	// Reset all registers
	iowrite32(cpu_to_le32(0x01), ctrl_bar + 0x000C); // stop engine (W1C register)
	iowrite32(cpu_to_le32(0x01), ctrl_bar + 0x100C); // stop engine (W1C register)

	dma_free_coherent(&pdev_sgdma->dev, PAGE_SIZE, x_desc, desc_bus_addr);
	dma_free_coherent(&pdev_sgdma->dev, PAGE_SIZE, user_buf_char, buffer_bus_addr);
	kfree(user_buf);
	return rv;

}

ssize_t char_sgdma_write(struct file *file, const char __user *buf, size_t count, loff_t *pos)
{
	return char_sgdma_read_write(file, buf, count, pos, 1);
}

ssize_t char_sgdma_read(struct file *file, char __user *buf, size_t count, loff_t *pos)
{
	return char_sgdma_read_write(file, buf, count, pos, 0);
}

/* User functions */

int xdma_cdev_init(void)
{
	g_xdma_class = class_create(XDMA_NODE_NAME);

	if(IS_ERR(g_xdma_class)) {
		dbg_init(XDMA_NODE_NAME ": failed to create class");
		return -EINVAL;	
	}
	return 0;
} 

void xdma_cdev_cleanup(void)
{
	if(g_xdma_class)
		class_destroy(g_xdma_class);
}

void xpdev_destroy_interfaces(struct xdma_pci_dev *xpdev)
{
	int i = 0;
	int rv;

	if(xpdev_flag_test(xpdev, XDF_CDEV_SG)){
		for(i = 0; i < xpdev->h2c_channel_max; i++) {
			rv = destroy_xcdev(&xpdev->sgdma_h2c_cdev[i]);
			if(rv < 0)
				pr_err("Failed to destroy h2c device xcdev %d error : 0x%x\n", i, rv);
		}
		for(i = 0; i < xpdev->c2h_channel_max; i++) {
			rv = destroy_xcdev(&xpdev->sgdma_c2h_cdev[i]);
			if(rv < 0)
				pr_err("Failed to destroy c2h device xcdev %d error : 0x%x\n", i, rv);
		}

	}

	if (xpdev_flag_test(xpdev, XDF_CDEV_CTRL)) {
		rv = destroy_xcdev(&xpdev->ctrl_cdev);
		if (rv < 0)
			pr_err("Failed to destroy user cdev %d error 0x%x\n", i, rv);
	}

	if(xpdev->major)
		unregister_chrdev_region(MKDEV(xpdev->major, XDMA_MINOR_BASE), XDMA_MINOR_COUNT);
}

void cdev_sgdma_init(struct xdma_cdev *xcdev)
{
	cdev_init(&xcdev->cdev, &sgdma_fops);
}

void cdev_ctrl_init(struct xdma_cdev *xcdev)
{
	cdev_init(&xcdev->cdev, &ctrl_fops);
}

static int create_sys_device(struct xdma_cdev *xcdev, enum cdev_type type)
{
	struct xdma_dev *xdev = xcdev->xdev;
	struct xdma_engine *engine = xcdev->engine;
	int last_param = engine ? engine->channel : 0;

	xcdev->sys_device = device_create(g_xdma_class, &xdev->pdev->dev, xcdev->cdevno, NULL, devnode_names[type], xdev->idx, last_param);

	if(!xcdev->sys_device) {
		pr_err("device create(%s) failed \n", devnode_names[type]);
		return -1;
	}

	return 0;
}

static int destroy_xcdev(struct xdma_cdev *cdev)
{
	if(!cdev) {
		pr_warn("cdev NULL.\n");
		return -EINVAL;
	}
	if (cdev->magic != MAGIC_CHAR) {
		pr_warn("cdev 0x%p magic mismatch 0x%lx\n", cdev, cdev->magic);
		return -EINVAL;
	}

	if (!cdev->xdev) {
		pr_err("xdev NULL\n");
		return -EINVAL;
	}

	if (!g_xdma_class) {
		pr_err("g_xdma_class NULL\n");
		return -EINVAL;
	}

	if (!cdev->sys_device) {
		pr_err("cdev sys_device NULL\n");
		return -EINVAL;
	}

	if(cdev->sys_device)
		device_destroy(g_xdma_class, cdev->cdevno);

	cdev_del(&cdev->cdev);

	return 0;
}

static int create_xcdev(struct xdma_pci_dev *xpdev, struct xdma_cdev *xcdev, int bar, struct xdma_engine *engine, enum cdev_type type)
{
	int rv;
	int minor;
	struct xdma_dev *xdev = xpdev->xdev;
	dev_t dev;

	rv = alloc_chrdev_region(&dev, XDMA_MINOR_BASE, XDMA_MINOR_COUNT, XDMA_NODE_NAME);
	xpdev->major = MAJOR(dev);

	xcdev->magic = MAGIC_CHAR;
	xcdev->cdev.owner = THIS_MODULE;
	xcdev->xpdev = xpdev;
	xcdev->xdev = xdev;
	xcdev->engine = engine;
	xcdev->bar = bar;

	switch(type) {
	case CHAR_USER:
	case CHAR_CTRL:
		minor = type;
		cdev_ctrl_init(xcdev);
		break;
	case CHAR_XDMA_H2C:
		minor = 32 + engine->channel;
		cdev_sgdma_init(xcdev);
		break;
	case CHAR_XDMA_C2H:
		minor = 36 + engine->channel;
		cdev_sgdma_init(xcdev);
		break;
	default:
		pr_info("type 0x%x NOT supported.\n", type);
		return -EINVAL;
	}
	xcdev->cdevno = MKDEV(xpdev->major, minor);
	rv = cdev_add(&xcdev->cdev, xcdev->cdevno, 1);
	if(rv < 0) {
		pr_err("cdev_add failed %d, type 0x%x. \n", rv, type);
		goto unregister_region;
	}

	dbg_init("xcdev 0x%p, %u:%u, type 0x%x.\n", xcdev, xpdev->major, minor, type);

	if(g_xdma_class) {
		rv = create_sys_device(xcdev, type);
		if(rv < 0)
			goto del_cdev;
	}

	return 0;

	del_cdev:
		cdev_del(&xcdev->cdev);
	unregister_region:
		unregister_chrdev_region(xcdev->cdevno, XDMA_MINOR_COUNT);
		return rv;
}


static inline void xpdev_flag_set(struct xdma_pci_dev *xpdev, enum xpdev_flags_bits fbit)
{
	xpdev->flags |= 1 << fbit;
}

static inline int xpdev_flag_test(struct xdma_pci_dev *xpdev, enum xpdev_flags_bits fbit)
{
	return xpdev->flags & (1 << fbit);
}

int xpdev_create_interfaces(struct xdma_pci_dev *xpdev)
{
	struct xdma_dev *xdev = xpdev->xdev;
	struct xdma_engine *engine;
	int i;
	int rv = 0;

	/* initialize control character device */
	rv = create_xcdev(xpdev, &xpdev->ctrl_cdev, xdev->config_bar_idx, NULL, CHAR_CTRL);
	if(rv < 0) {
		pr_err("create xdma chardev failed \n");
		goto fail;
	}
	xpdev_flag_set(xpdev, XDF_CDEV_CTRL);

	for(i = 0; i < xpdev->h2c_channel_max; i++) {
		engine = &xdev->engine_h2c[i];

		if(engine->magic != MAGIC_ENGINE)
			continue;


		rv = create_xcdev(xpdev, &xpdev->sgdma_h2c_cdev[i], i, engine, CHAR_XDMA_H2C);
		if(rv < 0) {
			pr_err("create char h2c %d failed, %d.\n", i, rv);
			goto fail;
		}
	}

	for(i = 0; i < xpdev->c2h_channel_max; i++) {
		engine = &xdev->engine_c2h[i];

		if(engine->magic != MAGIC_ENGINE)
			continue;

		rv = create_xcdev(xpdev, &xpdev->sgdma_c2h_cdev[i], i, engine, CHAR_XDMA_C2H);
		if(rv < 0) {
			pr_err("create char c2h %d failed, %d.\n", i, rv);
			goto fail;
		}
	}
	xpdev_flag_set(xpdev, XDF_CDEV_SG);

	return 0;

	fail:
		rv = -1;
		xpdev_destroy_interfaces(xpdev);
		return rv;
}