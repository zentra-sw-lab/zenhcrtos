#include <stdio.h>
#include <fcntl.h>
#include <sys/ioctl.h>

#ifdef __HCRTOS__
#include <nuttx/i2c/i2c_master.h>
#else
#include <linux/i2c-dev.h>
#endif

#define I2C_M_RD                                0x01
#define I2C_RETRY_COUNT                         100

#ifndef __HCRTOS__
struct i2c_msg
{
    unsigned short addr;                /* slave address            */
    unsigned short flags;
    short len;                          /* msg length               */
    char *buf;                          /* pointer to msg data          */
};
#endif

int CastIcarI2cRead(int fd, char addr, char *data, int size)
{
	int _retry = 0;
	int _retry1 = 0;

	struct i2c_transfer_s xfer;
	struct i2c_msg_s msg;
	int ret;

	if (fd < 0) {
		printf("I2C not open");
		return -1;
	}

#if 1
again:
	msg.addr 	= 	BR2_PACKAGE_HSVC_NETMGR_ICAR_I2C_DEV_ADDR;
	msg.flags 	= 	0;
	msg.length 	= 	1;
	msg.buffer 	= 	(uint8_t *)&addr;
	xfer.msgv 	= 	&msg;
	xfer.msgc 	= 	1;
	while (ioctl(fd, I2CIOC_TRANSFER_NOIRQ, &xfer) < 0) {
		usleep(10000);	/* Waiting for device response */
		_retry++;
		if (_retry > I2C_RETRY_COUNT)
			break;
	}

	if ( _retry > I2C_RETRY_COUNT ) {
		perror("i2c write");
		return -1;
	}

	usleep(3000);

	msg.addr 	= 	BR2_PACKAGE_HSVC_NETMGR_ICAR_I2C_DEV_ADDR;
	msg.flags 	= 	I2C_M_RD;
	msg.length 	= 	size;
	msg.buffer 	= 	(uint8_t *)data;
	xfer.msgv 	= 	&msg;
	xfer.msgc 	= 	1;
	_retry 		= 	0;
	while (ioctl(fd, I2CIOC_TRANSFER_NOIRQ, &xfer) < 0) {
		usleep(10000);	/* Waiting for device response */
		_retry1++;
		if (_retry1 > I2C_RETRY_COUNT)
			break;
		goto again;
	}

	if (_retry1 > I2C_RETRY_COUNT) {
		perror( "i2c read" );
		return -1;
	}

	return size;
#else
again:
	msg.addr 	= 	BR2_PACKAGE_HSVC_NETMGR_ICAR_I2C_DEV_ADDR;
	msg.flags 	= 	0;
	msg.length 	= 	1;
	msg.buffer 	= 	(uint8_t *)&addr;
	xfer.msgv 	= 	&msg;
	xfer.msgc 	= 	1;
	while (ioctl(fd, I2CIOC_TRANSFER, &xfer) < 0) {
		usleep(10000);	/* Waiting for device response */
		_retry++;
		if (_retry > I2C_RETRY_COUNT)
			break;
	}

	if ( _retry > I2C_RETRY_COUNT ) {
		perror("i2c write");
		return -1;
	}

	usleep(3000);

	msg.addr 	= 	BR2_PACKAGE_HSVC_NETMGR_ICAR_I2C_DEV_ADDR;
	msg.flags 	= 	I2C_M_RD;
	msg.length 	= 	size;
	msg.buffer 	= 	(uint8_t *)data;
	xfer.msgv 	= 	&msg;
	xfer.msgc 	= 	1;
	_retry 		= 	0;
	while (ioctl(fd, I2CIOC_TRANSFER, &xfer) < 0) {
		usleep(10000);	/* Waiting for device response */
		_retry1++;
		if (_retry1 > I2C_RETRY_COUNT)
			break;
		goto again;
	}

	if (_retry1 > I2C_RETRY_COUNT) {
		perror( "i2c read" );
		return -1;
	}

	return size;
#endif
}

int CastIcarI2cWrite(int fd, char addr, char *data, int size)
{
	char _buf[1 + size];
	int _retry = 0;

	_buf[0] = addr;
	memcpy(_buf + 1, data, size);

	int ret = 0;
	struct i2c_transfer_s xfer;
	struct i2c_msg_s i2c_msg_write;

	if (fd < 0) {
		printf("I2C not open");
		return -1;
	}

	i2c_msg_write.addr 		= 	BR2_PACKAGE_HSVC_NETMGR_ICAR_I2C_DEV_ADDR;
	i2c_msg_write.flags 	= 	0x0;
	i2c_msg_write.buffer 	= 	(uint8_t *)_buf;
	i2c_msg_write.length 	= 	size + 1;
	xfer.msgv 				= 	&i2c_msg_write;
	xfer.msgc 				= 	1;
	while (ioctl(fd, I2CIOC_TRANSFER_NOIRQ, &xfer) < 0) {
		usleep(10000);
		_retry	++;
		if (_retry  > I2C_RETRY_COUNT)
			break;
	}

	if (_retry > I2C_RETRY_COUNT) {
		perror("i2c write");
		return -1;
	}

	usleep(10000);
	return size + 1;
}
