#ifndef __CAST_ICAR_CP3959_H__
#define __CAST_ICAR_CP3959_H__

#ifdef __cplusplus
extern "C" {
#endif

int CastIcarCP3959DevOpen(char *dev);
int CastIcarCP3959DevClose(int fd);
int CastIcarCP3959DeviceInfoGet(int fd, char *buf, int readSize);
int CastIcarCP3959CertificateGet(int fd, char **certData, int *certSize);
int CastIcarCP3959SignatureGet(int fd, char *challengeData, int challengeLen, char **signData, int *signSize);

#ifdef __cplusplus
}
#endif

#endif
