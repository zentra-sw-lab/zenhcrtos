#!/bin/bash

rm -rf images_dailybuild
mkdir images_dailybuild
touch images_dailybuild/dailybuild.result.txt
touch images_dailybuild/dailybuild.fail.txt

daily_build_result="Success"

function log()
{
	echo -e "$1"
	echo -e "$1" >> images_dailybuild/dailybuild.result.txt
}

function log_fail()
{
	echo -e "$1"
	echo -e "$1" >> images_dailybuild/dailybuild.fail.txt
}

rm -rf output*
log "Building using hichip_hc16xx_db_b3100_v20_projector_bl_defconfig ..."
make O=output-bl hichip_hc16xx_db_b3100_v20_projector_bl_defconfig
make O=output-bl all
log "Building using hichip_hc16xx_db_b3100_v20_projector_defconfig ..."
make hichip_hc16xx_db_b3100_v20_projector_defconfig
make all
if [ ! -f output/images/for-debug/HCFOTA.bin ] ; then
	log_fail "Building $defconfig fail!!!"
	daily_build_result="Fail"
fi


if [ "$daily_build_result" == "Fail" ] ; then
	cat images_dailybuild/dailybuild.fail.txt
	exit 1;
fi
