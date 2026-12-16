#!/bin/bash
rm configs/jx_B01_wireless_sink_defconfig
sleep 1
cp output/.config configs/jx_B01_wireless_sink_defconfig
sleep 1
rm -rf ./output*
sleep 1

make O=output-bl jx_B01_wireless_sink_bl_defconfig
sleep 1
make O=output-bl all
sleep 1
make jx_B01_wireless_sink_defconfig 
sleep 1
make all

echo "build all OK\r\n"
