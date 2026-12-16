#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <hcuapi/sci.h>
#include <sys/ioctl.h>
#include <kernel/io.h>

#include <inttypes.h>
#include <kernel/delay.h>
#include <kernel/lib/console.h>	
	  	 
static int bw_moniter(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	int i = 0;
	int interval = 0;
	int second = 0;
	int ddr_fre = 0;
	uint64_t total_temp = 0;
	uint64_t total_rw[8] = {0};

	uint32_t temp = 0, temp1 = 0;	
	uint64_t total_WR_counter[2] = {0};
	uint32_t total_clock_counter = 0;

	uint32_t Master0_3_RW_counter[8] = {0};
	uint32_t Master4_7_RW_counter[8] = {0};
	uint32_t Master8_11_RW_counter[8] = {0};
	uint32_t Master12_15_RW_counter[8] = {0};
	uint32_t Master16_19_RW_counter[8] = {0};
	uint32_t Master20_23_RW_counter[8] = {0};
	uint32_t Master24_27_RW_counter[8] = {0};
	uint32_t Master28_31_RW_counter[8] = {0};

	if (argc < 3) {
		printf("Usage: moniter [ddr frequency = 1333MHz] [pre-interval time = 1s]\n");
		printf("ie: moniter 1333 2\n");
		return 0;
	}

	printf("ddr frequency %d\n", atoi(argv[1]));
	printf("Performance BW moniter time %d s\n", atoi(argv[2]));

	ddr_fre = atoi(argv[1]);
	second = atoi(argv[2]);
	//while(1){
	interval = ddr_fre*1000000/4*second/1024;

	printf("\r\n");
	printf("Pre-interval set 0x%x\n", interval);
	REG32_WRITE(0xb8801940, 0xc0000000|interval);
 
	REG32_WRITE(0xb8801900, 0x0f006000);

	printf("wait for %d s\n", 2*second);
	msleep(2*second*1000);

	// stop moniter
	REG32_WRITE(0xb8801900, 0x0f005000);

	temp = REG32_READ(0xb8801908);
	total_WR_counter[0] = REG32_READ(0xb8801904);
	total_WR_counter[0] = ((total_WR_counter[0]&0xff)<<32)|temp;
	printf("total write counter %"PRIu64"\n", total_WR_counter[0]);

	temp = REG32_READ(0xb880190c);
	total_WR_counter[1] = REG32_READ(0xb8801904);
	total_WR_counter[1] = ((total_WR_counter[1]&0xff00)<<24)|temp;
	printf("total read counter %"PRIu64"\n", total_WR_counter[1]);

	total_clock_counter = REG32_READ(0xb8801910);


	temp = REG32_READ(0xb8801900)&0xfff0ffff;
	REG32_WRITE(0xb8801900, temp);//0xb8801900[19:16]=0
	for(i=0; i<4; i++){
		Master0_3_RW_counter[i] = REG32_READ(0xb8801918+i*4);
		Master0_3_RW_counter[i+4] = REG32_READ(0xb880192C+i*4);
	}

	temp = REG32_READ(0xb8801900)&0xfff0ffff;
	REG32_WRITE(0xb8801900, temp|0x10000);//0xb8801900[19:16]=1
	for(i=0; i<4; i++){
		Master4_7_RW_counter[i] = REG32_READ(0xb8801918+i*4);
		Master4_7_RW_counter[i+4] = REG32_READ(0xb880192C+i*4);
	}

	temp = REG32_READ(0xb8801900)&0xfff0ffff;
	REG32_WRITE(0xb8801900, temp|0x20000);//0xb8801900[19:16]=2
	for(i=0; i<4; i++){
		Master8_11_RW_counter[i] = REG32_READ(0xb8801918+i*4);
		Master8_11_RW_counter[i+4] = REG32_READ(0xb880192C+i*4);
	}

	temp = REG32_READ(0xb8801900)&0xfff0ffff;
	REG32_WRITE(0xb8801900, temp|0x30000);
	for(i=0; i<4; i++){
		Master12_15_RW_counter[i] = REG32_READ(0xb8801918+i*4);
		Master12_15_RW_counter[i+4] = REG32_READ(0xb880192C+i*4);
	}

	temp = REG32_READ(0xb8801900)&0xfff0ffff;
	REG32_WRITE(0xb8801900, temp|0x40000);
	for(i=0; i<4; i++){
		Master16_19_RW_counter[i] = REG32_READ(0xb8801918+i*4);
		Master16_19_RW_counter[i+4] = REG32_READ(0xb880192C+i*4);
	}

	temp = REG32_READ(0xb8801900)&0xfff0ffff;
	REG32_WRITE(0xb8801900, temp|0x50000);
	for(i=0; i<4; i++){
		Master20_23_RW_counter[i] = REG32_READ(0xb8801918+i*4);
		Master20_23_RW_counter[i+4] = REG32_READ(0xb880192C+i*4);
	}

	temp = REG32_READ(0xb8801900)&0xfff0ffff;
	REG32_WRITE(0xb8801900, temp|0x60000);
	for(i=0; i<4; i++){
		Master24_27_RW_counter[i] = REG32_READ(0xb8801918+i*4);
		Master24_27_RW_counter[i+4] = REG32_READ(0xb880192C+i*4);
	}

	temp = REG32_READ(0xb8801900)&0xfff0ffff;
	REG32_WRITE(0xb8801900, temp|0x70000);
	for(i=0; i<4; i++){
		Master28_31_RW_counter[i] = REG32_READ(0xb8801918+i*4);
		Master28_31_RW_counter[i+4] = REG32_READ(0xb880192C+i*4);
	}

	temp1 = second*1000;
	temp = second*1000000;
	printf("total write counter %"PRIu64"MB\n", total_WR_counter[0]/temp);
	printf("total read counter %"PRIu64"MB\n", total_WR_counter[1]/temp);
	printf("total clock counter %"PRIu32"MB\n", total_clock_counter/temp);

	printf("\r\n");
	
	for(i=0; i<4; i++){
		printf("Master%d read counter %"PRIu32"MB\n", i, Master0_3_RW_counter[i]/temp);
		printf("Master%d write counter %"PRIu32"MB\n", i, Master0_3_RW_counter[i+4]/temp);
	}

	for(i=0; i<4; i++){
		printf("Master%d read counter %"PRIu32"MB\n", i+4, Master4_7_RW_counter[i]/temp);
		printf("Master%d write counter %"PRIu32"MB\n", i+4, Master4_7_RW_counter[i+4]/temp);
	}

	for(i=0; i<4; i++){
		printf("Master%d read counter %"PRIu32"MB\n", i+8, Master8_11_RW_counter[i]/temp);
		printf("Master%d write counter %"PRIu32"MB\n", i+8, Master8_11_RW_counter[i+4]/temp);
	}

	for(i=0; i<4; i++){
		printf("Master%d read counter %"PRIu32"MB\n", i+12, Master12_15_RW_counter[i]/temp);
		printf("Master%d write counter %"PRIu32"MB\n", i+12, Master12_15_RW_counter[i+4]/temp);
	}

	for(i=0; i<4; i++){
		printf("Master%d read counter %"PRIu32"MB\n", i+16, Master16_19_RW_counter[i]/temp);
		printf("Master%d write counter %"PRIu32"MB\n", i+16, Master16_19_RW_counter[i+4]/temp);
	}

	for(i=0; i<4; i++){
		printf("Master%d read counter %"PRIu32"MB\n", i+20, Master20_23_RW_counter[i]/temp);
		printf("Master%d write counter %"PRIu32"MB\n", i+20, Master20_23_RW_counter[i+4]/temp);
	}

	for(i=0; i<4; i++){
		printf("Master%d read counter %"PRIu32"MB\n", i+24, Master24_27_RW_counter[i]/temp);
		printf("Master%d write counter %"PRIu32"MB\n", i+24, Master24_27_RW_counter[i+4]/temp);
	}

	for(i=0; i<4; i++){
		printf("Master%d read counter %"PRIu32"MB\n", i+28, Master28_31_RW_counter[i]/temp);
		printf("Master%d write counter %"PRIu32"MB\n", i+28, Master28_31_RW_counter[i+4]/temp);
	}

	printf("\r\n");
	
#if defined(CONFIG_SOC_HC17XX)
	total_temp = Master0_3_RW_counter[0] + Master0_3_RW_counter[4];
	printf("MCPU RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master0_3_RW_counter[1] + Master0_3_RW_counter[5];
	printf("HCPU RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master0_3_RW_counter[2] + Master0_3_RW_counter[6]+
				Master0_3_RW_counter[3] + Master0_3_RW_counter[7]+
				Master24_27_RW_counter[2] + Master24_27_RW_counter[6];
	printf("DE RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master4_7_RW_counter[0] + Master4_7_RW_counter[4]+
				Master4_7_RW_counter[1] + Master4_7_RW_counter[5]+
				Master4_7_RW_counter[3] + Master4_7_RW_counter[7];
	printf("VE RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master4_7_RW_counter[2] + Master4_7_RW_counter[6];
	printf("AUDIO RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master12_15_RW_counter[1] + Master12_15_RW_counter[5];
	printf("SDMMC1 RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master8_11_RW_counter[0] + Master8_11_RW_counter[4];
	printf("GE RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master12_15_RW_counter[0] + Master12_15_RW_counter[4];
	printf("TSDMA RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master12_15_RW_counter[2] + Master12_15_RW_counter[6];
	printf("HCDMA RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master8_11_RW_counter[1] + Master8_11_RW_counter[5];
	printf("USB0 RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master20_23_RW_counter[2] + Master20_23_RW_counter[6];
	printf("USB1 RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master16_19_RW_counter[2] + Master16_19_RW_counter[6];
	printf("VIN RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master8_11_RW_counter[3] + Master8_11_RW_counter[7];
	printf("SDMMC0 RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master20_23_RW_counter[1] + Master20_23_RW_counter[5];
	printf("EMAC RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master24_27_RW_counter[1] + Master24_27_RW_counter[5];
	printf("SPIM0 RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master28_31_RW_counter[2] + Master28_31_RW_counter[6];
	printf("VID_CVBS RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master24_27_RW_counter[3] + Master24_27_RW_counter[7];
	printf("H265 RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master28_31_RW_counter[3] + Master28_31_RW_counter[7];
	printf("VID_HDMI RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master16_19_RW_counter[0] + Master16_19_RW_counter[4];
	printf("CRYDSC RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master16_19_RW_counter[1] + Master16_19_RW_counter[5];
	printf("FLASH RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master8_11_RW_counter[2] + Master8_11_RW_counter[6];
	printf("H264ENC RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = 0;
	memset(total_rw, 0, 8);
	for(i=0; i<8; i++){
		total_rw[0] += Master0_3_RW_counter[i];
		total_rw[1] += Master4_7_RW_counter[i];
		total_rw[2] += Master8_11_RW_counter[i];
		total_rw[3] += Master12_15_RW_counter[i];
		total_rw[4] += Master16_19_RW_counter[i];
		total_rw[5] += Master20_23_RW_counter[i];
		total_rw[6] += Master24_27_RW_counter[i];
		total_rw[7] += Master28_31_RW_counter[i];
	}
	
	total_temp = total_rw[0]+total_rw[1]+total_rw[2]+total_rw[3]+
				total_rw[4]+total_rw[5]+total_rw[6]+total_rw[7];
	printf("TOTAL %"PRIu64"MB\n", total_temp/temp);
	
#else// defined(CONFIG_SOC_HC16XX) 	
	total_temp = Master0_3_RW_counter[0] + Master0_3_RW_counter[4];
	printf("MCPU RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master0_3_RW_counter[1] + Master0_3_RW_counter[5];
	printf("HCPU RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master0_3_RW_counter[2] + Master0_3_RW_counter[6]+
				Master0_3_RW_counter[3] + Master0_3_RW_counter[7]+
				Master16_19_RW_counter[3] + Master16_19_RW_counter[7]+
				Master20_23_RW_counter[0] + Master20_23_RW_counter[4];
	printf("FXD RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master4_7_RW_counter[0] + Master4_7_RW_counter[4]+
				Master4_7_RW_counter[1] + Master4_7_RW_counter[5]+
				Master4_7_RW_counter[3] + Master4_7_RW_counter[7];
	printf("VE RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master4_7_RW_counter[2] + Master4_7_RW_counter[6];
	printf("AUDIO RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master12_15_RW_counter[1] + Master12_15_RW_counter[5]+
				Master12_15_RW_counter[2] + Master12_15_RW_counter[6];
	printf("DE RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master8_11_RW_counter[0] + Master8_11_RW_counter[4];
	printf("GE RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master12_15_RW_counter[0] + Master12_15_RW_counter[4];
	printf("TSDMA RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master8_11_RW_counter[1] + Master8_11_RW_counter[5];
	printf("USB0 RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master20_23_RW_counter[2] + Master20_23_RW_counter[6];
	printf("USB1 RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master20_23_RW_counter[3] + Master20_23_RW_counter[7];
	printf("VIN RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master16_19_RW_counter[2] + Master16_19_RW_counter[6];
	printf("JENC RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master24_27_RW_counter[2] + Master24_27_RW_counter[6]+
				Master24_27_RW_counter[3] + Master24_27_RW_counter[7]+
				Master28_31_RW_counter[0] + Master28_31_RW_counter[4]+
				Master28_31_RW_counter[1] + Master28_31_RW_counter[5];
	printf("4k RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master8_11_RW_counter[3] + Master8_11_RW_counter[7];
	printf("SDIO RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master20_23_RW_counter[1] + Master20_23_RW_counter[5];
	printf("ETH_MAC RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master24_27_RW_counter[1] + Master24_27_RW_counter[5];
	printf("SPI RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master28_31_RW_counter[2] + Master28_31_RW_counter[6];
	printf("VID_CVBS RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master28_31_RW_counter[3] + Master28_31_RW_counter[7];
	printf("VID_HDMI RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master16_19_RW_counter[0] + Master16_19_RW_counter[4];
	printf("DSC RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master16_19_RW_counter[1] + Master16_19_RW_counter[5];
	printf("FLASH RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master24_27_RW_counter[0] + Master24_27_RW_counter[4];
	printf("NF RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master8_11_RW_counter[2] + Master8_11_RW_counter[6];
	printf("SG RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master12_15_RW_counter[3] + Master12_15_RW_counter[7];
	printf("TSG RW counter %"PRIu64"KB\n", total_temp/temp1);
#endif
	//}

	return 0;
}

static int lood_moniter(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	int i = 0;
	int interval = 0;
	int second = 0;
	int ddr_fre = 0;
	uint64_t total_temp = 0;
	uint64_t total_rw[8] = {0};

	uint32_t temp = 0, temp1 = 0;	
	uint64_t total_WR_counter[2] = {0};
	uint32_t total_clock_counter = 0;

	uint32_t Master0_3_RW_counter[8] = {0};
	uint32_t Master4_7_RW_counter[8] = {0};
	uint32_t Master8_11_RW_counter[8] = {0};
	uint32_t Master12_15_RW_counter[8] = {0};
	uint32_t Master16_19_RW_counter[8] = {0};
	uint32_t Master20_23_RW_counter[8] = {0};
	uint32_t Master24_27_RW_counter[8] = {0};
	uint32_t Master28_31_RW_counter[8] = {0};

	if (argc < 3) {
		printf("Usage: moniter [ddr frequency = 1333MHz] [pre-interval time = 1s]\n");
		printf("ie: moniter 1333 2\n");
		return 0;
	}

	printf("ddr frequency %d\n", atoi(argv[1]));
	printf("Performance BW moniter time %d s\n", atoi(argv[2]));

	ddr_fre = atoi(argv[1]);
	second = atoi(argv[2]);
	while(1){
	interval = ddr_fre*1000000/4*second/1024;

	printf("\r\n");
	printf("Pre-interval set 0x%x\n", interval);
	REG32_WRITE(0xb8801940, 0xc0000000|interval);
 
	REG32_WRITE(0xb8801900, 0x0f006000);

	printf("wait for %d s\n", 2*second);
	msleep(2*second*1000);

	// stop moniter
	REG32_WRITE(0xb8801900, 0x0f005000);

	temp = REG32_READ(0xb8801908);
	total_WR_counter[0] = REG32_READ(0xb8801904);
	total_WR_counter[0] = ((total_WR_counter[0]&0xff)<<32)|temp;
	printf("total write counter %"PRIu64"\n", total_WR_counter[0]);

	temp = REG32_READ(0xb880190c);
	total_WR_counter[1] = REG32_READ(0xb8801904);
	total_WR_counter[1] = ((total_WR_counter[1]&0xff00)<<24)|temp;
	printf("total read counter %"PRIu64"\n", total_WR_counter[1]);

	total_clock_counter = REG32_READ(0xb8801910);


	temp = REG32_READ(0xb8801900)&0xfff0ffff;
	REG32_WRITE(0xb8801900, temp);//0xb8801900[19:16]=0
	for(i=0; i<4; i++){
		Master0_3_RW_counter[i] = REG32_READ(0xb8801918+i*4);
		Master0_3_RW_counter[i+4] = REG32_READ(0xb880192C+i*4);
	}

	temp = REG32_READ(0xb8801900)&0xfff0ffff;
	REG32_WRITE(0xb8801900, temp|0x10000);//0xb8801900[19:16]=1
	for(i=0; i<4; i++){
		Master4_7_RW_counter[i] = REG32_READ(0xb8801918+i*4);
		Master4_7_RW_counter[i+4] = REG32_READ(0xb880192C+i*4);
	}

	temp = REG32_READ(0xb8801900)&0xfff0ffff;
	REG32_WRITE(0xb8801900, temp|0x20000);//0xb8801900[19:16]=2
	for(i=0; i<4; i++){
		Master8_11_RW_counter[i] = REG32_READ(0xb8801918+i*4);
		Master8_11_RW_counter[i+4] = REG32_READ(0xb880192C+i*4);
	}

	temp = REG32_READ(0xb8801900)&0xfff0ffff;
	REG32_WRITE(0xb8801900, temp|0x30000);
	for(i=0; i<4; i++){
		Master12_15_RW_counter[i] = REG32_READ(0xb8801918+i*4);
		Master12_15_RW_counter[i+4] = REG32_READ(0xb880192C+i*4);
	}

	temp = REG32_READ(0xb8801900)&0xfff0ffff;
	REG32_WRITE(0xb8801900, temp|0x40000);
	for(i=0; i<4; i++){
		Master16_19_RW_counter[i] = REG32_READ(0xb8801918+i*4);
		Master16_19_RW_counter[i+4] = REG32_READ(0xb880192C+i*4);
	}

	temp = REG32_READ(0xb8801900)&0xfff0ffff;
	REG32_WRITE(0xb8801900, temp|0x50000);
	for(i=0; i<4; i++){
		Master20_23_RW_counter[i] = REG32_READ(0xb8801918+i*4);
		Master20_23_RW_counter[i+4] = REG32_READ(0xb880192C+i*4);
	}

	temp = REG32_READ(0xb8801900)&0xfff0ffff;
	REG32_WRITE(0xb8801900, temp|0x60000);
	for(i=0; i<4; i++){
		Master24_27_RW_counter[i] = REG32_READ(0xb8801918+i*4);
		Master24_27_RW_counter[i+4] = REG32_READ(0xb880192C+i*4);
	}

	temp = REG32_READ(0xb8801900)&0xfff0ffff;
	REG32_WRITE(0xb8801900, temp|0x70000);
	for(i=0; i<4; i++){
		Master28_31_RW_counter[i] = REG32_READ(0xb8801918+i*4);
		Master28_31_RW_counter[i+4] = REG32_READ(0xb880192C+i*4);
	}

	temp1 = second*1000;
	temp = second*1000000;
	printf("total write counter %"PRIu64"MB\n", total_WR_counter[0]/temp);
	printf("total read counter %"PRIu64"MB\n", total_WR_counter[1]/temp);
	printf("total clock counter %"PRIu32"MB\n", total_clock_counter/temp);

	printf("\r\n");
	
	for(i=0; i<4; i++){
		printf("Master%d read counter %"PRIu32"MB\n", i, Master0_3_RW_counter[i]/temp);
		printf("Master%d write counter %"PRIu32"MB\n", i, Master0_3_RW_counter[i+4]/temp);
	}

	for(i=0; i<4; i++){
		printf("Master%d read counter %"PRIu32"MB\n", i+4, Master4_7_RW_counter[i]/temp);
		printf("Master%d write counter %"PRIu32"MB\n", i+4, Master4_7_RW_counter[i+4]/temp);
	}

	for(i=0; i<4; i++){
		printf("Master%d read counter %"PRIu32"MB\n", i+8, Master8_11_RW_counter[i]/temp);
		printf("Master%d write counter %"PRIu32"MB\n", i+8, Master8_11_RW_counter[i+4]/temp);
	}

	for(i=0; i<4; i++){
		printf("Master%d read counter %"PRIu32"MB\n", i+12, Master12_15_RW_counter[i]/temp);
		printf("Master%d write counter %"PRIu32"MB\n", i+12, Master12_15_RW_counter[i+4]/temp);
	}

	for(i=0; i<4; i++){
		printf("Master%d read counter %"PRIu32"MB\n", i+16, Master16_19_RW_counter[i]/temp);
		printf("Master%d write counter %"PRIu32"MB\n", i+16, Master16_19_RW_counter[i+4]/temp);
	}

	for(i=0; i<4; i++){
		printf("Master%d read counter %"PRIu32"MB\n", i+20, Master20_23_RW_counter[i]/temp);
		printf("Master%d write counter %"PRIu32"MB\n", i+20, Master20_23_RW_counter[i+4]/temp);
	}

	for(i=0; i<4; i++){
		printf("Master%d read counter %"PRIu32"MB\n", i+24, Master24_27_RW_counter[i]/temp);
		printf("Master%d write counter %"PRIu32"MB\n", i+24, Master24_27_RW_counter[i+4]/temp);
	}

	for(i=0; i<4; i++){
		printf("Master%d read counter %"PRIu32"MB\n", i+28, Master28_31_RW_counter[i]/temp);
		printf("Master%d write counter %"PRIu32"MB\n", i+28, Master28_31_RW_counter[i+4]/temp);
	}

	printf("\r\n");
	
#if defined(CONFIG_SOC_HC17XX)
	total_temp = Master0_3_RW_counter[0] + Master0_3_RW_counter[4];
	printf("MCPU RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master0_3_RW_counter[1] + Master0_3_RW_counter[5];
	printf("HCPU RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master0_3_RW_counter[2] + Master0_3_RW_counter[6]+
				Master0_3_RW_counter[3] + Master0_3_RW_counter[7]+
				Master24_27_RW_counter[2] + Master24_27_RW_counter[6];
	printf("DE RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master4_7_RW_counter[0] + Master4_7_RW_counter[4]+
				Master4_7_RW_counter[1] + Master4_7_RW_counter[5]+
				Master4_7_RW_counter[3] + Master4_7_RW_counter[7];
	printf("VE RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master4_7_RW_counter[2] + Master4_7_RW_counter[6];
	printf("AUDIO RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master12_15_RW_counter[1] + Master12_15_RW_counter[5];
	printf("SDMMC1 RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master8_11_RW_counter[0] + Master8_11_RW_counter[4];
	printf("GE RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master12_15_RW_counter[0] + Master12_15_RW_counter[4];
	printf("TSDMA RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master12_15_RW_counter[2] + Master12_15_RW_counter[6];
	printf("HCDMA RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master8_11_RW_counter[1] + Master8_11_RW_counter[5];
	printf("USB0 RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master20_23_RW_counter[2] + Master20_23_RW_counter[6];
	printf("USB1 RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master16_19_RW_counter[2] + Master16_19_RW_counter[6];
	printf("VIN RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master8_11_RW_counter[3] + Master8_11_RW_counter[7];
	printf("SDMMC0 RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master20_23_RW_counter[1] + Master20_23_RW_counter[5];
	printf("EMAC RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master24_27_RW_counter[1] + Master24_27_RW_counter[5];
	printf("SPIM0 RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master28_31_RW_counter[2] + Master28_31_RW_counter[6];
	printf("VID_CVBS RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master24_27_RW_counter[3] + Master24_27_RW_counter[7];
	printf("H265 RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master28_31_RW_counter[3] + Master28_31_RW_counter[7];
	printf("VID_HDMI RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master16_19_RW_counter[0] + Master16_19_RW_counter[4];
	printf("CRYDSC RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master16_19_RW_counter[1] + Master16_19_RW_counter[5];
	printf("FLASH RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master8_11_RW_counter[2] + Master8_11_RW_counter[6];
	printf("H264ENC RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = 0;
	memset(total_rw, 0, 8);
	for(i=0; i<8; i++){
		total_rw[0] += Master0_3_RW_counter[i];
		total_rw[1] += Master4_7_RW_counter[i];
		total_rw[2] += Master8_11_RW_counter[i];
		total_rw[3] += Master12_15_RW_counter[i];
		total_rw[4] += Master16_19_RW_counter[i];
		total_rw[5] += Master20_23_RW_counter[i];
		total_rw[6] += Master24_27_RW_counter[i];
		total_rw[7] += Master28_31_RW_counter[i];
	}
	
	total_temp = total_rw[0]+total_rw[1]+total_rw[2]+total_rw[3]+
				total_rw[4]+total_rw[5]+total_rw[6]+total_rw[7];
	printf("TOTAL %"PRIu64"MB\n", total_temp/temp);
	
#else// defined(CONFIG_SOC_HC16XX) 	
	total_temp = Master0_3_RW_counter[0] + Master0_3_RW_counter[4];
	printf("MCPU RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master0_3_RW_counter[1] + Master0_3_RW_counter[5];
	printf("HCPU RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master0_3_RW_counter[2] + Master0_3_RW_counter[6]+
				Master0_3_RW_counter[3] + Master0_3_RW_counter[7]+
				Master16_19_RW_counter[3] + Master16_19_RW_counter[7]+
				Master20_23_RW_counter[0] + Master20_23_RW_counter[4];
	printf("FXD RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master4_7_RW_counter[0] + Master4_7_RW_counter[4]+
				Master4_7_RW_counter[1] + Master4_7_RW_counter[5]+
				Master4_7_RW_counter[3] + Master4_7_RW_counter[7];
	printf("VE RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master4_7_RW_counter[2] + Master4_7_RW_counter[6];
	printf("AUDIO RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master12_15_RW_counter[1] + Master12_15_RW_counter[5]+
				Master12_15_RW_counter[2] + Master12_15_RW_counter[6];
	printf("DE RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master8_11_RW_counter[0] + Master8_11_RW_counter[4];
	printf("GE RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master12_15_RW_counter[0] + Master12_15_RW_counter[4];
	printf("TSDMA RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master8_11_RW_counter[1] + Master8_11_RW_counter[5];
	printf("USB0 RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master20_23_RW_counter[2] + Master20_23_RW_counter[6];
	printf("USB1 RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master20_23_RW_counter[3] + Master20_23_RW_counter[7];
	printf("VIN RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master16_19_RW_counter[2] + Master16_19_RW_counter[6];
	printf("JENC RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master24_27_RW_counter[2] + Master24_27_RW_counter[6]+
				Master24_27_RW_counter[3] + Master24_27_RW_counter[7]+
				Master28_31_RW_counter[0] + Master28_31_RW_counter[4]+
				Master28_31_RW_counter[1] + Master28_31_RW_counter[5];
	printf("4k RW counter %"PRIu64"MB\n", total_temp/temp);

	total_temp = Master8_11_RW_counter[3] + Master8_11_RW_counter[7];
	printf("SDIO RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master20_23_RW_counter[1] + Master20_23_RW_counter[5];
	printf("ETH_MAC RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master24_27_RW_counter[1] + Master24_27_RW_counter[5];
	printf("SPI RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master28_31_RW_counter[2] + Master28_31_RW_counter[6];
	printf("VID_CVBS RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master28_31_RW_counter[3] + Master28_31_RW_counter[7];
	printf("VID_HDMI RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master16_19_RW_counter[0] + Master16_19_RW_counter[4];
	printf("DSC RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master16_19_RW_counter[1] + Master16_19_RW_counter[5];
	printf("FLASH RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master24_27_RW_counter[0] + Master24_27_RW_counter[4];
	printf("NF RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master8_11_RW_counter[2] + Master8_11_RW_counter[6];
	printf("SG RW counter %"PRIu64"KB\n", total_temp/temp1);

	total_temp = Master12_15_RW_counter[3] + Master12_15_RW_counter[7];
	printf("TSG RW counter %"PRIu64"KB\n", total_temp/temp1);
#endif
	}

	return 0;
}



static int latpm_moniter(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	int i = 0;
	int interval = 0;
	int second = 0;
	int ddr_fre = 0;

	uint32_t temp = 0;	
	uint32_t LAT_PM_CNT[16] = {0};
	uint32_t ratio[5] = {0};

	if (argc < 3) {
		printf("Usage: latpm [ddr frequency = 800MHz] [pre-interval time = 100ms]\n");
		printf("ie: latpm 800 1\n");
		return 0;
	}

	printf("ddr frequency %d\n", atoi(argv[1]));
	printf("Performance latpm time %dms\n", atoi(argv[2])*100);

	ddr_fre = atoi(argv[1]);
	second = atoi(argv[2]);
	//while(1){
	interval = ddr_fre*1000000/4*second/1024;
	interval = interval/(100/second);

	printf("\r\n");
	printf("Pre-interval set 0x%x\n", interval);
	REG32_WRITE(0xb8801940, 0xc0000000|interval);

	
 	temp = REG32_READ(0xB8801004)&0xffff7fff;
	REG32_WRITE(0xB8801004, temp);

	REG32_WRITE(0xb8801900, 0x0f006000);

 	temp = REG32_READ(0xB8801004)|0x00008000;
	REG32_WRITE(0xB8801004, temp);


	printf("wait for %d s\n", 3*second);
	msleep(3*second*1000);

	// stop moniter
	REG32_WRITE(0xb8801900, 0x0f005000);

 	temp = REG32_READ(0xB8801004)&0xffff7fff;
	REG32_WRITE(0xB8801004, temp);

	for(i=0; i<16; i++){
		temp = REG32_READ(0xb8801900)&0xfff0ffff;
		REG32_WRITE(0xb8801900, temp|(i<<16));//0xb8801900[19:16]=1
		LAT_PM_CNT[i] = REG32_READ(0xb880193c);
	}

	printf("cpu_L   : %"PRIu32" cpu_P   : %"PRIu32"\n", LAT_PM_CNT[0]>>16, LAT_PM_CNT[0]&0xffff);

	printf("cpu1_L  : %"PRIu32" cpu1_P  : %"PRIu32"\n", LAT_PM_CNT[1]>>16, LAT_PM_CNT[1]&0xffff);

	printf("de_osd_L: %"PRIu32" de_osd_P: %"PRIu32"\n", LAT_PM_CNT[2]>>16, LAT_PM_CNT[2]&0xffff);

	printf("de_wbc_L: %"PRIu32" de_wbc_P: %"PRIu32"\n", LAT_PM_CNT[3]>>16, LAT_PM_CNT[3]&0xffff);

	printf("ve_sh_L : %"PRIu32" ve_sh_P : %"PRIu32"\n", LAT_PM_CNT[4]>>16, LAT_PM_CNT[4]&0xffff);

	printf("ve_l_L  : %"PRIu32" ve_l_P  : %"PRIu32"\n", LAT_PM_CNT[5]>>16, LAT_PM_CNT[5]&0xffff);

	printf("sub5_L  : %"PRIu32" sub5_P  : %"PRIu32"\n", LAT_PM_CNT[6]>>16, LAT_PM_CNT[6]&0xffff);

	printf("ve_ctrl_L: %"PRIu32" ve_ctrl_P: %"PRIu32"\n", LAT_PM_CNT[7]>>16, LAT_PM_CNT[7]&0xffff);

	printf("sub1_L  : %"PRIu32" sub1_P  : %"PRIu32"\n", LAT_PM_CNT[8]>>16, LAT_PM_CNT[8]&0xffff);

	printf("sub3_L  : %"PRIu32" sub3_P  : %"PRIu32"\n", LAT_PM_CNT[9]>>16, LAT_PM_CNT[9]&0xffff);

	printf("de_vi_L : %"PRIu32" de_vi_P : %"PRIu32"\n", LAT_PM_CNT[10]>>16, LAT_PM_CNT[10]&0xffff);

	printf("sub2_L  : %"PRIu32" sub2_P  : %"PRIu32"\n", LAT_PM_CNT[11]>>16, LAT_PM_CNT[11]&0xffff);

	printf("h265_L  : %"PRIu32" h265_P  : %"PRIu32"\n", LAT_PM_CNT[12]>>16, LAT_PM_CNT[12]&0xffff);

	printf("sub0_L  : %"PRIu32" sub0_P  : %"PRIu32"\n", LAT_PM_CNT[13]>>16, LAT_PM_CNT[13]&0xffff);

	printf("sub4_L  : %"PRIu32" sub4_P  : %"PRIu32"\n", LAT_PM_CNT[14]>>16, LAT_PM_CNT[14]&0xffff);

	printf("sub6_L  : %"PRIu32" sub6_P  : %"PRIu32"\n", LAT_PM_CNT[15]>>16, LAT_PM_CNT[15]&0xffff);

	printf("\r\n");
	//}

	return 0;
}

static int effic_moniter(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	int i = 0;
	int interval = 0;
	int second = 0;
	int ddr_fre = 0;

	uint32_t temp = 0;	
	uint32_t ratio[5] = {0};

	if (argc < 3) {
		printf("Usage: effic [ddr frequency = 800MHz] [pre-interval time = 100ms]\n");
		printf("ie: effic 800 1\n");
		return 0;
	}

	printf("ddr frequency %d\n", atoi(argv[1]));
	printf("Performance effic time %dms\n", atoi(argv[2])*100);

	ddr_fre = atoi(argv[1]);
	second = atoi(argv[2]);
	
	interval = ddr_fre*1000000/4*second/1024;
	interval = interval/(10/second);

	printf("\r\n");
	printf("Pre-interval set 0x%x\n", interval);
	REG32_WRITE(0xb8801940, 0xc0000000|interval);

	
 	temp = REG32_READ(0xB8801004)&0xffff7fff;
	REG32_WRITE(0xB8801004, temp);

	REG32_WRITE(0xb8801900, 0x0f006000);

 	temp = REG32_READ(0xB8801004)|0x00008000;
	REG32_WRITE(0xB8801004, temp);


	printf("wait for %d s\n", second);
	msleep(1*second*1000);

 	temp = REG32_READ(0xB8801004)&0xffff7fff;
	REG32_WRITE(0xB8801004, temp);

	// stop moniter
	REG32_WRITE(0xb8801900, 0x0f005000);

	for(i=0; i<5; i++){
		temp = REG32_READ(0xB8801030)&0xfff0ffff;
		REG32_WRITE(0xB8801030, temp|(i<<16));
		ratio[i] = REG32_READ(0xB8801090);
	}

	for(i=0; i<5; i++){
		printf("ratio%d: %"PRIu32"\n", i, ratio[i]);
	}

	printf("Page Hit: %"PRIu32"%%\n", 100-((ratio[0]*100)/ratio[2]));
	printf("bus util: %"PRIu32"%%\n", (ratio[3]*100)/ratio[1]);
	printf("cmd effic: %"PRIu32"%%\n", (ratio[2]*100)/ratio[1]);
	printf("Dtimeout rate: %"PRIu32"%%\n", (ratio[4]*100)/ratio[2]);
	printf("cmd interval: %"PRIu32"%%\n", (ratio[1]*100)/ratio[2]);

	printf("\r\n");

	return 0;
}





CONSOLE_CMD(effic, NULL, effic_moniter, CONSOLE_CMD_MODE_SELF, "Performance BW moniter");
CONSOLE_CMD(latpm, NULL, latpm_moniter, CONSOLE_CMD_MODE_SELF, "Performance BW moniter");
CONSOLE_CMD(moniter, NULL, bw_moniter, CONSOLE_CMD_MODE_SELF, "Performance BW moniter");
CONSOLE_CMD(moniter_loop, NULL, lood_moniter, CONSOLE_CMD_MODE_SELF, "Performance BW moniter");

