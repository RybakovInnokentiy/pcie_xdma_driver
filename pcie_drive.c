#include <linux/init.h>
#include <linux/module.h>
#include <linux/errno.h>
#include <linux/pci.h>
#include <linux/interrupt.h>
#include <linux/ioport.h>
#include <linux/irqflags.h>

#define DRV_NAME		"pru_pcie_drive"
#define VENDOR_ID 		0x10EE
#define DEVICE_ID 		0x7012

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raitec");

static irqreturn_t pcie_irq_handler(int irq,void *dev_id)
{
	return IRQ_HANDLED;
}


static int xtrx_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
	int err; 

	err = pci_enable_device(pdev);
	if (err) {
		dev_err(&pdev->dev, "Cannot enable PCI device, "
			"aborting.\n");
		return err;
	}
	return 0;
}

static void xtrx_remove(struct pci_dev *pdev)
{
	pci_disable_device(pdev);
}

static struct pci_device_id xtrx_pci_table[] = {
	{ PCI_DEVICE(0x10EE, 0x7012),
	  .driver_data = 0 }
};

static struct pci_driver xtrx_driver = {
	.name		= DRV_NAME,
	.id_table	= xtrx_pci_table,
	.probe		= xtrx_probe,
	.remove		= xtrx_remove
};

static int __init xtrx_init( void ) 
{
	int err;
	struct pci_dev *pru_pcie_dev; 

	err = pci_register_driver(&xtrx_driver);
	if (err) {
		printk( "Unable to register PCI driver: %d\n", err);
		goto failed_pci;
	}

	printk("PCIe device is 0x10EE:0x7012 \n");

	pru_pcie_dev = pci_get_device(VENDOR_ID, DEVICE_ID, NULL);
	
	printk("PCIe vendor is 0x%x \n", pru_pcie_dev->vendor);
	printk("PCIe device is 0x%x \n", pru_pcie_dev->device);
	printk("PCIe class is 0x%x \n", pru_pcie_dev->class);
	printk("PCIe sub vendor is 0x%x \n", pru_pcie_dev->subsystem_vendor);
	printk("PCIe sub device is 0x%x \n", pru_pcie_dev->subsystem_device);

	printk("PCie BAR0 start address is 0x%llx \n", pci_resource_start(pru_pcie_dev, 0));
	printk("PCie BAR0 end address is 0x%llx \n", pci_resource_end(pru_pcie_dev, 0));


	err = pci_alloc_irq_vectors(pru_pcie_dev, 1, 5, PCI_IRQ_MSI);

	printk("alloc msi %d \n", err);

//	pci_enable_msi(pru_pcie_dev);

	err = request_irq(pru_pcie_dev->irq, pcie_irq_handler, 0, "PRU_PCI_CARD", pru_pcie_dev);
	printk("Register irq is %d \n", err);

	return 0;

	failed_pci:
		return err;
}

static void __exit xtrx_cleanup( void ) 
{	
	pci_unregister_driver(&xtrx_driver);

}

module_init( xtrx_init );
module_exit( xtrx_cleanup );
