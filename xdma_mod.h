#ifndef __XDMA_MOD_H
#define __XDMA_MOD_H

#include <linux/init.h>
#include <linux/module.h>
#include <linux/errno.h>
#include <linux/pci.h>
#include <linux/interrupt.h>
#include <linux/ioport.h>
#include <linux/irqflags.h>
#include <linux/dma-mapping.h>
#include <linux/ioctl.h>
#include <linux/mm.h>
#include <linux/fs.h>
#include <linux/types.h>
#include <linux/cdev.h>
#include <linux/kernel.h>
#include <asm/uaccess.h>
#include <linux/dmaengine.h>
#include <linux/workqueue.h>
#include <linux/uaccess.h>
#include <asm-generic/mmiowb.h>
#include <linux/smp.h>

#define dbg_io		pr_err
#define dbg_fops	pr_err
#define dbg_perf	pr_err
#define dbg_sg		pr_err
#define dbg_tfr		pr_err
#define dbg_irq		pr_err
#define dbg_init	pr_err
#define dbg_desc	pr_err

#define DRV_NAME                  "xdma"
#define VENDOR_ID                 0x10EE
#define DEVICE_ID                 0x7012

#define H2C_CHANNEL_REG           0x00000000
#define C2H_CHANNEL_REG           0x00001000 
#define IRQ_BLOCK_REG             0x00002000
#define CONFIG_REG                0x00003000
#define H2C_SGDMA_REG             0x00004000
#define C2H_SGDMA_REG             0x00005000 
#define SGDMA_COMMON_REG          0x00006000
#define MSIX_VECTOR_TABLE_REG     0x00008000        
#define MAX_DEV                   1

#define XDMA_BAR_NUM 			  2
#define XDMA_CHANNEL_NUM_MAX      1
#define MAX_USER_IRQ	 		  1

#define MAGIC_ENGINE			  0xEEEEEEEEUL
#define MAGIC_DEVICE			  0xDDDDDDDDUL
#define MAGIC_CHAR				  0xCCCCCCCCUL
#define MAGIC_BITSTREAM 		  0xBBBBBBBBUL

#define XDMA_BAR_NUM 	  	  	  2
#define XDMA_CONFIG_BAR_NUM 	  0
#define XDMA_DMA_BAR_NUM 	  	  1

#define CHANNEL_SPACING 	      0x100
#define XDMA_ID_H2C 			  0x1fc0U
#define XDMA_ID_C2H 			  0x1fc1U
#define H2C_CHANNEL_OFFSET 		  0x1000
#define SGDMA_OFFSET_FROM_CHANNEL 0x4000

#define XDMA_ENGINE_XFER_MAX_DESC 0x800

#define XDMA_ENG_IRQ_NUM		  (1)
#define XDMA_MAX_ADJ_BLOCK_SIZE	  0x40
#define XDMA_PAGE_SIZE			  0x1000

#define XFER_FLAG_NEED_UNMAP	  0x1
#define XDMA_DESC_STOPPED		  (1UL << 0)
#define XDMA_DESC_COMPLETED		  (1UL << 1)
#define XDMA_DESC_EOP			  (1UL << 4)

/* bits of the SG DMA status register */
#define XDMA_STAT_BUSY				(1UL << 0)
#define XDMA_STAT_DESC_STOPPED		(1UL << 1)
#define XDMA_STAT_DESC_COMPLETED	(1UL << 2)
#define XDMA_STAT_ALIGN_MISMATCH	(1UL << 3)
#define XDMA_STAT_MAGIC_STOPPED		(1UL << 4)
#define XDMA_STAT_INVALID_LEN		(1UL << 5)
#define XDMA_STAT_IDLE_STOPPED		(1UL << 6)

#define DESC_MAGIC 0xAD4B0000UL

#define LS_BYTE_MASK 		      0x000000FFUL

/* Target internal components on XDMA control BAR */
#define XDMA_OFS_INT_CTRL	(0x2000UL)
#define XDMA_OFS_CONFIG		(0x3000UL)
#define XDEV_FLAG_OFFLINE	0x1

