#!/bin/sh

modprobe libcomposite
modprobe usb_f_fs
modprobe g_ffs

mkdir /dev/ffs-umtp
mount -t functionfs mtp /dev/ffs-umtp

# Start the umtprd service
echo "Start the umtprd service"
umtprd &

# umtprd service configuration
### -cmd:addstorage: 配置uMTP-Responder, 添加MTP的存储目录
### /media/hdd: 表示访问哪个存储目录
### HiChip: 在USB Host端显示MTP存储目录名字为
### rw: 表示支持读写, 而ro则表示为只读
umtprd '-cmd:addstorage:/media/hdd HiChip rw'

echo "wait for a while"
sleep 1

# enable the usb functions
#### 如果需要使用USB#0 作为 usb MTP gadget device, 请使用以下语句
echo musb-hdrc.0.auto > /sys/kernel/config/usb_gadget/g1/UDC
echo "peripheral" > /sys/devices/platform/soc/18844000.usb/musb-hdrc.0.auto/mode

#### 如果需要使用USB#1 作为 usb MTP gadget device, 请使用以下语句
# echo musb-hdrc.1.auto > /sys/kernel/config/usb_gadget/g1/UDC
# echo "peripheral" > /sys/devices/platform/soc/18850000.usb/musb-hdrc.1.auto/mode
