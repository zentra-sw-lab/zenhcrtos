#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <kernel/io.h>
#include <kernel/types.h>
#include <kernel/module.h>
#include <kernel/vfs.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <kernel/lib/console.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/list.h>
#include <nuttx/wqueue.h>
#include <hcuapi/virtuart.h>
#include <hcuapi/tvtype.h>
#include <hcuapi/dvpdevice.h>
#include <hcuapi/gpio.h>
#include <dt-bindings/gpio/gpio.h>
#include <kernel/ld.h>
#include <linux/io.h>
#include <linux/printk.h>
#include <linux/delay.h>
#include "../dvp_i2c.h"
#include "ov7670_reg.h"

typedef enum _E_VIDEO_CLOCK_
{
    E_VIDEO_CLK_27M = 0 ,
    E_VIDEO_CLK_13_5M ,
    E_VIDEO_CLK_36M ,
    E_VIDEO_CLK_72M ,
    E_VIDEO_CLK_18M ,
}E_VIDEO_CLOCK;

typedef enum _E_VIDEO_FORMAT_SEL_
{
    E_VIDEO_FORMAT_SEL_720P_1080N = 0 ,
    E_VIDEO_FORMAT_SEL_D1_960H ,
}E_VIDEO_FORMAT_SEL;

typedef enum _E_VIDEO_RES_FORMAT_
{
    E_VIDEO_RES_FORMAT_720 = 0 ,
    E_VIDEO_RES_FORMAT_960 ,
    E_VIDEO_RES_FORMAT_1280 ,
}E_VIDEO_RES_FORMAT;

typedef enum _E_HD_MODE_SEL_
{
    E_HD_MODE_SEL_720P25 = 2 ,
    E_HD_MODE_SEL_720P30 = 4 ,
    E_HD_MODE_SEL_1080P25 = 5 ,
    E_HD_MODE_SEL_1080P30 = 6 ,
}E_HD_MODE_SEL;

typedef enum _E_VIDEO_OUTPUT_SRC_FORMAT_
{
    E_VIDEO_OUTPUT_SRC_FORMAT_BT656 = 0 ,
    E_VIDEO_OUTPUT_SRC_FORMAT_BT1302 ,
}E_VIDEO_OUTPUT_SRC_FORMAT;

struct ov7670_chrdev
{
    const char *i2c_devpath;
    uint32_t    i2c_addr;
    uint32_t    b_support_input_detect;
    uint32_t    reset_gpio;
    uint32_t    reset_active;
};

static void ov7670_dts_init(struct ov7670_chrdev *chrdev)
{
    int np;

    np = fdt_get_node_offset_by_path("/hcrtos/dvp-ov7670");

    chrdev->reset_gpio = 0xffffffff;
    chrdev->i2c_addr = 0xffffffff;
    chrdev->reset_active = 0xffffffff;

    if(np >= 0)
    {
        if(chrdev != NULL)
        {
            fdt_get_property_string_index(np , "i2c-devpath" , 0 , &chrdev->i2c_devpath);
            fdt_get_property_u_32_index(np , "i2c-addr" , 0 , (u32 *)(&chrdev->i2c_addr));
            fdt_get_property_u_32_index(np , "reset-gpio" , 0 , (u32 *)(&chrdev->reset_gpio));
            fdt_get_property_u_32_index(np , "reset-gpio" , 1 , (u32 *)(&chrdev->reset_active));
            if(chrdev->reset_active == GPIO_ACTIVE_LOW)
            {
                chrdev->reset_active = 0;
            }
            else
            {
                chrdev->reset_active = 1;
            }
        }
    }
}

static void ov7670_hw_reset(struct ov7670_chrdev *chrdev)
{
    if(chrdev->reset_gpio != 0xffffffff)
    {
        printf("chrdev->reset_gpio=%ld chrdev->reset_active=%ld\n" ,
               chrdev->reset_gpio , chrdev->reset_active);
        gpio_configure(chrdev->reset_gpio , GPIO_DIR_OUTPUT);
        gpio_set_output(chrdev->reset_gpio , chrdev->reset_active);
        msleep(100);
        gpio_set_output(chrdev->reset_gpio , 1 - chrdev->reset_active);
        msleep(100);
    }
}

