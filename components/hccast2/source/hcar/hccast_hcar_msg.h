#ifndef __HCCAST_HCAR_MSG_H__
#define __HCCAST_HCAR_MSG_H__

#ifdef __cplusplus
extern "C" {
#endif

#define HCAR_INVALID_MSG_ID  0xFFFFFFFF

unsigned int hccast_hcar_msg_create(int msg_count, int msg_length);
int hccast_hcar_msg_delete(unsigned int msg_id);
int hccast_hcar_msg_send(unsigned int msg_id, void *msg, int length);
int hccast_hcar_msg_recv(unsigned int msg_id, void *msg, int length);

#ifdef __cplusplus
}
#endif

#endif
