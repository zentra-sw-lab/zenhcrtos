#!/bin/bash

. $BR2_CONFIG > /dev/null 2>&1
export BR2_CONFIG

MKYAFFS2IMAGE=${TOPDIR}/build/tools/mkyaffs2image

if [ -d ${DATA_DIR} ] ; then
	echo "Generating user_data.img ....."

	#1. copy file to user_data dir
	cp -rf ${TOPDIR}/board/hc16xx/two_flash/a3300_nor_spinand/user_data/* ${DATA_DIR}/

	#2.Generate image file
	${MKYAFFS2IMAGE} ${DATA_DIR} ${IMAGES_DIR}/user_data.img ${CONFIG_MTD_SPINAND_PAGESIZE} ${CONFIG_MTD_SPINAND_ERASESIZE}
	echo "Generating user_data.img done"
fi
