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
#include <linux/dmaengine.h>
#include <linux/fs.h>
#include <linux/types.h>
#include <linux/cdev.h>
#include <linux/kernel.h>
#include <asm/uaccess.h>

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

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raitec");

static struct class* xdmadev_class = NULL;
static int dev_major = 0;
void __iomem *hw_ptr_global = NULL;

struct pcie_dev_private {
        unsigned int dev_minor;
        void __iomem *ptr_bar0;
};

struct xdma_device_data {
        struct device* xdmadev;
        struct cdev cdev;
        dev_t dev_id;
};

static struct xdma_device_data xdmadev_data[MAX_DEV];

static int xdmadev_open(struct inode *inode, struct file *file)
{
        printk("XDMA opened\n");
        struct pcie_dev_private *dev_priv;
        unsigned int minor = iminor(inode);

        dev_priv = kzalloc(sizeof(struct pcie_dev_private), GFP_KERNEL);
        if(!dev_priv) {
                printk("Can't open device!\n");
                return -ENOMEM;
        }


        dev_priv->dev_minor = minor;
        dev_priv->ptr_bar0 = hw_ptr_global;

        file->private_data = dev_priv;

        return 0;
}

static int xdmadev_release(struct inode *inode, struct file *file)
{
        printk("Device released \n");
        struct pcie_dev_private *dev_priv = file->private_data;
        kfree(dev_priv);
        dev_priv = NULL;
        return 0;
};

static ssize_t xdmadev_read(struct file *file, char __user *buff, size_t count, loff_t *off)
{
        printk("Read operation \n");    
        uint8_t *data = "Kernel learn folder \n";
        size_t datalen = strlen(data);
        ssize_t bytes = count < (datalen - (*off)) ? count : (datalen - (*off)); 

        if(count > datalen) {
                count = datalen;
        }

        if(copy_to_user(buff, data, bytes)) {
                printk("Read fault!\n");
                return -EFAULT;
        }
        
        (*off) += bytes;
        return bytes;
};

static ssize_t xdmadev_write(struct file *file, const char __user *buff, size_t count, loff_t *off)
{
        printk("Write operation \n");
        size_t maxdatalen = 30, ncopied;
        uint8_t data[maxdatalen];
        size_t nc;

        if(count < maxdatalen) {
                maxdatalen = count;
        }

        nc = copy_from_user(data, buff, maxdatalen);
        if(nc != 0) {
                printk("Write fault!\n");
                return -EFAULT;
        }

        printk("%s\n", data);

        return count;
};

static long xdmadev_ioctl(struct file *file, unsigned int cmd, unsigned long arg) {
        printk("IOCTL is issued\n");
        printk("IOCTL command is %d\n", cmd);
        printk("IOCTL args are %ld\n", arg);
        return 0;
};

