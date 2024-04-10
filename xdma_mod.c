#include "xdma_cdev.h"
#include "xdma_lib.h"
#include "xdma_mod.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raitec");

static struct class* xdmadev_class = NULL;
static int dev_major = 0;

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
        // read_interrupts(xdev);

        disable_msi_msix(xdev, pdev);

        // remove_engines(xdev);
}

static void xdev_free(struct xdma_dev *xdev)
{
        pr_info("destroy_interfaces, xdev 0x%p.\n", xdev);
        xdev_destroy_interfaces(xdev);
        xdev = NULL;
        pr_info("xdev 0x%p xdma_device_close.\n", xdev);
        xdma_device_close(xdev->pdev, xdev);

        kfree(xdev);
}

static int xdma_probe(struct pci_dev *pdev, const struct pci_device_id *id) 
{
        int rv = 0;
        struct xdma_dev *xdev = xdma_device_open(DRV_NAME, pdev);

        if(!xdev) {
                pr_err("Failed to open xdma device with 0x%p pci dev\n", pdev);
                rv = -EINVAL;
                goto err_out;
        }

        rv = xdma_create_interfaces(xdev);
        if(rv)
                goto err_out;

        return 0;
        
        err_out:
                pr_err("pdev 0x%p, err %d.\n", pdev, rv);
                xdev_free(xdev);
                return rv;

}

static void xdma_remove(struct pci_dev *pdev) {
        struct xdma_dev *xdev;
        if(!pdev)
                return;

        xdev = dev_get_drvdata(&pdev->dev);
        if(!xdev)
                return;

        pr_info("pdev 0x%p, xdev 0x%p.\n", xdev->pdev, xdev);
        xdev_free(xdev);

        dev_set_drvdata(&pdev->dev, NULL);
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