static int ov7670_read_reg(uint8_t cmd , uint8_t *p_data , uint32_t len)
{
    int ret = 0;

    ret = dvp_i2c_write(&cmd , 1);

    if(ret < 0)
    {
        printk("%s %d fail\n" , __FUNCTION__ , __LINE__);
        return ret;
    }

    ret = dvp_i2c_read(p_data , len);
    if(ret < 0)
    {
        return ret;
    }

    return ret;
}

static int ov7670_write_reg(uint8_t cmd , uint8_t *p_data , uint32_t len)
{
    int ret = 0;

    uint8_t *array = NULL;
    uint8_t i = 0;
    //uint8_t value = 0;

    array = malloc(len + 1);
    if(NULL == array)
    {
        return -1;
    }

    array[0] = cmd;
    for(i = 0;i < len;i++)
    {
        array[i + 1] = p_data[i];
    }
    ret = dvp_i2c_write(array , len + 1);

    free(array);
    if(ret < 0)
    {
        printk("%s %d fail\n" , __FUNCTION__ , __LINE__);
        return -1;
    }
    //ov7670_read_reg(cmd , &value , 1);

    return ret;
}

static int ov7670_write_reg_byte(uint8_t cmd , uint8_t data)
{
    int ret = 0;
    uint8_t array[2];

    array[0] = cmd;
    array[1] = data;

    ret = dvp_i2c_write(array , 2);
    if(ret < 0)
    {
        printk("%s %d fail\n" , __FUNCTION__ , __LINE__);
    }
    //printk("%s cmd = 0x%x data=0x%x\n" , __FUNCTION__ , cmd , data);
    return ret;
}

static void ov7670_write_sensor_regs8_8(const struct regval_list *reg_list){
	const struct regval_list *p_reg_list = reg_list;

	for(;;)
	{
		if(p_reg_list->reg_num == 0xFF && p_reg_list->value == 0xFF)
		{
			break;
		}
		
		ov7670_write_reg_byte(p_reg_list->reg_num, p_reg_list->value);
		p_reg_list++;
	}
}

void ov7670_set_color_space(enum COLORSPACE color){
	switch(color){
		case YUV422:
			ov7670_write_sensor_regs8_8(yuv422_ov7670);
		break;
		
		case BAYER_RGB:
			ov7670_write_sensor_regs8_8(bayerRGB_ov7670);
		break;
	}
}

void ov7670_set_resolution(enum RESOLUTION res){
	switch(res){
		case VGA:
			ov7670_write_reg_byte(REG_COM3,0);	// REG_COM3
			ov7670_write_sensor_regs8_8(vga_ov7670);
		break;
		case QVGA:
			ov7670_write_reg_byte(REG_COM3,4);	// REG_COM3 enable scaling
			ov7670_write_sensor_regs8_8(qvga_ov7670);
		break;
		case QQVGA:
			ov7670_write_reg_byte(REG_COM3,4);	// REG_COM3 enable scaling
			ov7670_write_sensor_regs8_8(qqvga_ov7670);
		break;
	}
}

static int ov7670_init_config(struct regval_list *reg_list)
{
    struct regval_list *p_reg_list = reg_list;
    int ret = -1;

    for(;;)
    {
        if(p_reg_list->reg_num == 0xFF && p_reg_list->value == 0xFF)
        {
            break;
        }

        ret = ov7670_write_reg(p_reg_list->reg_num , &(p_reg_list->value) , 1);
        p_reg_list++;
    }

    return ret;
}

static void ov7670_cam_init(void)
{
	ov7670_write_reg_byte(0x12, 0x80);//Reset the camera.
	msleep(100);
	ov7670_write_sensor_regs8_8(ov7670_default_regs);
	ov7670_write_reg_byte(REG_COM10,0x02);//PCLK does not toggle on HBLANK.    
}