static const struct file_operations xdmadev_fops = {
        .owner = THIS_MODULE,
        .open  = xdmadev_open,
        .release = xdmadev_release,
        .read = xdmadev_read,
        .unlocked_ioctl = xdmadev_ioctl,
        .write = xdmadev_write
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



int create_char_devs(void)
{
        int err;
        dev_t dev;

        err = alloc_chrdev_region(&(xdmadev_data[0].dev_id), 0, MAX_DEV, "xdma_comm");
        dev_major = MAJOR(xdmadev_data[0].dev_id);
        xdmadev_class = class_create("xdma_comm");

        for(int i = 0; i < MAX_DEV; i++)
        {
                cdev_init(&xdmadev_data[i].cdev, &xdmadev_fops);
                xdmadev_data[i].cdev.owner = THIS_MODULE;
                cdev_add(&xdmadev_data[i].cdev, MKDEV(dev_major, i), 1);
                xdmadev_data[i].xdmadev = device_create(xdmadev_class, NULL, MKDEV(dev_major, i), NULL, "xdma_comm%d", i);
        }

        return 0;
}

static irqreturn_t pcie_irq_handler(int irq, void *dev_id)
{
        printk("Interrupt is handled \n");
        return IRQ_HANDLED;
}


void h2c_c2h_initial_setup(void __iomem* ptr_bar0){
        iowrite32(0x00000003, ptr_bar0 + (H2C_CHANNEL_REG + 0x90));
        iowrite32(0x00000003, ptr_bar0 + (C2H_CHANNEL_REG + 0x90));
        iowrite32(0x00000003, ptr_bar0 + (IRQ_BLOCK_REG + 0x10));
        iowrite32(0x00000003, ptr_bar0 + (IRQ_BLOCK_REG + 0x04));
}

static int xtrx_probe(struct pci_dev *pcie_dev, const struct pci_device_id *id) {
        struct pcie_dev_private *mydev;
        int err = 0;
        unsigned long bar_0_start, bar_0_len, bar_1_start, bar_1_len;
        void __iomem *ptr_bar0, *ptr_bar1;
        void __iomem *dma_buffer;
        dma_addr_t dma_handle = 0;
        // struct xdma_descriptor *desc_1 = kmalloc(sizeof(struct xdma_descriptor*), GFP_KERNEL);

        /* Enable device */
        err = pci_enable_device(pcie_dev);
        if (err) {
                dev_err(&pcie_dev->dev, "Cannot enable PCI device, aborting.\n");
                return err;
        }

        // err = pci_request_region(pcie_dev, 0, DRV_NAME);
        // if(err) {
        //         printk("Error in requesting regions!\n");
        //         pci_disable_device(pcie_dev);
        //         return err;
        // }

        /* Register interrupt */

        err = pci_alloc_irq_vectors(pcie_dev, 1, 5, PCI_IRQ_MSI);
        if(err < 0) {
               printk("Unable to allocate PCI IRQs: %d\n", err); 
        }

        err = request_irq(pcie_dev->irq, pcie_irq_handler, 0, "PRU_PCI_MSI", pcie_dev);
        if (err) {
                printk("Unable to request IRQs: %d\n", err);
                return err;
        }


        pci_set_master(pcie_dev);

        bar_0_start = pci_resource_start(pcie_dev, 0);
        bar_0_len = pci_resource_len(pcie_dev, 0);
        bar_1_start = pci_resource_start(pcie_dev, 1);
        bar_1_len = pci_resource_len(pcie_dev, 1);

        ptr_bar0 = pci_iomap(pcie_dev, 0, bar_0_len);
        if(!ptr_bar0) {
               printk("Unable to allocate BAR0: %d\n", err); 
        }
        ptr_bar1 = pci_iomap(pcie_dev, 1, bar_1_len);
        if(!ptr_bar1) {
               printk("Unable to allocate BAR0: %d\n", err); 
        }

        hw_ptr_global = ptr_bar0;
        printk("BAR0 at 0x%08x mapped to 0x%p\n", bar_0_start, ptr_bar0);
        printk("BAR1 at 0x%08x mapped to 0x%p\n", bar_1_start, ptr_bar1);
        printk("Hardware pointer is 0x%p\n", hw_ptr_global);
        printk("Read value is 0x%08x\n", ioread32(ptr_bar0 + 00000));
        // h2c_c2h_initial_setup(ptr_bar0);

        create_char_devs();

        /*Set up DMA */

        // if(!dma_set_mask_and_coherent(&pcie_dev->dev, DMA_BIT_MASK(32))){
        //         printk("Couldn't set 32-bit mask!\n");
        //         return 1;
        // }

        // dma_buffer = dma_alloc_coherent(&pcie_dev->dev, 4096*2, &dma_handle, GFP_KERNEL);
        // memset(dma_buffer, 0xAB, 4096);

        // desc_1->magic = 0xAD4B0002;
        // desc_1->len = 4096;
        // desc_1->src_adr_low = dma_handle;
        // desc_1->src_adr_high = 0x00000000;
        // desc_1->dst_adr_low = bar_1_start;
        // desc_1->dst_adr_high = 0x00000000;
        // desc_1->nxt_adr_low = 0x00000000;
        // desc_1->nxt_adr_high = 0x00000000;

        // iowrite32(cpu_to_le32((unsigned int) desc_1), ptr_bar0 + (H2C_SGDMA_REG + 0x80));
        // iowrite32(cpu_to_le32((unsigned int)((unsigned long int) desc_1 >> 32)), ptr_bar0 + (H2C_SGDMA_REG + 0x84));
        // printk("LOW desc_addres is 0x%08x\n", ioread32(ptr_bar0 + (H2C_SGDMA_REG + 0x80)));
        // printk("HIGH desc_addres is 0x%08x\n", ioread32(ptr_bar0 + (H2C_SGDMA_REG + 0x84)));
        // printk("Status of H2C before is 0x%08x\n", ioread32(ptr_bar0 + (H2C_CHANNEL_REG + 0x40)));
        // printk("Completed desc count of H2C before is 0x%08x\n", ioread32(ptr_bar0 + (H2C_CHANNEL_REG + 0x48)));
        // iowrite32(0x00000005, ptr_bar0 + (H2C_CHANNEL_REG + 0x04));
        // printk("Status of H2C after is 0x%08x\n", ioread32(ptr_bar0 + (H2C_CHANNEL_REG + 0x40)));
        // printk("Completed desc count of H2C after is 0x%08x\n", ioread32(ptr_bar0 + (H2C_CHANNEL_REG + 0x48)));

        /*Set up DMA */

        pci_iounmap(pcie_dev, ptr_bar0);
        pci_iounmap(pcie_dev, ptr_bar1);
        // dma_free_coherent(&pcie_dev->dev, 4096*2, dma_buffer, &dma_handle);
        // kfree(desc_1);
        return 0;

}

static void xtrx_remove(struct pci_dev *pcie_dev) {
        pci_clear_master(pcie_dev);
        free_irq(pcie_dev->irq, pcie_dev);
        pci_disable_device(pcie_dev);
}

static struct pci_device_id xtrx_pci_table[] = {
        {PCI_DEVICE(VENDOR_ID, DEVICE_ID),},
        {0,}
};
MODULE_DEVICE_TABLE(pci, xtrx_pci_table);

static struct pci_driver xtrx_driver = {
        .name                = DRV_NAME,
        .id_table        = xtrx_pci_table,
        .probe                = xtrx_probe,
        .remove                = xtrx_remove
};

static int __init xtrx_init(void) {
        int err;

        err = pci_register_driver(&xtrx_driver);
        if (err) {
                printk("Unable to register PCI driver: %d\n", err);
                goto failed_pci;
        }

        return 0;


        failed_pci:
        return err;
}

static void __exit xtrx_cleanup(void) {

        for(int i = 0; i < MAX_DEV; i++)
        {
                device_destroy(xdmadev_class, MKDEV(dev_major, i));
                unregister_chrdev_region(xdmadev_data[i].dev_id, 1);
                cdev_del(&xdmadev_data[i].cdev);
        }
        class_unregister(xdmadev_class);
        class_destroy(xdmadev_class);
        pci_unregister_driver(&xtrx_driver);
}

module_init(xtrx_init);
module_exit(xtrx_cleanup);