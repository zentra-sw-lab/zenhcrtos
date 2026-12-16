#include <stdio.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <pthread.h>
#ifdef __HCRTOS__
#include <nuttx/i2c/i2c_master.h>
#else
#include <linux/i2c-dev.h>
#endif
#include <hsvc_com_inner.h>
#include "cast_icar_i2c.h"

#define DEV_VERSION_REG_ADDR                    0X00
#define ACCES_CERTIFICATE_START_PAGE_SIZE       128
#define ACCES_CERTIFICATE_DATA_LEN_REG_ADDR     0X0030
#define ACCES_CERTIFICATE_DATA_LEN_REG_SIZE     2
#define ACCES_CERTIFICATE_NUM_PAGES             15
#define ACCES_CERTIFICATE_START_PAGE_REG_ADDR   0X0031
#define USLEEP_TIME                             (10000)
#define CHALLENGE_DATA_LEN_REG_ADDR             0X0020
#define CHALLENGE_DATA_LEN_SIZE                 2
#define CHALLENGE_DATA_REG_ADDR                 0X0021
#define CHALLENGE_DATA_SIZE_MAX                 128
#define AUTH_CONTROL_STATUS_REG_ADDR            0X0010
#define AUTH_CONTROL_STATUS_SIZE                1
#define ERROR_CODE_REG_ADDR                     0X0005
#define ERROR_CODE_REG_SIZE                     1
#define SIG_DATA_LEN_REG_ADDR                   0X0011
#define SIG_DATA_LEN_REG_SIZE                   2
#define SIG_DATA_REG_ADDR                       0X0012
#define SIG_DATA_REG_SIZE                       128
#define AUTH_CONTROL_GENERATE_SIGNATURE         1
#define AUTH_FLAG_ERROR                         0x80

#define min(a, b)        ((a) < (b) ? (a) : (b))

static int g_protocalVersion = 0;
static pthread_mutex_t g_cpMutex = PTHREAD_MUTEX_INITIALIZER;

static void dumpHex(char *prefix, unsigned char *buf, int len)
{
	printf("[%s %d]:", prefix, len);
	int i = 0;

	for (i = 0; i < len; i ++) {
		if (0 == i % 32) {
			printf("\n");
		}
		if (i == len) {
			break;
		}
		printf("%.2x ", buf[i]);
	}
	printf("\n");
}

int CastIcarCP3959DevOpen(char *dev)
{
	int fd = open(dev, O_RDWR);
	if (fd < 0) {
		printf("open %s error.\n", dev);
	}

	return fd;
}

int CastIcarCP3959DevClose(int fd)
{
	if (fd > 0) {
		close(fd);
	}

	return 0;
}

int CastIcarCP3959DeviceInfoGet(int fd, char *buf, int readSize)
{
	char addr = DEV_VERSION_REG_ADDR;

	pthread_mutex_lock(&g_cpMutex);

	if (CastIcarI2cRead(fd, addr, buf, readSize) < 0) {
		pthread_mutex_unlock(&g_cpMutex);
		return -1;
	}

	dumpHex("Device Info", buf, readSize);
	g_protocalVersion = buf[2];
	pthread_mutex_unlock(&g_cpMutex);

	return 0;
}

int CastIcarCP3959CertificateGet(int fd, char **certData, int *certSize)
{
	int ret, j, count = 0;
	char address = 0;
	unsigned short dataSize = 0;
	char rxBuf[ACCES_CERTIFICATE_START_PAGE_SIZE];

	address = ACCES_CERTIFICATE_DATA_LEN_REG_ADDR;
	dataSize = ACCES_CERTIFICATE_DATA_LEN_REG_SIZE;

	pthread_mutex_lock(&g_cpMutex);

	if (CastIcarI2cRead(fd, address, rxBuf, dataSize) < 0) {
		pthread_mutex_unlock(&g_cpMutex);
		return -1;
	}

	dataSize = (rxBuf[0] << 8) | (0x00FF & rxBuf[1]);
	if (dataSize > 0) {
		*certData = malloc(dataSize);
		if (*certData == NULL) {
			printf("%s malloc error.\n", __func__);
			pthread_mutex_unlock(&g_cpMutex);
			return -1;
		}
	}

	for (j = 0; j < ACCES_CERTIFICATE_NUM_PAGES; j++) {
		int readSize = min(dataSize - count, ACCES_CERTIFICATE_START_PAGE_SIZE);
		if (readSize < 1)
			break;
		address = ACCES_CERTIFICATE_START_PAGE_REG_ADDR + j;
		if (CastIcarI2cRead(fd, address, rxBuf, readSize) < 0) {
			pthread_mutex_unlock(&g_cpMutex);
			return -1;
		}

		memcpy(*certData + count, rxBuf, readSize);
		count += readSize;
	}

	*certSize = count;
	pthread_mutex_unlock(&g_cpMutex);
	return 0;
}

