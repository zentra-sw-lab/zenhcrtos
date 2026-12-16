# 有线同屏器方案升级用户指南

有线同屏器SDK支持苹果有线扫描二维码升级和安卓APK有线升级。

## 1. 苹果有线扫描二维码升级

### 1.1 苹果有线扫描二维码升级原理

用户需要在自己的服务器上部署相应的苹果有线扫描二维码升级服务，手机先通过扫描二维码进入苹果有线升级网页，然后手机与苹果再进行同屏，然后点击网页上的升级按钮，这时候手机会把升级固件通过USB传给平台端接收进行升级。

### 1.2 苹果有线升级固件的名称

苹果有线升级固件的名称格式为：

```
IUM_(product name)_(data).bin
```

如：IUM_HC15A210_2305291622.bin

### 1.3 苹果有线升级固件的生成

当apps-hcusbcast应用编译完成后，会在output/images目录下生成一个苹果有线升级固件。该固件是由board/hc15xx/common/post-build.sh文件里的脚本命令使用apps-hcusbcast/source/tool目录下pcm2wav工具进行生成的，post-build.sh文件里的脚本命令如下：

```
if [ "${BR2_PACKAGE_APPS_HCUSBCAST}" = "y" ];then
	message "Generating IUM_*******_*******.bin .....!"
	rm -f ${IMAGES_DIR}/IUM*.bin
	${IMAGES_DIR}/pcm2wav \
	${IMAGES_DIR}/HCFOTA_${BR2_EXTERNAL_PRODUCT_NAME}_${firmware_version}.bin \
	${IMAGES_DIR}/IUM_${BR2_EXTERNAL_PRODUCT_NAME}_${firmware_version}.bin
	message "Generating IUM_${BR2_EXTERNAL_PRODUCT_NAME}_${firmware_version} done!"
fi
```

当用户使用自己的APP应用时，需要注意：

1.拷贝apps-hcusbcast/source/tool目录下pcm2wav工具到自己应用的source/tool目录下。

2.在对应的post-build.sh文件里加上生成固件执行命令，如下：

```
if [ "${BR2_PACKAGE_APPS_TEST}" = "y" ];then
	message "Generating IUM_*******_*******.bin .....!"
	rm -f ${IMAGES_DIR}/IUM*.bin
	${IMAGES_DIR}/pcm2wav \
	${IMAGES_DIR}/HCFOTA_${BR2_EXTERNAL_PRODUCT_NAME}_${firmware_version}.bin \
	${IMAGES_DIR}/IUM_${BR2_EXTERNAL_PRODUCT_NAME}_${firmware_version}.bin
	message "Generating IUM_${BR2_EXTERNAL_PRODUCT_NAME}_${firmware_version} done!"
fi
```

### 1.4 平台端苹果有线扫描二维码升级配置步骤

#### 1.4.1 修改二维码url路径

假设用户部署的苹果有线升级服务器IP为111.3.89.190:8080，请修改apps-hcusbcast/source/win_um_play.c文件里的IOS_UPGRADE_URL宏。

如：

```
#define IOS_UPGRADE_URL	"http://119.3.89.190:8080/upgrade/link/upgrade.html?"
```

改为

```
#define IOS_UPGRADE_URL	"http://111.3.89.190:8080/upgrade/link/upgrade.html?"
```

#### 1.4.2 放置升级固件到服务器上

用户需要把升级固件文件（IUM_xxx.bin）放在服务器相应的位置上。

## 2. 安卓有线升级

### 2.1 安卓有线升级原理

当安卓有线同屏上后，点击apk应用的固件升级选项，手机APK会自动读取平台端传递的json升级配置文件的url并访问该升级配置文件内容进行parse，并将升级软件版本信息显示在APK软件界面上，用户点击开始升级按钮，APK便会去下载json升级配置文件里填写升级固件的url，并把升级固件内容通过USB传递给手机进行升级。

### 2.2 安卓有线升级配置文件格式介绍

在apps-hcusbcast/source/hcusbcast_app目录下存放了一个安卓升级配置文件HCFOTA.json的例子：

```
{
	"FW_VER": "1.0.0",
	"FW_DATE": "2305192031",
	"FW_URL": "http://172.16.12.81:80/hccast/rtos/HC15A210/hcusbcast/HCFOTA_HC15A210_2305182031.bin",
	"APK_VER": "1.1.22",
	"APK_DATE": "20230328",
	"APK_URL": "172.16.12.81/hccast/apk/elfcast_1.1.22.apk",
	"TEST_MODE": "false"
}
```

升级主要关注以下几个字段：

1. <FW_DATE>字段为固件的生成时间，要与固件生成的时间一致。
1. <FW_URL>字段为升级固件的http url路径。

### 2.3 平台端安卓有线升级配置步骤

#### 2.3.1 修改升级配置json文件的url路径

修改apps-hcusbcast/source/hcusbcast_app目录下的cast_api.c里定义的AUM_UPG_URL宏的内容，把它改为自己的服务器url，并把升级配置json文件放置在服务器上，SDK demo里的url定义如下所示：

```
#ifdef __linux__
#define AUM_UPG_URL "http://172.16.12.81/hccast/linux/%s/hcusbcast/HCFOTA.json"
#else
#define AUM_UPG_URL "http://172.16.12.81/hccast/rtos/%s/hcusbcast/HCFOTA.json"
#endif
```

升级配置文件的url在代码里调用的地方如下所示。

```
int cast_usb_mirror_start(void)
{
	sys_data_t* sys_data = data_mgr_sys_get();
	sprintf(aum_param.fw_url, AUM_UPG_URL,(char*)sys_data->product_id);
}
```

#### 2.3.2 修改升级配置json文件里的固件日期和url路径

修改升级配置json文件里的FW_DATE和FW_URL字段。

#### 2.3.3 放置升级固件到服务器上

用户需要把升级固件文件（HCFOTA_xxx.bin）放在与升级配置json文件里FW_URL字段对应的http url路径即可。