#define WB_COUNT_MASK 0x00ffffffUL
#define WB_ERR_MASK (1UL << 31)
#define POLL_TIMEOUT_SECONDS 10

/* ******************************* 
	*******************************/

enum transfer_state {
	TRANSFER_STATE_NEW = 0,
	TRANSFER_STATE_SUBMITTED,
	TRANSFER_STATE_COMPLETED,
	TRANSFER_STATE_FAILED,
	TRANSFER_STATE_ABORTED
};

enum shutdown_state {
	ENGINE_SHUTDOWN_NONE = 0,	/* No shutdown in progress */
	ENGINE_SHUTDOWN_REQUEST = 1,	/* engine requested to shutdown */
	ENGINE_SHUTDOWN_IDLE = 2	/* engine has shutdown and is idle */
};

struct interrupt_regs {
	u32 identifier;
	u32 user_int_enable;
	u32 user_int_enable_w1s;
	u32 user_int_enable_w1c;
	u32 channel_int_enable;
	u32 channel_int_enable_w1s;
	u32 channel_int_enable_w1c;
	u32 reserved_1[9];	/* padding */

	u32 user_int_request;
	u32 channel_int_request;
	u32 user_int_pending;
	u32 channel_int_pending;
	u32 reserved_2[12];	/* padding */

	u32 user_msi_vector[8];
	u32 channel_msi_vector[8];
}__packed;

struct engine_regs {
	u32 identifier;
	u32 control;
	u32 control_w1s;
	u32 control_w1c;
	u32 reserved_1[12];	/* padding */

	u32 status;
	u32 status_rc;
	u32 completed_desc_count;
	u32 alignments;
	u32 reserved_2[14];	/* padding */

	u32 poll_mode_wb_lo;
	u32 poll_mode_wb_hi;
	u32 interrupt_enable_mask;
	u32 interrupt_enable_mask_w1s;
	u32 interrupt_enable_mask_w1c;
	u32 reserved_3[9];	/* padding */

	u32 perf_ctrl;
	u32 perf_cyc_lo;
	u32 perf_cyc_hi;
	u32 perf_dat_lo;
	u32 perf_dat_hi;
	u32 perf_pnd_lo;
	u32 perf_pnd_hi;
} __packed;

struct engine_sgdma_regs {
	u32 identifier;
	u32 reserved_1[31];	/* padding */

	/* bus address to first descriptor in Root Complex Memory */
	u32 first_desc_lo;
	u32 first_desc_hi;
	/* number of adjacent descriptors at first_desc */
	u32 first_desc_adjacent;
	u32 credits;
}__packed;


struct xdma_desc {
	u32 control;
	u32 bytes;
	u32 src_addr_lo;
	u32 src_addr_hi;
	u32 dst_addr_lo;
	u32 dst_addr_hi;

	u32 next_lo;
	u32 next_hi;
}__packed;


struct xdma_user_irq {
	struct xdma_dev *xdev;		/* parent device */
	u8 user_idx;			/* 0 ~ 15 */
	u8 events_irq;			/* accumulated IRQs */
	spinlock_t events_lock;		/* lock to safely update events_irq */
	wait_queue_head_t events_wq;	/* wait queue to sync waiting threads */
	irq_handler_t handler;

	void *dev;
};

struct xdma_engine {
	unsigned long magic;
	struct xdma_dev *xdev;
	char name[16];
	u8 channel;
	enum dma_data_direction dir;
	u8 addr_align;		/* source/dest alignment in bytes */
	u8 len_granularity;	/* transfer length multiple */
	u8 addr_bits;		/* HW datapath address width */

	/* HW register address offsets */
	struct engine_regs *regs;
	struct engine_sgdma_regs *sgdma_regs;

	dma_addr_t desc_bus;
	struct xdma_desc *desc;
	int desc_idx;
	int desc_used;

	int max_extra_adj;	/* descriptor prefetch capability */
	int desc_dequeued;	/* num descriptors of completed transfers */
	u32 desc_max;		/* max # descriptors per xfer */
	u32 status;		/* last known status of device */

	struct list_head transfer_list;
	u32 interrupt_enable_mask_value;
	u32 irq_bitmask;

