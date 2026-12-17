#ifndef __HCUSB_DBG_H__
#define __HCUSB_DBG_H__

#include <linux/types.h>

struct hcusb_host_rx_stats {
	uint32_t urb_rx_count;
	uint32_t urb_rx0_count;
	uint32_t urb_tx_count;
	uint32_t urb_tx0_count;
	uint32_t ep_rx_irq_count;
	uint32_t ep_tx_irq_count;
	uint32_t dma_rx_irq_count;
	uint32_t dma_tx_irq_count;
	uint32_t dma_busy_abort_count;
	uint32_t dma_pio_fallback_count;
	uint32_t mode1_program_count;
	uint32_t short_packet_handoff_count;
	uint32_t musb_isr_count;
	uint32_t musb_isr_cmdq_count;
	uint32_t musb_isr_usb_count;
	uint32_t cmdq_irq_count;
	uint32_t cmdq_finish_count;
	uint32_t cmdq_timeout_count;
	uint32_t cmdq_overflow_count;
	uint32_t ep_rx_irq_ep_count[16];
	uint32_t ep_tx_irq_ep_count[16];
};

void hcusb_get_host_rx_stats(struct hcusb_host_rx_stats *stats);
void hcusb_reset_host_rx_stats(void);
int hcusb_get_host_rx_trace_enable(void);
int hcusb_get_host_rx_trace_ep(void);
int hcusb_get_host_rx_debug_level(void);
void hcusb_set_host_rx_trace(int enable, int ep);

#define HCUSB_HOST_RX_TRACE_SINK_PRINTK 0
#define HCUSB_HOST_RX_TRACE_SINK_RING   1
#define HCUSB_HOST_RX_TRACE_RING_API_DECLARED 1

int hcusb_get_host_rx_trace_sink(void);
void hcusb_set_host_rx_trace_sink(int sink);
void hcusb_clear_host_rx_trace_ring(void);
void hcusb_dump_host_rx_trace_ring(void);

#endif /* __HCUSB_DBG_H__ */
