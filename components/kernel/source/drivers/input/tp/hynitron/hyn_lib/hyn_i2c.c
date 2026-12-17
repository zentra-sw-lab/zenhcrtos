#include "../hyn_core.h"

#ifdef I2C_PORT

#if (I2C_USE_DMA==1)

#ifdef CONFIG_HC_HYNITRON_GETDATA_IN_INTERRUPT
/* Output trees whose .config predates the option */
#ifndef CONFIG_TP_IRQ_I2C_BAUDRATE
#define CONFIG_TP_IRQ_I2C_BAUDRATE 400000
#endif
#endif

static int i2c_transfer(struct hyn_ts_data *ts_data, struct i2c_msg_s *msgs, int num)
{
#ifdef CONFIG_HC_HYNITRON_GETDATA_IN_INTERRUPT
	/* Only hyn_irq_read() owns the bus in interrupt context */
	if (ts_data->irq_read_active)
		return hc_i2c_transfer_noirq_speed(ts_data->i2c_id, msgs, num,
						   CONFIG_TP_IRQ_I2C_BAUDRATE);
#endif
	const char *i2c_devpath = ts_data->client->adapter;
	int fd = 0;
	int ret = 0;
	int retry = 3;

	struct i2c_transfer_s xfer;
	xfer.msgv = msgs;
	xfer.msgc = num;

	fd = open(i2c_devpath, O_RDWR);

	while (retry--) {
		ret = ioctl(fd, I2CIOC_TRANSFER, &xfer);
		if (ret < 0) {
			HYN_ERROR("error.retry = %d\n", retry);
			continue;
		}
		break;
	}

	close(fd);

	return ret;
}

int hyn_read_data(struct hyn_ts_data *ts_data,u8 *buf, u16 length)
{
    int ret = -1;
    struct i2c_msg_s i2c_msg_s;
#ifndef CONFIG_HC_HYNITRON_GETDATA_IN_INTERRUPT
    mutex_lock(&ts_data->mutex_bus);
#endif
    i2c_msg_s.addr = ts_data->client->addr;
    i2c_msg_s.flags = I2C_M_RD;
    i2c_msg_s.length = length;
    i2c_msg_s.buffer = buf;
    ret = i2c_transfer(ts_data, &i2c_msg_s, 1);
#ifndef CONFIG_HC_HYNITRON_GETDATA_IN_INTERRUPT
    mutex_unlock(&ts_data->mutex_bus);
#endif
    return ret < 0 ? -1:0;
}

int hyn_write_data(struct hyn_ts_data *ts_data, u8 *buf, u8 reg_length, u16 length)
{
    int ret = 0;
    struct i2c_msg_s i2c_msg_s;
    u8 cmd_length = reg_length&0x0F;
    if(cmd_length > 4) return -1;
#ifndef CONFIG_HC_HYNITRON_GETDATA_IN_INTERRUPT
    mutex_lock(&ts_data->mutex_bus);
#endif
    i2c_msg_s.addr = ts_data->client->addr;
    i2c_msg_s.flags = 0;
    i2c_msg_s.length = length;
    i2c_msg_s.buffer = buf;
    ret = i2c_transfer(ts_data, &i2c_msg_s, 1);
#ifndef CONFIG_HC_HYNITRON_GETDATA_IN_INTERRUPT
    mutex_unlock(&ts_data->mutex_bus);
#endif
    return ret < 0 ? -1:0;
}

