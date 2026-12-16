#include <stdint.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <kernel/delay.h>
#include <kernel/lib/console.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>
#include <kernel/lib/console.h>

#include <hcuapi/iocbase.h>

#include <hudi/hudi_com.h>
#include <hudi/hudi_flash.h>

#define FLASH_ID_VEN25QH128A 0x1c7018
#define FLASH_ID_FM25W128 0xa12818

static void dump_hex(const char *str, unsigned char *data, unsigned int len)
{
	unsigned int i;

	printf("%s:", str);

	for (i = 0; i < len; i++) {
		if (i % 32 == 0) {
			printf("\n");
		}
		printf("%.2x ", data[i]);
	}
	printf("\n");
}

static void print_help(void)
{
	printf("flash_hudi_support_test [-l]\n");
	printf("\t-l\tlock OTP after read/write test, default not lock\n");
	printf("\t-h\tshow this help\n");
}

int flash_hudi_support_test(int argc, char *argv[])
{
	int ret = 0;
	unsigned int flash_id = 0;
	unsigned int uid_len = 16;

	hudi_handle hdl = NULL;
	unsigned char uid[16] = { 0 };
	static unsigned char otp[1024] = { 0 };
	static unsigned char otp_write[1024] = { 0 };
	int i = 0;
	int lock_otp = 0;
	int otp_reg_count = 3;
	unsigned int otp_read_len = 32;
	unsigned int otp_readback_len = 128;
	unsigned int otp_write_len = 128;
	int bank_index;
	hudi_flash_otp_reg_e bank;
	char ch;

	opterr = 0;
	optind = 0;

	while ((ch = getopt(argc, argv, "hl")) != EOF) {
		switch (ch) {
		case 'h':
			print_help();
			return 0;
		case 'l':
			lock_otp = 1;
			break;
		default:
			printf("Invalid parameter %c\r\n", ch);
			print_help();
			return -1;
		}
	}

	if (0 != hudi_flash_open(&hdl, HUDI_FLASH_TYPE_NOR)) {
		printf("hudi flash open fail\n");
		return -1;
	}

	bool otp_lock = 0;

	if (0 == hudi_flash_id_read(hdl, &flash_id)) {
		printf("flash id = 0x%x\n", flash_id);
		if (FLASH_ID_VEN25QH128A == flash_id)
			otp_reg_count = 1;
		else if (FLASH_ID_FM25W128 == flash_id) {
			otp_reg_count = 1;
			otp_read_len = sizeof(otp);
			otp_readback_len = sizeof(otp);
			otp_write_len = sizeof(otp_write);
		}
	}

	for (bank_index = 0; bank_index < otp_reg_count; bank_index++) {
		bank = HUDI_FLASH_OTP_REG1 + bank_index;
		otp_lock = 0;
		hudi_flash_otp_lock_get(hdl, bank, &otp_lock);
		printf("otp area %d lock = %d\n", bank, otp_lock);
	}

	hudi_flash_uid_read(hdl, uid, &uid_len);
	dump_hex("uid", uid, uid_len);

	for (bank_index = 0; bank_index < otp_reg_count; bank_index++) {
		bank = HUDI_FLASH_OTP_REG1 + bank_index;
		hudi_flash_otp_read(hdl, bank, 0, otp, otp_read_len);
		dump_hex("otp", otp, otp_read_len);

		if (FLASH_ID_FM25W128 == flash_id) {
			// The secured OTP erase clears the whole region, so write a full image.
			for (i = 0; i < (int)otp_write_len; i++)
				otp_write[i] = i & 0xff;

			hudi_flash_otp_write(hdl, bank, 0, otp_write, otp_write_len);
			memset(otp, 0, sizeof(otp));
			hudi_flash_otp_read(hdl, bank, 0, otp, otp_readback_len);
		} else {
			memset(otp, 0, 128);

			for (i = 0; i < 128; i++)
				otp[i] = i;

			hudi_flash_otp_write(hdl, bank, 0x00, otp, 128);
			memset(otp, 0, 128);
			hudi_flash_otp_read(hdl, bank, 0, otp, 128);
		}
		printf("otp%d", bank);
		dump_hex("", otp, otp_readback_len);
	}

	if (lock_otp) {
		for (bank_index = 0; bank_index < otp_reg_count; bank_index++) {
			bank = HUDI_FLASH_OTP_REG1 + bank_index;
			ret = hudi_flash_otp_lock(hdl, bank);
			printf("lock otp area %d ret = %d\n", bank, ret);
		}

		for (bank_index = 0; bank_index < otp_reg_count; bank_index++) {
			bank = HUDI_FLASH_OTP_REG1 + bank_index;
			otp_lock = 0;
			hudi_flash_otp_lock_get(hdl, bank, &otp_lock);
			printf("otp area %d lock = %d\n", bank, otp_lock);
		}
	}

	hudi_flash_close(hdl);

	return 0;
}

CONSOLE_CMD(flash_hudi_support_test,NULL,flash_hudi_support_test,CONSOLE_CMD_MODE_SELF,"flash hudi support cmd")
