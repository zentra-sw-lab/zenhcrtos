#ifndef __CAST_ICAR_I2C_H__
#define __CAST_ICAR_I2C_H__

#ifdef __cplusplus
extern "C" {
#endif


int CastIcarI2cRead(int fd, char addr, char *data, int size);
int CastIcarI2cWrite(int fd, char addr, char *data, int size);

#ifdef __cplusplus
}
#endif

#endif
