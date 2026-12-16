#!/bin/bash

if [ -f ${HOST_DIR}/bin/hcprecomp2 ] ; then
	HCPRECOMP2=${HOST_DIR}/bin/hcprecomp2
else
	HCPRECOMP2=${TOPDIR}/build/tools/hcprecomp2
fi

input_file="$1"
output_file="$2"
comp="$3"
version="$4"
magic=$'\x7fCMF'
reserved=$'\x7fRSV'

if [ $# -ne 4 ]; then
	echo "Usage: $0 <input> <output> <comp> <version>"
	exit 1
fi

data_file=$(mktemp)

case "${comp,,}" in
    gzip)
        gzip -kf9 -c "$input_file" > "$data_file"
        comp=$'GZIP'
        ;;
    lzma)
        lzma -zkf -c "$input_file" > "$data_file"
        comp=$'LZMA'
        ;;
    lzo1x)
        ${HCPRECOMP2} "$input_file" "$data_file"
        comp=$'LZOX'
        ;;
    *)
        cat "$input_file" > "$data_file"
        comp=$'NONE'
        ;;
esac

size=$(stat -c %s "$input_file")
crc=$(cksum "$input_file" | awk '{print $1}')

header_file=$(mktemp)
{
	printf '%4s' "$magic"
	printf '%4s' "$comp"

	# crc: 4字节大端
	printf '%02x' $(( crc & 0xff )) | xxd -r -p
	printf '%02x' $(( (crc >> 8) & 0xff )) | xxd -r -p
	printf '%02x' $(( (crc >> 16) & 0xff )) | xxd -r -p
	printf '%02x' $(( (crc >> 24) & 0xff )) | xxd -r -p

	# size: 4字节大端
	printf '%02x' $(( size & 0xff )) | xxd -r -p
	printf '%02x' $(( (size >> 8) & 0xff )) | xxd -r -p
	printf '%02x' $(( (size >> 16) & 0xff )) | xxd -r -p
	printf '%02x' $(( (size >> 24) & 0xff )) | xxd -r -p

	# version: 4字节
	printf '%02x' $(( version & 0xff )) | xxd -r -p
	printf '%02x' $(( (version >> 8) & 0xff )) | xxd -r -p
	printf '%02x' $(( (version >> 16) & 0xff )) | xxd -r -p
	printf '%02x' $(( (version >> 24) & 0xff )) | xxd -r -p

	# reserved[3]
	printf '%4s' "$reserved"
	printf '%4s' "$reserved"
	printf '%4s' "$reserved"
} > "$header_file"

cat "$header_file" "$data_file" > "$output_file"

rm -f "$header_file"
rm -f "$data_file"
