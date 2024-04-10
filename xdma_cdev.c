#include "xdma_cdev.h"
#include "xdma_lib.h"

unsigned int h2c_timeout = 10;
module_param(h2c_timeout, uint, 0644);
MODULE_PARM_DESC(h2c_timeout, "H2C sgdma timeout in seconds, default is 10 sec.");

unsigned int c2h_timeout = 10;
module_param(c2h_timeout, uint, 0644);
MODULE_PARM_DESC(c2h_timeout, "C2H sgdma timeout in seconds, default is 10 sec.");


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


/* funtions for file operations */

/* CTRL BAR */

int char_open(struct inode *inode, struct file *file)
{
	struct xdma_cdev *xcdev;

	xcdev = container_of(inode->i_cdev, struct xdma_cdev, cdev);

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

	xdev = xcdev->xdev;
	if (!xdev) {
		pr_err("char device with inode 0x%lx xdev NULL\n", inode->i_ino);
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
	char_open(inode, file);
	xcdev = (struct xdma_cdev *) file->private_data;

	return 0;
}

int char_sgdma_close(struct inode *inode, struct file *file)
{
	return 0;
}

ssize_t char_sgdma_read_write(struct file *file, const char __user *buf, size_t count, loff_t *pos, bool write)
{
	int rv;
	struct xdma_cdev *xcdev = (struct xdma_cdev *) file->private_data;
	struct xdma_dev *xdev = xcdev->xdev;
	struct pci_dev *pdev_sgdma = xdev->pdev;
	dma_addr_t desc_bus_addr = 0;
	dma_addr_t buffer_bus_addr = 0;
	struct xdma_desc *x_desc = dma_alloc_coherent(&pdev_sgdma->dev, sizeof(struct xdma_desc), &desc_bus_addr, GFP_KERNEL | GFP_USER);
	void __iomem *user_buf_char = dma_alloc_coherent(&pdev_sgdma->dev, PAGE_SIZE, &buffer_bus_addr, GFP_KERNEL | GFP_USER);
	void __iomem *ctrl_bar = pci_iomap(pdev_sgdma, 0, pci_resource_len(pdev_sgdma, 0));
	memset(x_desc, 0, sizeof(struct xdma_desc));

	x_desc->control = cpu_to_le32(0xAD4B0002);
	x_desc->bytes = cpu_to_le32(4096);
	x_desc->next_lo = 0x00000000;
	x_desc->next_hi = 0x00000000;

	/* Setting up interrupts */
	iowrite32(cpu_to_le32(0x00000006), ctrl_bar + H2C_CHANNEL_REG + 0x0090);
	iowrite32(cpu_to_le32(0x00000006), ctrl_bar + C2H_CHANNEL_REG + 0x0090);
	iowrite32(cpu_to_le32(0xFFFFFFFF), ctrl_bar + IRQ_BLOCK_REG + 0x0010);
	iowrite32(cpu_to_le32(0xFFFFFFFF), ctrl_bar + IRQ_BLOCK_REG + 0x0004);
	iowrite32(cpu_to_le32(0x08FFFE06), ctrl_bar + H2C_CHANNEL_REG + 0x0004);
	iowrite32(cpu_to_le32(0x08FFFE06), ctrl_bar + C2H_CHANNEL_REG + 0x0004);

	if(write == 1) {
		copy_from_user(user_buf_char, buf, PAGE_SIZE);
		x_desc->dst_addr_lo = cpu_to_le32(0x00000000);
		x_desc->dst_addr_hi = cpu_to_le32(0x00000000);
		x_desc->src_addr_lo = cpu_to_le32(PCI_DMA_L(buffer_bus_addr));
		x_desc->src_addr_hi = cpu_to_le32(PCI_DMA_H(buffer_bus_addr));
		iowrite32(cpu_to_le32(PCI_DMA_L(desc_bus_addr)), ctrl_bar + H2C_SGDMA_REG + 0x0080);
		iowrite32(cpu_to_le32(PCI_DMA_H(desc_bus_addr)), ctrl_bar + H2C_SGDMA_REG + 0x0084);
		iowrite32(cpu_to_le32(0x00000000), ctrl_bar + H2C_SGDMA_REG + 0x0088);
		iowrite32(cpu_to_le32(0x00000001), ctrl_bar + H2C_CHANNEL_REG + 0x0008); // start engine (W1S register)
		while(ioread32(ctrl_bar + H2C_CHANNEL_REG + 0x0048) == 0x00000000); // wait for descriptor list compeleted
	} else {
		x_desc->src_addr_lo = cpu_to_le32(0x00000000);
		x_desc->src_addr_hi = cpu_to_le32(0x00000000);
		x_desc->dst_addr_lo = cpu_to_le32(PCI_DMA_L(buffer_bus_addr));
		x_desc->dst_addr_hi = cpu_to_le32(PCI_DMA_H(buffer_bus_addr));
		iowrite32(cpu_to_le32(PCI_DMA_L(desc_bus_addr)), ctrl_bar + C2H_SGDMA_REG + 0x0080);
		iowrite32(cpu_to_le32(PCI_DMA_H(desc_bus_addr)), ctrl_bar + C2H_SGDMA_REG + 0x0084);
		iowrite32(cpu_to_le32(0x00000000), ctrl_bar + C2H_SGDMA_REG + 0x0088);		
		iowrite32(cpu_to_le32(0x00000001), ctrl_bar + C2H_CHANNEL_REG + 0x0008); // start engine (W1S register)	
		while(ioread32(ctrl_bar + C2H_CHANNEL_REG + 0x0048) == 0x00000000); // wait for descriptor list compeleted
	}


	if(write == 1) {
		copy_from_user(user_buf_char, buf, PAGE_SIZE);
		rv = PAGE_SIZE;
	} else {
		copy_to_user(buf, user_buf_char, PAGE_SIZE);
		rv = count;
		(*pos) += count;
	}

	dma_free_coherent(&pdev_sgdma->dev, PAGE_SIZE, x_desc, desc_bus_addr);
	dma_free_coherent(&pdev_sgdma->dev, PAGE_SIZE, user_buf_char, buffer_bus_addr);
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

void xdev_destroy_interfaces(struct xdma_dev *xdev)
{
	int i = 0;
	int rv;

	if(xdev_flag_test(xdev, XDF_CDEV_SG)){
		for(i = 0; i < XDMA_CHANNEL_NUM_MAX; i++) {
			rv = destroy_xcdev(&xdev->sgdma_h2c_cdev[i]);
			if(rv < 0)
				pr_err("Failed to destroy h2c device xcdev %d error : 0x%x\n", i, rv);
		}
		for(i = 0; i < XDMA_CHANNEL_NUM_MAX; i++) {
			rv = destroy_xcdev(&xdev->sgdma_c2h_cdev[i]);
			if(rv < 0)
				pr_err("Failed to destroy c2h device xcdev %d error : 0x%x\n", i, rv);
		}

	}

	if (xdev_flag_test(xdev, XDF_CDEV_CTRL)) {
		rv = destroy_xcdev(&xdev->ctrl_cdev);
		if (rv < 0)
			pr_err("Failed to destroy user cdev %d error 0x%x\n", i, rv);
	}

	if(xdev->major)
		unregister_chrdev_region(MKDEV(xdev->major, XDMA_MINOR_BASE), XDMA_MINOR_COUNT);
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

	xcdev->sys_device = device_create(g_xdma_class, &xdev->pdev->dev, xcdev->cdevno, NULL, devnode_names[type], xdev->idx, 0);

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

static int create_xcdev(struct xdma_dev *xdev, struct xdma_cdev *xcdev, int bar, enum cdev_type type)
{
	int rv;
	int minor;
	dev_t dev;

	rv = alloc_chrdev_region(&dev, XDMA_MINOR_BASE, XDMA_MINOR_COUNT, XDMA_NODE_NAME);
	minor = MINOR(dev);

	xdev->major = MAJOR(dev);
	xcdev->cdev.owner = THIS_MODULE;
	xcdev->xdev = xdev;
	xcdev->bar = bar;

	switch(type) {
	case CHAR_USER:
	case CHAR_CTRL:
		cdev_ctrl_init(xcdev);
		break;
	case CHAR_XDMA_H2C:
		cdev_sgdma_init(xcdev);
		break;
	case CHAR_XDMA_C2H:
		cdev_sgdma_init(xcdev);
		break;
	default:
		pr_info("type 0x%x NOT supported.\n", type);
		return -EINVAL;
	}

	xcdev->cdevno = MKDEV(xdev->major, minor);
	rv = cdev_add(&xcdev->cdev, xcdev->cdevno, 1);
	if(rv < 0) {
		pr_err("cdev_add failed %d, type 0x%x. \n", rv, type);
		goto unregister_region;
	}

	dbg_init("xcdev 0x%p, %u:%u, type 0x%x.\n", xcdev, xdev->major, minor, type);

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


static inline void xdev_flag_set(struct xdma_dev *xdev, enum xdev_flags_bits fbit)
{
	xdev->flags |= 1 << fbit;
}

static inline int xdev_flag_test(struct xdma_dev *xdev, enum xdev_flags_bits fbit)
{
	return xdev->flags & (1 << fbit);
}

int xdma_create_interfaces(struct xdma_dev *xdev)
{
	int i;
	int rv = 0;

	/* initialize control character device */
	rv = create_xcdev(xdev, &xdev->ctrl_cdev, xdev->config_bar_idx, CHAR_CTRL);
	if(rv < 0) {
		pr_err("create xdma chardev failed \n");
		goto fail;
	}
	xdev_flag_set(xdev, XDF_CDEV_CTRL);

	for(i = 0; i < XDMA_CHANNEL_NUM_MAX; i++) {

		rv = create_xcdev(xdev, &xdev->sgdma_h2c_cdev[i], i, CHAR_XDMA_H2C);
		if(rv < 0) {
			pr_err("create char h2c %d failed, %d.\n", i, rv);
			goto fail;
		}
	}

	for(i = 0; i < XDMA_CHANNEL_NUM_MAX; i++) {

		rv = create_xcdev(xdev, &xdev->sgdma_c2h_cdev[i], i, CHAR_XDMA_C2H);
		if(rv < 0) {
			pr_err("create char c2h %d failed, %d.\n", i, rv);
			goto fail;
		}
	}
	xdev_flag_set(xdev, XDF_CDEV_SG);

	return 0;

	fail:
		rv = -1;
		xdev_destroy_interfaces(xdev);
		return rv;
}