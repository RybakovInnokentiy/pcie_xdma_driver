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

void xdma_device_close(struct pci_dev *pdev, void *dev_hndl)
{
        struct xdma_dev *xdev = (struct xdma_dev *) dev_hndl;

        dbg_init("pdev 0x%p, xdev, 0x%p.\n", pdev, dev_hndl);

        if(!dev_hndl)
                return;

        dbg_sg("remove(dev = 0x%p) where pdev->dev.driver_data = 0x%p\n", pdev, xdev);
        if(xdev->pdev != pdev) {
                dbg_sg("pci_dev(0x%lx) != pdev(0x%lx)\n", (unsigned long)xdev->pdev, (unsigned long) pdev);
        }

        channel_interrupts_disable(xdev, ~0);
        user_interrupts_disable(xdev, ~0);
        read_interrupts(xdev);

        disable_msi_msix(xdev, pdev);

        remove_engines(xdev);
}

static void xpdev_free(struct xdma_pci_dev *xpdev)
{
        struct xdma_dev *xdev = xpdev->xdev;

        pr_info("xpdev 0x%p, destroy_interfaces, xdev 0x%p.\n", xpdev, xdev);
        xpdev_destroy_interfaces(xpdev);
        xpdev->xdev = NULL;
        pr_info("xpdev 0x%p, xdev 0x%p xdma_device_close.\n", xpdev, xdev);
        xdma_device_close(xpdev->pdev, xdev);
        xpdev_cnt--;

        kfree(xpdev);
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
        if(!hndl) {
                rv = -EINVAL;
                goto err_out;
        }

        xpdev->xdev = hndl;

        rv = xpdev_create_interfaces(xpdev);
        if(rv)
                goto err_out;


        dev_set_drvdata(&pdev->dev, xpdev);

        return 0;
        
        err_out:
                pr_err("pdev 0x%p, err %d.\n", pdev, rv);
                xpdev_free(xpdev);
                return rv;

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