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
#include "xdma_mod.h"
#include "xdma_cdev.h"
#include "xdma_engine.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raitec");

static const struct file_operations xdmadev_fops = {
        .owner = THIS_MODULE,
        .open  = xdmadev_open,
        .release = xdmadev_release,
        .read = xdmadev_read,
        .unlocked_ioctl = xdmadev_ioctl,
        .write = xdmadev_write
};

static irqreturn_t pcie_irq_handler(int irq, void *dev_id)
{
        printk("Interrupt is handled \n");
        return IRQ_HANDLED;
}

static int xdma_probe(struct pci_dev *pdev, const struct pci_device_id *id) {
        int rv = 0;
        struct xdma_pci_dev *xpdev = NULL;
        struct xdma_dev *xdev = NULL;
        void *hndl;

        xpdev = xpdev_alloc(pdev);
        if(!xpdev)
                return -ENOMEM;

        hndl = xdma_device_open(pdev);


        return 0;

}

static void xdma_remove(struct pci_dev *pcie_dev) {

}

static struct pci_device_id pci_ids[] = {
        {PCI_DEVICE(VENDOR_ID, DEVICE_ID),},
        {0,}
};
MODULE_DEVICE_TABLE(pci, pci_ids);

static struct pci_driver pci_driver = {
        .name                = DRV_NAME,
        .id_table        = pci_ids,
        .probe                = xdma_probe,
        .remove                = xdma_remove
};

static int __init xdma_init(void) {
        int err;

        err = xdma_cdev_init();
        if(err < 0) 
                return err;

        return pci_register_driver(&pci_driver);
}

static void __exit xdma_cleanup(void) {
        dbg_init("pci_unregister_driver.\n");
        pci_unregister_driver(&pci_driver);
        xdma_cdev_cleanup();
}

module_init(xdma_init);
module_exit(xdma_cleanup);