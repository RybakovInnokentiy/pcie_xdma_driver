# pcie_xdma_driver

Linux kernel driver and user-space utilities for the **Xilinx Zynq7000/ AMD XDMA (DMA / Bridge Subsystem for PCI Express)** IP core.

## Features

- **Bidirectional DMA:** Host-to-Card (`H2C`) and Card-to-Host (`C2H`) data transfers.
- **Interface Modes:** Supports AXI Memory Mapped (`AXI-MM`) and AXI Streaming (`AXI-ST`).
- **Register Access:** Memory-mapped I/O (`mmap`) via the `user` character device.
- **Interrupts:** MSI, MSI-X, and legacy interrupt handling via `events` nodes.

## Build & Load

```bash
# Build the kernel module
make

# Load the driver
sudo insmod xdma.ko

# Verify device nodes
ls -l /dev/xdma*