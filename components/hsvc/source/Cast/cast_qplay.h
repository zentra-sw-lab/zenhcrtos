#ifndef __HSVC_CAST_QPLAY_H__
#define __HSVC_CAST_QPLAY_H__

#include <stdint.h>
#include <hccast2/hccast_dlna.h>

#define CAST_QPLAY_ID_LEN      (64)
#define CAST_QPLAY_PSK_MAX_LEN (64)

#ifdef __cplusplus
extern "C" {
#endif

int CastQplaySetAuthParam(const char *mid, const char *did, const unsigned char *psk, int psk_len);
int CastQplayClearQueue(void);
int CastQplaySetQueueId(const char *queue_id);
int CastQplayGetQueueId(char *queue_id, int len);
int CastQplayPlayNext(void);
int CastQplayPlayNr(const char *track_nr);
int CastQplayGetUri(char **uri);

extern struct output_qplay_t output_qplay;

#ifdef __cplusplus
}
#endif

#endif