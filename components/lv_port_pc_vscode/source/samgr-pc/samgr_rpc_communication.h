#ifndef SAMGR_RPC_USB_H
#define SAMGR_RPC_USB_H

#ifdef __cplusplus
extern "C" {
#endif

#include <samgr/samgr_rpc_protocol.h>

#define COMMUNICATION_BUF_LEN (1024 * 1024 * 4)
extern int SamgrRpcIoWrite(unsigned char *buf, size_t nbytes);
extern void SamgrRpcDoMsg(unsigned char *msg, int msgSize);

#ifdef __cplusplus
}
#endif

#endif /*SAMGR_RPC_USB_H*/
