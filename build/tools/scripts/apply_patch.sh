#!/bin/bash

#
# 命令：
# ./build/tools/scripts/apply_patch.sh [参数] 
#
# 参数说明:
# 不带参数 : 将patch_source所有补丁包解压, 解压后文件合并成一个目录patch_all。
# all      : 将patch_source所有补丁包解压, 解压后文件合并成一个目录patch_all。并且将patch_all目录文件复制到sdk中，完成打补丁。
#
# 操作步骤：
# 1. 在sdk顶级目录新建patch_source文件夹, eg: hcrtos/patch_source
# 2. 将ftp服务器下载的补丁压缩包放到patch_source目录
# 3. 执行命令 ./build/tools/scripts/apply_patch.sh xxx
#
# 请参考《补丁的获取和打补丁》
#

CURRENT_DIR=`pwd`
SDK_PATH=${CURRENT_DIR}/
PATCH_DIR=${CURRENT_DIR}/patch_source
UNZIP_DIR=${PATCH_DIR}/patch
UNZIP_DIR_SOURCE_PATCH_ALL=${PATCH_DIR}/patch/patch_all

# 声明存储补丁文件名的数组
declare -a file_names

# 彩色输出函数
function color_echo() {
    local color=$1
    shift
    echo -e "\033[${color}m$@\033[0m"
}

# 扫描补丁包
scan_directory() {
    local current_dir="$1"
    for file in "$current_dir"/*; do
        if [ -f "$file" ]; then
			# 过滤patch.sh
			if [[ "$file" =~ ".rar" ]]; then
				# 获取纯文件名（不含路径）
				filename=$(basename -- "$file")

				# 移除.rar后缀并添加到新数组
				file_names+=("${filename%.rar}")

				echo "sacn patch: $filename"
			fi
		fi
	done
}

function get_patch_name()
{
	scan_directory ${PATCH_DIR}
}

function apply_patch_one()
{
	patch_name=$1

	# 1. 解压
	unrar x "${PATCH_DIR}/${patch_name}.rar" ${UNZIP_DIR} > /dev/null 2>&1
	if [ $? -ne 0 ] ; then
		color_echo  "31" "unrar ${patch_name}.rar falied"
		exit 1
	fi

	# 2. 将补丁目录中的source目录文件复制到patch_all目录中
	echo "cp -rf ${UNZIP_DIR}/${patch_name}/source/* ${UNZIP_DIR_SOURCE_PATCH_ALL}"
	cp -rf ${UNZIP_DIR}/${patch_name}/source/* ${UNZIP_DIR_SOURCE_PATCH_ALL}
	if [ $? -ne 0 ] ; then
		color_echo  "31" "apply ${patch_name}.rar falied"
		exit 1
	fi
}

function apply_patches()
{
	patch_all=$1

	rm -rf ${UNZIP_DIR}
	mkdir -p ${UNZIP_DIR}
	mkdir -p ${UNZIP_DIR_SOURCE_PATCH_ALL}

	# 扫描补丁包
	get_patch_name

	# 合并补丁
	for item in "${file_names[@]}"; do
		#echo "$item"
		apply_patch_one $item $1
		if [ $? -ne 0 ] ; then
			color_echo  "31" "apply_patch_one $item falied"
			exit 1
		fi
	done

	color_echo  "35" "merge patch done, try to apply patches"

	# 打补丁
	if [ "${patch_all}" == "all" ]; then
		cp -rf ${UNZIP_DIR_SOURCE_PATCH_ALL}/* ${SDK_PATH}
		echo "cp -rf ${UNZIP_DIR_SOURCE_PATCH_ALL}/* ${SDK_PATH}"
		color_echo  "35" "apply patches done"
	else
		color_echo  "31" "Please execute the command to complete apply patches:"
		color_echo  "31" "./build/tools/scripts/apply_patch.sh all"
	fi
}

echo "SDK_PATH=${SDK_PATH}"
echo "PATCH_DIR=${PATCH_DIR}"
echo "UNZIP_DIR=${UNZIP_DIR}"

# 检查补丁目录是否存在
if [ ! -d ${PATCH_DIR} ]; then
	color_echo "33" "warning: $PATCH_DIR is not exist"
	exit 1
fi

apply_patches $1