int hyn_wr_reg(struct hyn_ts_data *ts_data, u32 reg_addr, u8 reg_length, u8 *rbuf, u16 rlength)
{
    int ret = 0,i=0;
    struct i2c_msg_s i2c_msg_s[2];
    u8 wbuf[4];
    u8 cmd_length = reg_length&0x0F;
    if(cmd_length==0 || cmd_length > 4) return -1;
#ifndef CONFIG_HC_HYNITRON_GETDATA_IN_INTERRUPT
    mutex_lock(&ts_data->mutex_bus);
#endif
    memset(wbuf,0,sizeof(wbuf));
    i = cmd_length;
    while(i){
        i--;
        wbuf[i] = reg_addr;
        reg_addr >>= 8;
    }
    i2c_msg_s[0].addr = ts_data->client->addr;
    i2c_msg_s[0].flags = 0;
    i2c_msg_s[0].length = cmd_length;
    i2c_msg_s[0].buffer = wbuf;
    ret = i2c_transfer(ts_data, &i2c_msg_s[0], 1);
    if(rlength){
        i2c_msg_s[1].addr = ts_data->client->addr;
        i2c_msg_s[1].flags = I2C_M_RD;
        i2c_msg_s[1].buffer = rbuf;
        i2c_msg_s[1].length = rlength;
        ret |= i2c_transfer(ts_data, &i2c_msg_s[1], 1);
    }
#ifndef CONFIG_HC_HYNITRON_GETDATA_IN_INTERRUPT
    mutex_unlock(&ts_data->mutex_bus);
#endif
    return ret < 0 ? -1:0;
}

#elif (I2C_USE_DMA==2)
int hyn_write_data(struct hyn_ts_data *ts_data, u8 *buf, u8 reg_length, u16 length)
{
    int ret = 0;
    mutex_lock(&ts_data->mutex_bus);
    ts_data->client->addr = ((ts_data->client->addr & I2C_MASK_FLAG) | I2C_DMA_FLAG);
    memcpy(ts_data->dma_buff_va,buf, length);
    ret = i2c_master_send(ts_data->client, (u8 *)ts_data->dma_buff_pa, length);
    ts_data->client->addr = ts_data->client->addr& I2C_MASK_FLAG & (~I2C_DMA_FLAG);
    mutex_unlock(&ts_data->mutex_bus);
    return ret < 0 ? -1:0;
}

int hyn_read_data(struct hyn_ts_data *ts_data,u8 *buf, u16 length)
{
    int ret = 0;
    mutex_lock(&ts_data->mutex_bus);
    ts_data->client->addr = ((ts_data->client->addr & I2C_MASK_FLAG) | I2C_DMA_FLAG);
    ret = i2c_master_recv(ts_data->client, (u8 *)ts_data->dma_buff_pa, length);
    memcpy(buf, ts_data->dma_buff_va, length);
    ts_data->client->addr = ts_data->client->addr& I2C_MASK_FLAG & (~I2C_DMA_FLAG);
    mutex_unlock(&ts_data->mutex_bus);
    return ret < 0 ? -1:0;
}

int hyn_wr_reg(struct hyn_ts_data *ts_data, u32 reg_addr, u8 reg_length, u8 *rbuf, u16 rlength)
{
    int ret = 0,i=0;
    u8 wbuf[4];
    mutex_lock(&ts_data->mutex_bus);
    reg_length = reg_length&0x0F;
    memset(wbuf,0,sizeof(wbuf));
    i = reg_length;
    while(i){
        i--;
        wbuf[i] = reg_addr;
        reg_addr >>= 8;
    }
    ts_data->client->addr = ((ts_data->client->addr & I2C_MASK_FLAG) | I2C_DMA_FLAG);
    memcpy(ts_data->dma_buff_va,wbuf, reg_length);
    ret = i2c_master_send(ts_data->client, (u8 *)ts_data->dma_buff_pa, reg_length);
    if(rlength){
        ret |= i2c_master_recv(ts_data->client, (u8 *)ts_data->dma_buff_pa, rlength);
        memcpy(rbuf, ts_data->dma_buff_va, rlength);
    }
    ts_data->client->addr = ts_data->client->addr& I2C_MASK_FLAG & (~I2C_DMA_FLAG);
    mutex_unlock(&ts_data->mutex_bus);
    return ret < 0 ? -1:0;
}

#else //0