static int ov7670_open(struct file *file)
{
    struct ov7670_chrdev *chrdev = NULL;

    chrdev = malloc(sizeof(struct ov7670_chrdev));
    memset(chrdev , 0 , sizeof(struct ov7670_chrdev));
    file->f_priv = chrdev;

    ov7670_dts_init(chrdev);
    ov7670_hw_reset(chrdev);
    dvp_i2c_open(chrdev->i2c_devpath);
    dvp_i2c_set_slv_addr(chrdev->i2c_addr);
    chrdev->b_support_input_detect = false;

    // ov7670_cam_init();
    // ov7670_set_resolution(VGA);
    // ov7670_set_color_space(YUV422);

    return 0;
}

static int ov7670_close(struct file *file)
{
    struct ov7670_chrdev *chrdev = file->f_priv;

    printk("ov7670_close\n");
    dvp_i2c_close();
    if (chrdev->reset_gpio != 0xffffffff)
    {
        gpio_configure(chrdev->reset_gpio , GPIO_DIR_OUTPUT);
        gpio_set_output(chrdev->reset_gpio , chrdev->reset_active);
    }
    if(chrdev)
    {
        free(chrdev);
    }
    file->f_priv = NULL;
    printk("ov7670_close end\n");

    return 0;
}

static int ov7670_ioctl(struct file *file , int cmd , unsigned long arg)
{
    int ret = -1;

    struct ov7670_chrdev *chrdev = file->f_priv;

    switch(cmd)
    {
        case DVPDEVICE_SET_INPUT_TVTYPE:
        {
            ov7670_cam_init();
            ov7670_set_resolution(VGA);
            ov7670_set_color_space(YUV422);
            ret = 0;
            break;
        }
        case DVPDEVICE_GET_INPUT_DETECT_SUPPORT:
        {
            uint32_t *b_support_input_detect;
            b_support_input_detect = (uint32_t *)arg;
            *b_support_input_detect = chrdev->b_support_input_detect;
            ret = 0;
            break;
        }
        case DVPDEVICE_GET_INPUT_TVTYPE:
        {
            ret = 0;
            break;
        }
        case DVPDEVICE_SET_INPUT_PORT:
        {
            ret = 0;
            break;
        }
        default:
            ret = 0;
            break;
    }

    return ret;
}

static const struct file_operations ov7670_fops = {
    .open = ov7670_open,
    .close = ov7670_close,
    .read = dummy_read,
    .write = dummy_write,
    .ioctl = ov7670_ioctl,
};

static int ov7670_init(void)
{
    int np;
    const char *status;
    uint32_t    reset_gpio = 0xFFFFFFFF;
    uint32_t    reset_active = 0xFFFFFFFF;

    np = fdt_node_probe_by_path("/hcrtos/dvp-ov7670");
    if(np < 0)
    {
        log_w("cannot found efsue in DTS\n");
        return 0;
    }

    if(!fdt_get_property_string_index(np , "status" , 0 , &status) &&
       !strcmp(status , "disabled"))
        return 0;

    fdt_get_property_u_32_index(np , "reset-gpio" , 0 , (u32 *)(&reset_gpio));
    fdt_get_property_u_32_index(np , "reset-gpio" , 1 , (u32 *)(&reset_active));
    if (reset_gpio != 0xFFFFFFFF)
    {
        if (reset_active == GPIO_ACTIVE_LOW)
        {
            reset_active = 0;
        }
        else
        {
            reset_active = 1;
        }
        gpio_configure(reset_gpio , GPIO_DIR_OUTPUT);
        gpio_set_output(reset_gpio , reset_active);
    }
    register_driver("/dev/dvp-ov7670" , &ov7670_fops , 0666 , NULL);

    return 0;
}

module_driver(ov7670 , ov7670_init , NULL , 0)