int CastIcarCP3959SignatureGet(int fd, char *challengeData, int challengeLen, char **signData, int *signSize)
{
	int ret = 0, i;
	unsigned short dataSize, len;
	char addr;
	unsigned char buf[128];

	pthread_mutex_lock(&g_cpMutex);

	if (g_protocalVersion != 3) {
		/* Writing challenge length to Cp */
		addr = CHALLENGE_DATA_LEN_REG_ADDR;
		dataSize = CHALLENGE_DATA_LEN_SIZE;
		len = challengeLen;
		buf[1] = len & 0x00FF;
		buf[0] = (len & 0xFF00) >> 8;
		ret = CastIcarI2cWrite(fd, addr, buf, dataSize);
		if (ret < 0) {
			printf("%s %d error.\n", __func__, __LINE__);
			pthread_mutex_unlock(&g_cpMutex);
			return ret;
		}
	}

	/* Wring challenge data to CP */
	addr = CHALLENGE_DATA_REG_ADDR;
	dataSize = challengeLen;
	memcpy(buf, challengeData, challengeLen);
	ret = CastIcarI2cWrite(fd, addr, buf, dataSize);
	if (ret < 0) {
		printf("%s %d error.\n", __func__, __LINE__);
		pthread_mutex_unlock(&g_cpMutex);
		return ret;
	}

	if (g_protocalVersion != 3) {
		addr = SIG_DATA_LEN_REG_ADDR;
		dataSize = SIG_DATA_LEN_REG_SIZE;
		buf[1] = 0x80;
		buf[0] = 0x00;
		ret = CastIcarI2cWrite(fd, addr, buf, dataSize);
		if (ret < 0) {
			printf("%s %d error.\n", __func__, __LINE__);
			pthread_mutex_unlock(&g_cpMutex);
			return ret;
		}
	}

	addr = AUTH_CONTROL_STATUS_REG_ADDR;
	dataSize = AUTH_CONTROL_STATUS_SIZE;
	buf[0] = 0x01;
	ret = CastIcarI2cWrite(fd, addr, buf, dataSize);
	if (ret < 0) {
		printf("%s %d error.\n", __func__, __LINE__);
		pthread_mutex_unlock(&g_cpMutex);
		return ret;
	}

	i = 0;
	ret = 0;
	while (i < 50) {
		short status = 0;
		short err = 0;
		char reg;
		usleep(10000);
		ret = CastIcarI2cRead(fd, addr, buf, dataSize);
		if (ret <= 0) {
			++i;
			continue;
		}
		reg = buf[0];
		err = (reg >> 7) & 0x01;
		status = (reg >> 4) & 0x07;
		if (err == 1 && status == 0) {
			addr = ERROR_CODE_REG_ADDR;
			dataSize = ERROR_CODE_REG_SIZE;
			ret = CastIcarI2cRead(fd, addr, buf, dataSize); // change code for StaticAnalysis
			if (ret < 0) {
				printf("%s %d error.\n", __func__, __LINE__);
			}
			break;
		}
		if (err == 0 && status == 1) {
			//ret = 1;                        change code for StaticAnalysis
			break;
		}
		i++;
	}

	addr = SIG_DATA_LEN_REG_ADDR;
	dataSize = SIG_DATA_LEN_REG_SIZE;
	ret = CastIcarI2cRead(fd, addr, buf, dataSize);
	if (ret < 0) {
		printf("%s %d error.\n", __func__, __LINE__);
		pthread_mutex_unlock(&g_cpMutex);
		return ret;
	}
	dataSize = ((0x0000 | buf[0]) << 8) | (0x0000 | buf[1]);
	if (dataSize > SIG_DATA_REG_SIZE)
		dataSize = SIG_DATA_REG_SIZE;

	addr = SIG_DATA_REG_ADDR;
	ret = CastIcarI2cRead(fd, addr, buf, dataSize);
	if (ret < 0) {
	    printf("%s %d error.\n", __func__, __LINE__);
	    pthread_mutex_unlock(&g_cpMutex);
	    return ret;
	}

	if (ret > 0) {
		*signData = malloc(dataSize);
		if (*signData == NULL) {
			pthread_mutex_unlock(&g_cpMutex);
			return -1;
		}

	    memcpy(*signData, buf, dataSize);
	    *signSize = dataSize;
	}

	printf("CP sign done.\n");
	pthread_mutex_unlock(&g_cpMutex);
	return 0;
}

#if 0
static int CastIcarCertTest(int argc, char *argv[])
{
	int fd;
	char *data;
	int len;
	char devInfo[8];

	fd = CastIcarCP3959DevOpen(CONFIG_HSVC_NETMGR_ICAR_I2C_DEV);
	CastIcarCP3959DeviceInfoGet(fd, devInfo, sizeof(devInfo));
	CastIcarCP3959CertificateGet(fd, &data, &len);
	CastIcarCP3959DevClose(fd);
	dumpHex("certdata", data, len);
	return 0;
}

static int CastIcarSignTest(int argc, char *argv[])
{
	int fd;
	char *data;
	int len;
	char devInfo[8];
	char challendata[20] = {0xd0, 0x89, 0x86, 0x01, 0xe5, 0x7c, 0x47, 0x36, 0xbd, 0xca, 0x2c, 0xa9, 0x6d, 0xb6, 0x6c, 0x61, 0x01, 0x2c, 0xf7, 0xc0};

	fd = CastIcarCP3959DevOpen(CONFIG_HSVC_NETMGR_ICAR_I2C_DEV);
	CastIcarCP3959DeviceInfoGet(fd, devInfo, sizeof(devInfo));
	CastIcarCP3959SignatureGet(fd, challendata, sizeof(challendata), &data, &len);
	CastIcarCP3959DevClose(fd);
	dumpHex("signature", data, len);
	return 0;
}

#include <kernel/lib/console.h>
CONSOLE_CMD(icar, NULL, NULL, CONSOLE_CMD_MODE_SELF, "icar")
CONSOLE_CMD(cert_test, "icar", CastIcarCertTest, CONSOLE_CMD_MODE_SELF, "icar cert test")
CONSOLE_CMD(sign_test, "icar", CastIcarSignTest, CONSOLE_CMD_MODE_SELF, "icar sign test")
#endif