int hyn_read_data(struct hyn_ts_data *ts_data,u8 *buf, u16 length)
{
    int ret = -1;
    mutex_lock(&ts_data->mutex_bus);
    while(length){
        if(length > HYN_TRANSFER_LIMIT_LEN){
            ret = i2c_master_recv(ts_data->client, buf, HYN_TRANSFER_LIMIT_LEN);
            length -= HYN_TRANSFER_LIMIT_LEN;
            buf += HYN_TRANSFER_LIMIT_LEN;
        }
        else{
            ret = i2c_master_recv(ts_data->client, buf, length);
            length = 0;
        }
        if (ret < 0) {
            break;
        }
    }
    mutex_unlock(&ts_data->mutex_bus);
    return ret < 0 ? -1:0;
}
int hyn_write_data(struct hyn_ts_data *ts_data, u8 *buf, u8 reg_length, u16 length)
{
    int ret = 0;
    u8 cmd_length = reg_length&0x0F;
    if(cmd_length > 4) return -1;
    mutex_lock(&ts_data->mutex_bus);
#if HYN_TRANSFER_LIMIT_LEN < 1048
    if(length > HYN_TRANSFER_LIMIT_LEN){
        u32 reg = U8TO32(buf[0],buf[1],buf[2],buf[3])>>((4-cmd_length)*8);
        u8 w_buf[HYN_TRANSFER_LIMIT_LEN],i;
        u16 step = HYN_TRANSFER_LIMIT_LEN-cmd_length;
        u16 w_length = 0;
        buf += cmd_length;
        length -= cmd_length;
        while(length){
            i = cmd_length;
            while(i--){
                w_buf[cmd_length-1-i] = reg>>(i*8);
            }
            memcpy(&w_buf[cmd_length],buf,step);
            if(0==(reg_length&0x80)){
                reg += step;
            }
            else{
                reg = (reg&0xffff0000)|((reg>>8)&0xff)|((reg<<8)&0xff00);
                reg += step;
                reg = (reg&0xffff0000)|((reg>>8)&0xff)|((reg<<8)&0xff00);
            }
            buf += step;
            if(length > step){
                w_length = HYN_TRANSFER_LIMIT_LEN;
                length -= step;
            }
            else{
                w_length = length+cmd_length;
                length = 0;
            }
            ret = i2c_master_send(ts_data->client, w_buf, w_length);
            if(ret < 0) break;
        }
    }else
#endif
    {
        ret = i2c_master_send(ts_data->client, buf, length);
    }
    mutex_unlock(&ts_data->mutex_bus);
    return ret < 0 ? -1:0;
}

int hyn_wr_reg(struct hyn_ts_data *ts_data, u32 reg_addr, u8 reg_length, u8 *rbuf, u16 rlength)
{
    int ret = 0,i=0;
    u8 wbuf[4];
    u8 cmd_length = reg_length&0x0F;
    if(cmd_length==0 || cmd_length > 4) return -1;
    mutex_lock(&ts_data->mutex_bus);
    do{
        i = cmd_length-1;
        do{
            wbuf[cmd_length-1-i] = reg_addr>>(i*8);
        }while(i--);
        ret = i2c_master_send(ts_data->client, wbuf, cmd_length);
        if(rlength){
            ret |= i2c_master_recv(ts_data->client, rbuf, rlength < HYN_TRANSFER_LIMIT_LEN ? rlength : HYN_TRANSFER_LIMIT_LEN);
        }
        if(ret < 0 || rlength <= HYN_TRANSFER_LIMIT_LEN) break;
        rbuf += HYN_TRANSFER_LIMIT_LEN;
        rlength -= HYN_TRANSFER_LIMIT_LEN;
        if(0==(reg_length&0x80)){
            reg_addr += HYN_TRANSFER_LIMIT_LEN;
        }
        else{
            reg_addr = (reg_addr&0xffff0000)|((reg_addr>>8)&0xff)|((reg_addr<<8)&0xff00);
            reg_addr += HYN_TRANSFER_LIMIT_LEN;
            reg_addr = (reg_addr&0xffff0000)|((reg_addr>>8)&0xff)|((reg_addr<<8)&0xff00);
        }
    }while(1);
    mutex_unlock(&ts_data->mutex_bus);
    return ret < 0 ? -1:0;
}
#endif
#endif

