#ifndef _PCIE_XIL_H
#define _PCIE_XIL_H

#define DRV_NAME                "pru_pcie_drive"
#define VENDOR_ID                0x10EE
#define DEVICE_ID                0x7012

#define H2C_CHANNEL_REG           0x00000000
#define C2H_CHANNEL_REG           0x00001000 
#define IRQ_BLOCK_REG             0x00002000
#define CONFIG_REG                0x00003000
#define H2C_SGDMA_REG             0x00004000
#define C2H_SGDMA_REG             0x00005000 
#define SGDMA_COMMON_REG          0x00006000
#define MSIX_VECTOR_TABLE_REG     0x00008000        
#define MAX_DEV                   1

struct pcie_dev_private {
        unsigned int dev_minor;
        void __iomem *ptr_bar0;
        void __iomem *ptr_bar1;
        unsigned long bar_0_hw;
        unsigned long bar_1_hw;
};

struct xdma_device_data {
        struct device* xdmadev;
        struct device* pciedev;
        struct cdev cdev;
        dev_t dev_id;
};

struct xdma_descriptor {
        unsigned int magic;
        unsigned int len;
        unsigned int src_adr_low;
        unsigned int src_adr_high;
        unsigned int dst_adr_low;
        unsigned int dst_adr_high;
        unsigned int nxt_adr_low;
        unsigned int nxt_adr_high;
};


static struct class* xdmadev_class = NULL;
static int dev_major = 0;
void __iomem *hw_ptr_global_0 = NULL;
void __iomem *hw_ptr_global_1 = NULL;
unsigned long bar_0_hw_global = 0;
unsigned long bar_1_hw_global = 0;

#endif