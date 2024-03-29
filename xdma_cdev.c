#include "xdma_cdev.h"

int xdma_cdev_init(void)
{
	g_xdma_class = class_create(THIS_MODULE, XDMA_NODE_NAME);

	if(IS_ERR(g_xdma_class)) {
		dbg_init(XDMA_NODE_NAME ": failed to create class");
		return -EINVAL;	
	}
	return 0;
} 

void xdma_cdev_cleanup(void)
{
	if(g_xdma_class)
		class_destroy(g_xdma_class);
}