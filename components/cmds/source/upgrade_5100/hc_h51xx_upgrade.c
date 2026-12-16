#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <hcuapi/sci.h>
#include <sys/ioctl.h>
	
#include <kernel/delay.h>
#include <kernel/lib/console.h>
#include "hc_h51xx.h"	
	  
	 
static inline unsigned int h5100_prog_get_tick(void)
{
    unsigned int cur_tick = 0;
    struct timespec time;

    clock_gettime(CLOCK_REALTIME, &time);

    cur_tick = (time.tv_sec * 1000) + (time.tv_nsec / 1000000);

    return cur_tick;
}


int burn_h5100(int argc, char *argv[])
{
	FILE *fp = NULL;
	int file_len = 0, j = 0;
	int ret = 0;
	unsigned char *fw_buf = NULL;
	unsigned int time1, time2;

	fp = fopen("/media/sda1/hi5100a.bin", "r");
	if (fp == NULL) {
		printf("open hi5100a.bin file fail\n");
		return -1;
	}

	time1 = h5100_prog_get_tick();
	printf("prog start time: %d\n", time1);

	fseek(fp, 0L, SEEK_END);
	file_len = ftell(fp);

	fw_buf = (unsigned char *)malloc(file_len+10);
	if (fw_buf == NULL) {
		printf("Cannot malloc buf for firmware\n");
		return -1;
	}

	fseek(fp, 0L, SEEK_SET);
	memset(fw_buf, 0, file_len);
	fread(fw_buf, file_len, 1, fp);
	printf("firmware Size = %d\n", file_len);

	if(hc_h51xx_preboot_burn() != 0){
		free(fw_buf);
		fclose(fp);
		printf("burn preboot data fail\n");
		return -1;
	}
	else{
		printf("start burn firmware ...\n");
        usleep(25 * 1000);

        if (hc_h51xx_data_burn(fw_buf, file_len) != 0){
            printf("burn firmware data fail\n");
            return -703;
        }

        printf("Program %d bytes firmware success\n", file_len);
	}
	
	time2 = h5100_prog_get_tick();
	printf("prog end time: %d\n", time2);
	
	free(fw_buf);
	fclose(fp);

	return 0;
}




CONSOLE_CMD(h5100_upgrade, NULL, burn_h5100, CONSOLE_CMD_MODE_SELF, "h5100");

