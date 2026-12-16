#include <linux/interrupt.h>
#include <kernel/module.h>
#include <sys/unistd.h>
#include <errno.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/ld.h>
#include <kernel/drivers/input.h>
#include <hcuapi/input-event-codes.h>
#include <hcuapi/input.h>
#include <hcuapi/gpio.h>
#include <kernel/delay.h>
#include <kernel/io.h>
#include <kernel/completion.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <stdio.h>
#include <linux/kfifo.h>
#include <kernel/elog.h>
#include <sys/time.h>

struct rx433m_priv{
    u32 data_gpio;
    int _24start_l_max;
    int _24start_l_min;
    int _32start_l_max;
    int _32start_l_min;
    
    int _24bit0_l_max;
    int _24bit0_l_min;
    int _24bit1_l_max;
    int _24bit1_l_min;
    int _32bit0_l_max;
    int _32bit0_l_min;
    int _32bit1_l_max;
    int _32bit1_l_min;

    u8 protocol_type;

    struct input_dev *input_dev;
    struct work_s        work;

    // 新增用于边沿时间计算的变量
    //struct timeval last_tv;
    uint64_t last_time;
    int last_level;
    int lowtime;
    int readstep;
    int bitCount;
    int tempData[4];
    int readloop;
    int checktime;
};

struct rx433m_map_table {
	u64	scancode;
	u32	keycode;
};

struct rx433m_map_table hc_rx433m_maps[] = {
	{0xa0, KEY_UP},
	{0xa1, KEY_LEFT},
	{0xa2, KEY_OK},
	{0xa3, KEY_RIGHT},
	{0xa4, KEY_DOWN},
	{0xa5, KEY_EXIT},
	{0xa6, KEY_MUTE},
	{0xa7, KEY_POWER},
	{0xa8, KEY_BACK},
	{0xa9, KEY_PLAY},
	{0xaa, KEY_FASTREVERSE},
};

static u32 rx433m_map(u64 scancode)
{
	uint32_t map_size = sizeof(hc_rx433m_maps) / sizeof(struct rx433m_map_table);

	for (int i = 0; i < map_size; i++) {
		if (scancode == hc_rx433m_maps[i].scancode) {
			return hc_rx433m_maps[i].keycode;
		}
	}

	return scancode;
}

static void rx433m_rcv_irq(uint32_t pvParameters)
{
    struct rx433m_priv *rx433m = (struct rx433m_priv *)pvParameters;
		
    int level = gpio_get_input(rx433m->data_gpio);
	if (level == 0) {
		gpio_configure(rx433m->data_gpio, GPIO_DIR_INPUT | GPIO_IRQ_RISING /*| GPIO_IRQ_FALLING*/);
	} else {
		gpio_configure(rx433m->data_gpio, GPIO_DIR_INPUT /*| GPIO_IRQ_RISING */| GPIO_IRQ_FALLING);
	}

    uint64_t tick_us = uxPortTimerHrTickGet();
	int dt = (tick_us - rx433m->last_time) / 50;
    rx433m->last_time = tick_us;

    if (level == 0) {
        // 下降沿，记录低电平开始
		rx433m->last_level = 0;
        rx433m->lowtime = 0;
    } else {
        // 上升沿，低电平结束，dt为低电平持续时间
        rx433m->last_level = 1;
        rx433m->lowtime = dt;

        // 状态机解析
        if(rx433m->readstep == 0){
            if((rx433m->lowtime >= rx433m->_32start_l_min)&&(rx433m->lowtime <= rx433m->_32start_l_max)){
                rx433m->protocol_type = 32;
                rx433m->readstep = 1;
				//printf("p32\n");
            }
            else if((rx433m->lowtime >= rx433m->_24start_l_min)&&(rx433m->lowtime <= rx433m->_24start_l_max)){
                rx433m->protocol_type = 24;
                rx433m->readstep = 1;
				//printf("p24\n");
            }
            rx433m->lowtime = 0;
        }
        else if(rx433m->readstep == 1){
            if(rx433m->protocol_type == 32){
                if((rx433m->lowtime >= rx433m->_32bit0_l_min)&&(rx433m->lowtime <= rx433m->_32bit0_l_max)){
                    rx433m->tempData[rx433m->readloop] &= ~(0x80000000>>rx433m->bitCount);
                    rx433m->bitCount++;
                }
                else if((rx433m->lowtime >= rx433m->_32bit1_l_min)&&(rx433m->lowtime <= rx433m->_32bit1_l_max)){
                    rx433m->tempData[rx433m->readloop] |= 0x80000000>>rx433m->bitCount;
                    rx433m->bitCount++;
                }
                else{
                    rx433m->readstep = 0;
                    rx433m->bitCount = 0;
                }
            }
            else if(rx433m->protocol_type == 24){
                if((rx433m->lowtime >= rx433m->_24bit0_l_min)&&(rx433m->lowtime <= rx433m->_24bit0_l_max)){
                    rx433m->tempData[rx433m->readloop] &= ~(0x80000000>>rx433m->bitCount);
                    rx433m->bitCount++;
					//printf("b0\n");
                }
                else if((rx433m->lowtime >= rx433m->_24bit1_l_min)&&(rx433m->lowtime <= rx433m->_24bit1_l_max)){
                    rx433m->tempData[rx433m->readloop] |= 0x80000000>>rx433m->bitCount; 
                    rx433m->bitCount++;
					//printf("b1\n");
                }
                else{
                    rx433m->readstep = 0;
                    rx433m->bitCount = 0;
					//printf("out\n");
                }
            }
            rx433m->lowtime = 0;
            if(rx433m->bitCount >= rx433m->protocol_type){
                rx433m->bitCount = 0;
                rx433m->readloop++;
                //if(rx433m->readloop < 2){
				if(rx433m->readloop < 3){	
                    rx433m->readstep = 0;
                    rx433m->checktime = 100000/50;///100ms
                }
                else{
                    rx433m->readloop = 0;
                    rx433m->readstep = 2;
                }
            }
			//if(rx433m->readloop == 1){
            if((rx433m->readloop == 1)||(rx433m->readloop == 2)){
                rx433m->checktime--;
                if(rx433m->checktime == 0){
                    rx433m->readloop = 0;
                    rx433m->readstep = 0;
                }
            }
        }
        if(rx433m->readstep == 2){
            if(rx433m->tempData[0] == rx433m->tempData[1]){
                uint32_t keycode = 0;
                if(rx433m->protocol_type == 32){
                    keycode = (u8)rx433m->tempData[0];
                    input_report_key(rx433m->input_dev, rx433m_map(keycode), 1);
                }
                else if(rx433m->protocol_type == 24){
                    keycode = (u8)(rx433m->tempData[0]>>8);
                    input_report_key(rx433m->input_dev, rx433m_map(keycode), 1);
                }
                input_sync(rx433m->input_dev);
            }
            rx433m->tempData[0] = 0;
            rx433m->tempData[1] = 0;
            rx433m->protocol_type = 0;
            rx433m->readstep = 0;
            //gpio_configure(rx433m->data_gpio, GPIO_DIR_INPUT | GPIO_IRQ_FALLING);
        }
    }
}

