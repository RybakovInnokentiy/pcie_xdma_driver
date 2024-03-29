#ifndef __XDMA_CDEV_H
#define __XDMA_CDEV_H

#define XDMA_NODE_NAME	"xdma"

static struct class *g_xdma_class;

void xdma_cdev_cleanup(void);
int xdma_cdev_init(void);

#endif