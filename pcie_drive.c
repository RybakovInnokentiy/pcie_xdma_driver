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

#define DRV_NAME		"pru_pcie_drive"
#define VENDOR_ID 		0x10EE
#define DEVICE_ID 		0x7012

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raitec");



static irqreturn_t pcie_irq_handler(int irq,void *dev_id)
{
	printk("Interrupt is handled \n");
	return IRQ_HANDLED;
}

static int xtrx_probe(struct pci_dev *pcie_dev, const struct pci_device_id *id)
{
	int err;
	size_t bar_len = 0;
	unsigned int bar_start = 0;
	unsigned long int address_reg = 0;
	void __iomem *ptr_bar0;
	void *mem_alloc;
	dma_addr_t bus_addr = 0;

	err = pci_enable_device(pcie_dev);
	if (err) {
		dev_err(&pcie_dev->dev, "Cannot enable PCI device, "
			"aborting.\n");
		return err;
	}

/*Allocate DMA buffer*/

    err = dma_set_mask_and_coherent(&pcie_dev->dev, DMA_BIT_MASK(32));
    if(err != 0) {
    	printk("DMA is not available on your device! \n");
    	return 1;
    }

    printk("Bus (first) address is 0x%lx\n", (unsigned long int) bus_addr);

    mem_alloc = dma_alloc_coherent(&pcie_dev->dev, (size_t)4*1024, &bus_addr, GFP_KERNEL | GFP_USER);
    if(!mem_alloc) {
    	printk("Can't allocate memory for DMA! \n");
    	return 1;
    }
    
    printk("Virtual address is 0x%lx\n", (unsigned long int) mem_alloc);
    printk("Bus address is 0x%lx\n", (unsigned long int) bus_addr);

    err = pci_request_regions(pcie_dev, DRV_NAME);
    if(err) {
    	printk("PCIe request regions error!\n");
    }

 	pci_set_master(pcie_dev);


// /*Configuration registers*/
 	bar_len = pci_resource_len(pcie_dev, 0);
    ptr_bar0 = pci_iomap(pcie_dev, 0, bar_len);
    address_reg = (unsigned long int) ptr_bar0 + 0x3000UL;
	printk("Read value is 0x%x\n", ioread32((void __iomem *)address_reg));
/* Show address config info */
	bar_start = pci_resource_start(pcie_dev, 0);
	printk("BAR_0 length is %d and 0x%lx", (unsigned int) bar_len, (unsigned long int)bar_start);
	printk("BAR_0 has bus addres 0x%lx mapped to virtual address 0x%lx\n", (unsigned long int) bar_start, (unsigned long int) ptr_bar0);


/* exit and free mem */
	// kfree(ptr_bar0);
	// kfree(mem_alloc);

	return 0;
}

static void xtrx_remove(struct pci_dev *pdev)
{
	pci_disable_device(pdev);
	kfree(pdev);
}

static struct pci_device_id xtrx_pci_table[] = {
	{ PCI_DEVICE(0x10EE, 0x7012), },
	{ 0 }
};
MODULE_DEVICE_TABLE(pci, xtrx_pci_table);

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
	err = pci_alloc_irq_vectors(pru_pcie_dev, 1, 5, PCI_IRQ_MSI);

	printk("alloc msi %d \n", err);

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
