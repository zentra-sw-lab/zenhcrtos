#!/bin/bash
#rm configs/ctxscreen_a3100_defconfig
#sleep 1
#cp output/.config configs/ctxscreen_a3100_defconfig
sleep 1
rm -rf ./output*
sleep 1

make O=output-bl ctxscreen_a3100_bl_defconfig
sleep 1
make O=output-bl all
sleep 1
make ctxscreen_a3100_defconfig 
sleep 1
make all

echo "build all OK\r\n"
