#ifndef __XDMA_CDEV_H
#define __XDMA_CDEV_H

#define XDMA_NODE_NAME	"xdma"
#define XDMA_MINOR_BASE (0)
#define XDMA_MINOR_COUNT (255)

struct const struct file_operations ctrl_fops = {
	.owner = THIS_MODULE,
	.open = char_open,
	.release = char_close,
	.read = char_ctrl_read,
	.write = char_ctrl_write,
};

static const struct file_operations sgdma_fops = {
	.owner = THIS_MODULE,
	.open = char_sgmda_open,
	.release = char_sgdma_close,
	.write = char_sgdma_write,
	.read = char_sgdma_read,
};

enum cdev_type {
	CHAR_USER,
	CHAR_CTRL,
	CHAR_XVC,
	CHAR_EVENTS,
	CHAR_XDMA_H2C,
	CHAR_XDMA_C2H,
	CHAR_BYPASS_H2C,
	CHAR_BYPASS_C2H,
	CHAR_BYPASS,
};

static struct class *g_xdma_class;

void xdma_cdev_cleanup(void);
int xdma_cdev_init(void);
int xpdev_create_interfaces(struct xdma_pci_dev *xpdev);
static int config_kobject(struct xdma_cdev *xcdev, enum cdev_type type);
void cdev_ctrl_init(struct xdma_cdev *xcdev);
void cdev_sgdma_init(struct xdma_cdev *xcdev);
static int create_xcdev(struct xdma_pci_dev *xpdev, struct xdma_cdev *xcdev, int bar, struct xdma_engine *engine, enum cdev_type type)
void xpdev_destroy_interfaces(struct xdma_pci_dev *xpdev);

#endif