static int hc_rx433m_probe(const char *node)
{
    int np;
    int ret = 0;
    struct rx433m_priv *rx433m = NULL;

    rx433m = kzalloc(sizeof(struct rx433m_priv), GFP_KERNEL);
    
    ///24bit H-408us; L-12.4ms
    rx433m->_24start_l_max = 260;//260*50us = 13ms
    rx433m->_24start_l_min = 220; //220*50 = 11ms
    //32bit H-364us; L-8ms
    rx433m->_32start_l_max = 180; //180*50 = 9ms
    rx433m->_32start_l_min = 140; //140*50 = 7ms

    //24bit 1-H-1.2ms, L-410us; 0-H-410us, H-1.2ms
    rx433m->_24bit0_l_max = 26;//1.3ms
    rx433m->_24bit0_l_min = 19;//1ms
    rx433m->_24bit1_l_max = 12;///600us
    rx433m->_24bit1_l_min = 6;//300us

    //32bit 1-H-1.08ms, L-362us; 0-H-362us, H-1.08ms
    rx433m->_32bit0_l_max = 22;//1.1ms
    rx433m->_32bit0_l_min = 16;//800us
    rx433m->_32bit1_l_max = 10;///500us
    rx433m->_32bit1_l_min = 4;//200us
    
    rx433m->protocol_type = 24;///24 bit frame

    memset(&rx433m->work, 0, (sizeof(struct work_s)));
    rx433m->last_time = 0;
    rx433m->last_level = 0;
    rx433m->lowtime = 0;
    rx433m->readstep = 0;
    rx433m->bitCount = 0;
    rx433m->tempData[0] = 0;
    rx433m->tempData[1] = 0;
    rx433m->readloop = 0;
    rx433m->checktime = 0;

    np = fdt_node_probe_by_path(node);
    if (np < 0){
        log_e("node probe by path fail\n");
        ret = -ENODEV;
        return ret;
    }
    
    fdt_get_property_u_32_index(np, "gpio_num", 0, &rx433m->data_gpio);
    if (rx433m->data_gpio){		
        gpio_configure(rx433m->data_gpio, GPIO_DIR_INPUT | /*GPIO_IRQ_RISING |*/ GPIO_IRQ_FALLING);
        ret = gpio_irq_request(rx433m->data_gpio, rx433m_rcv_irq, (uint32_t)rx433m);
        if (ret < 0){
            log_e("%s %d error\n", __func__, __LINE__);
        }
    }
    else{
        log_e(" get gpio padctl error \n");
        ret = -ENODEV;
        return ret;
    }
    
    rx433m->input_dev = input_allocate_device();
    if (!rx433m->input_dev) {
        ret = -ENOMEM;
        input_free_device(rx433m->input_dev);
        return ret;
    }

    rx433m->input_dev->name = "rx433m_key";
    input_set_drvdata(rx433m->input_dev, rx433m);
    ret = input_register_device(rx433m->input_dev);
    if (ret < 0) {
        log_e("rx433m Register input device failed\n");
        return ret;
    }

    return 0;
}

static int rx433m_driver_init(void)
{
    int rc = 0;

    rc |= hc_rx433m_probe("/hcrtos/rx433m");

    return rc;
}

module_driver(rx433m, rx433m_driver_init, NULL, 1)
