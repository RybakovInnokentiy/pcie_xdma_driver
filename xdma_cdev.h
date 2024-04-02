#ifndef __XDMA_CDEV_H
#define __XDMA_CDEV_H

#define XDMA_NODE_NAME	"xdma"
#define XDMA_MINOR_BASE (0)
#define XDMA_MINOR_COUNT (255)


/* For SGDMA file operations */
static int char_sgdma_open(struct inode *inode, struct file *file);
static int char_sgdma_close(struct inode *inode, struct file *file);
static ssize_t char_sgdma_write(struct file *file, const char __user *buf, size_t count, loff_t *pos);
static ssize_t char_sgdma_read(struct file *file, char __user *buf, size_t count, loff_t *pos);
static ssize_t char_sgdma_read_write(struct file *file, const char __user *buf, size_t count, loff_t *pos, bool write);

/* For CTRL file operations */
int char_open(struct inode *inode, struct file *file);
int char_close(struct inode *inode, struct file *file);
static ssize_t char_ctrl_read(struct file *fp, char __user *buf, size_t count, loff_t *pos);
static ssize_t char_ctrl_write(struct file *file, const char __user *buf, size_t count, loff_t *pos);


static const struct file_operations ctrl_fops = {
	.owner = THIS_MODULE,
	.open = char_open,
	.release = char_close,
	.read = char_ctrl_read,
	.write = char_ctrl_write,
};

static const struct file_operations sgdma_fops = {
	.owner = THIS_MODULE,
	.open = char_sgdma_open,
	.release = char_sgdma_close,
	.write = char_sgdma_write,
	.read = char_sgdma_read,
};

enum xpdev_flags_bits {
	XDF_CDEV_USER,
	XDF_CDEV_CTRL,
	XDF_CDEV_XVC,
	XDF_CDEV_EVENT,
	XDF_CDEV_SG,
	XDF_CDEV_BYPASS,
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

static const char * const devnode_names[] = {
	XDMA_NODE_NAME "%d_user",
	XDMA_NODE_NAME "%d_control",
	XDMA_NODE_NAME "%d_xvc",
	XDMA_NODE_NAME "%d_events_%d",
	XDMA_NODE_NAME "%d_h2c_%d",
	XDMA_NODE_NAME "%d_c2h_%d",
	XDMA_NODE_NAME "%d_bypass_h2c_%d",
	XDMA_NODE_NAME "%d_bypass_c2h_%d",
	XDMA_NODE_NAME "%d_bypass",
};


static struct class *g_xdma_class;

static int check_transfer_align(struct xdma_engine *engine, const char __user *buf, size_t count, loff_t pos, int sync);
int xcdev_check(const char *fname, struct xdma_cdev *xcdev, bool check_engine);
static inline void xpdev_flag_set(struct xdma_pci_dev *xpdev, enum xpdev_flags_bits fbit);
static inline int xpdev_flag_test(struct xdma_pci_dev *xpdev, enum xpdev_flags_bits fbit);
void xdma_cdev_cleanup(void);
int xdma_cdev_init(void);
int xpdev_create_interfaces(struct xdma_pci_dev *xpdev);
static int config_kobject(struct xdma_cdev *xcdev, enum cdev_type type);
void cdev_ctrl_init(struct xdma_cdev *xcdev);
void cdev_sgdma_init(struct xdma_cdev *xcdev);
static int create_sys_device(struct xdma_cdev *xcdev, enum cdev_type type);
static int destroy_xcdev(struct xdma_cdev *cdev);
static int create_xcdev(struct xdma_pci_dev *xpdev, struct xdma_cdev *xcdev, int bar, struct xdma_engine *engine, enum cdev_type type)
void xpdev_destroy_interfaces(struct xdma_pci_dev *xpdev);

#endif