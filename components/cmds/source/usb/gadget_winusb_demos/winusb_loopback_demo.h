#ifndef __WINUSB_LOOPBACK_DEMO_H__
#define __WINUSB_LOOPBACK_DEMO_H__

#include <stddef.h>

int winusb_loopback_demo_start_legacy(void);
int winusb_loopback_demo_stop_legacy(void);
int winusb_loopback_demo_start_port(int port_num);
int winusb_loopback_demo_start_port_ex(int port_num, size_t read_chunk_len);
int winusb_loopback_demo_stop_port(int port_num);
void winusb_loopback_demo_stop_all(void);

#endif /* __WINUSB_LOOPBACK_DEMO_H__ */