	u8 running;
	enum shutdown_state shutdown;
	u8 non_incr_addr;

	spinlock_t lock;	
	wait_queue_head_t shutdown_wq;	
};

struct xdma_dev {
	const char *mod_name;
	unsigned long magic;
	struct pci_dev *pdev;
	int idx;

	/* PCIe BAR managment */
	void __iomem *bar[XDMA_BAR_NUM];
	int user_bar_idx;
	int config_bar_idx;
	int regions_in_use;	/* flag if dev was in use during probe() */
	int got_regions;	/* flag if probe() obtained the regions */

	/* PCIe BAR managment */
	int irq_count;
	int irq_line;
	int msi_enabled;
	unsigned int mask_irq_user;
	struct xdma_user_irq user_irq[16];	/* user IRQ management */

	int user_max;
	int c2h_channel_max;
	int h2c_channel_max;

	/* PCIe BAR managment */
	u32 mask_irq_h2c;
	u32 mask_irq_c2h;
	struct xdma_engine engine_h2c[XDMA_CHANNEL_NUM_MAX];
	struct xdma_engine engine_c2h[XDMA_CHANNEL_NUM_MAX];
	unsigned int flags;

	/* For char devices */
	struct xdma_cdev ctrl_cdev;
	struct xdma_cdev sgdma_c2h_cdev[XDMA_CHANNEL_NUM_MAX];
	struct xdma_cdev sgdma_h2c_cdev[XDMA_CHANNEL_NUM_MAX]; 

};

struct xdma_cdev {
	struct xdma_dev *xdev;
	struct cdev cdev;
	dev_t cdevno;
	int major;
	int bar;
	unsigned long base;
	struct device *sys_device;
};

struct xdma_pci_dev {
	struct pci_dev *pdev;
	struct xdma_dev *xdev;
	struct xdma_cdev ctrl_cdev;
	struct xdma_cdev sgdma_c2h_cdev[XDMA_CHANNEL_NUM_MAX];
	struct xdma_cdev sgdma_h2c_cdev[XDMA_CHANNEL_NUM_MAX]; 
	int major;
	int user_max;
	int c2h_channel_max;
	int h2c_channel_max;

	struct xdma_cdev user_cdev;
	unsigned int flags;
	
	void *data;
};

struct xdma_transfer {
	struct list_head entry;
	struct xdma_desc *desc_virt;
	dma_addr_t res_bus;		/* bus addr for result descriptors */
	dma_addr_t desc_bus;		/* bus addr of the first descriptor */
	int desc_adjacent;		/* adjacent descriptors at desc_bus */
	int desc_num;			/* number of descriptors in transfer */
	int desc_index;			/* index for 1st desc. in transfer */
	int desc_cmpl;			/* completed descriptors */
	int desc_cmpl_th;		/* completed descriptor threshold */
	enum dma_data_direction dir;
	struct sg_table *sgt;
	enum transfer_state state;

	int last_in_request;

	unsigned int flags;

	unsigned int len;
	wait_queue_head_t wq;		
	struct xdma_io_cb *cb;
};

struct sw_desc {
	dma_addr_t addr;
	unsigned int len;
};

struct xdma_request_cb {
	struct sg_table *sgt;
	u64 ep_addr;
	unsigned int aperture;

	unsigned int total_len;
	unsigned int offset;

	struct scatterlist *sg;
	unsigned int sg_idx;
	unsigned int sg_offset;

	struct xdma_transfer tfer[2];

	struct xdma_io_cb *cb;

	unsigned int sw_desc_idx;
	unsigned int sw_desc_cnt;
	struct sw_desc sdesc[0];
};

struct xdma_io_cb {
	void __user *buf;
	size_t len;
	void *private;
	unsigned int pages_nr;
	struct sg_table sgt;
	struct page **pages;
	/** total data size */
	unsigned int count;
	/** MM only, DDR/BRAM memory addr */
	u64 ep_addr;
	/** write: if write to the device */
	struct xdma_request_cb *req;
	u8 write;
	void (*io_done)(unsigned long cb_hndl, int err);
};

struct config_regs {
	u32 identifier;
	u32 reserved_1[4];
	u32 msi_enable;
};


#endif