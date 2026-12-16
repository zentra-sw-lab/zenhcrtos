APPS_HCUSBCAST_C8_VERSION = 019c05719b4b74289e616d5a6842c57578f8fbea
APPS_HCUSBCAST_C8_SITE_METHOD = git
APPS_HCUSBCAST_C8_SITE = ssh://git@hichiptech.gitlab.com:33888/hccpkgs/apps-hcusbcast-c8.git
APPS_HCUSBCAST_C8_DEPENDENCIES += $(apps_deps-y)

APPS_HCUSBCAST_C8_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(APPS_HCUSBCAST_C8_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(APPS_HCUSBCAST_C8_VERSION)

APPS_HCUSBCAST_C8_MAKE_FLAGS ?= \
	CROSS_COMPILE=$(TARGET_CROSS) CXXFLAGS="$(TARGET_CXXFLAGS)" CFLAGS="$(TARGET_CFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"

APPS_HCUSBCAST_C8_ALWAYS_BUILD = yes

APPS_HCUSBCAST_C8_DTS_NAME = $(basename $(filter %.dts,$(notdir $(call qstrip,$(CONFIG_CUSTOM_DTS_PATH)))))

APPS_HCUSBCAST_C8_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(APPS_HCUSBCAST_C8_MAKE_ENV) $(MAKE) $(APPS_HCUSBCAST_C8_MAKE_FLAGS) -C $(@D) clean
		 
APPS_HCUSBCAST_C8_BUILD_CMDS = \
		     if [ -f $(@D)/Makefile ];then \
		     mv $(@D)/Makefile $(@D)/Makefile.old; fi && \
		     cp $(@D)/Makefile.rtos $(@D)/Makefile;\
		     cp $(@D)/main.rtos.c $(@D)/main.c;\
			 cp $(@D)/tool/pcm2wav ${IMAGES_DIR};\
			 cp $(@D)/hcusbcast_app/HCCAST_1920x1080.264 ${IMAGES_DIR}/fs-partition1-root/HCCAST_1920x1080.264;\
			 mkdir -p $(@D)/src;\
			 ln -sf $(@D)/Makefile.src.rtos $(@D)/src/Makefile;\
			 ln -sf $(@D)/hcusbcast_app $(@D)/src/;\
		     $(TARGET_MAKE_ENV) $(APPS_HCUSBCAST_MAKE_ENV) $(MAKE) $(APPS_HCUSBCAST_MAKE_FLAGS) -C $(@D) all

APPS_HCUSBCAST_C8_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(APPS_HCUSBCAST_C8_MAKE_ENV) $(MAKE) -C $(@D) install
ifneq ($(BR2_PACKAGE_HCCAST_USBMIRROR_SLAVE),y)
ifeq ($(CONFIG_APPS_IUM)$(BR2_PACKAGE_WOLFSSL),yy)
APPS_HCUSBCAST_C8_DEPENDENCIES += wolfssl
endif
ifeq ($(CONFIG_APPS_IUM)$(BR2_PACKAGE_LIBOPENSSL),yy)
APPS_HCUSBCAST_C8_DEPENDENCIES += libopenssl
endif
endif



ifneq ($(CONFIG_CUSTOM_DTS_PATH),)
define APPS_HCUSBCAST_C8_ENTRY_ADDR_FROM_DTS
	-rm -rf $(@D)/.tmp-for-load-addr
	mkdir -p $(@D)/.tmp-for-load-addr
	$(foreach dts,$(call qstrip,$(CONFIG_CUSTOM_DTS_PATH)),
		cp -f $(dts) $(@D)/.tmp-for-load-addr/
	)

	echo "" >> $(@D)/.tmp-for-load-addr/$(strip $(APPS_HCUSBCAST_C8_DTS_NAME)).dts
	echo "unsigned int avp_load_addr = (HCRTOS_SYSMEM_OFFSET + 0x1000);" >> $(@D)/.tmp-for-load-addr/$(strip $(APPS_HCUSBCAST_C8_DTS_NAME)).dts
	gcc -O2 -I$(KERNEL_PKGD)/include -E -Wp,-MMD,$(@D)/.tmp-for-load-addr/$(strip $(APPS_HCUSBCAST_C8_DTS_NAME)).dtb.d.pre.tmp -nostdinc -undef -D__DTS__ -x assembler-with-cpp -o $(@D)/.tmp-for-load-addr/$(strip $(APPS_HCUSBCAST_C8_DTS_NAME)).dtb.dts.tmp $(@D)/.tmp-for-load-addr/$(strip $(APPS_HCUSBCAST_C8_DTS_NAME)).dts
	cat $(@D)/.tmp-for-load-addr/$(strip $(APPS_HCUSBCAST_C8_DTS_NAME)).dtb.dts.tmp | grep avp_load_addr > $(@D)/.tmp-for-load-addr/main.c
	echo -e " \
#include <stdio.h>\n \
int main(int argc, char **argv) \
{ \
	printf(\"0x%08x\", avp_load_addr | 0x80000000); \
	return 0; \
}" >> $(@D)/.tmp-for-load-addr/main.c
	gcc -o $(@D)/.tmp-for-load-addr/a.out $(@D)/.tmp-for-load-addr/main.c
	$(TOPDIR)/build/scripts/update_entry_addr.sh \
		--genaddrout $(@D)/.tmp-for-load-addr/a.out \
		--entryld $(@D)/entry.ld

endef
else ifeq ($(BR2_PACKAGE_APPS_HCUSBCAST_C8),y)
$(info "CONFIG_CUSTOM_DTS_PATH is not defined, not able to update entry address of avp application")
endif

APPS_HCUSBCAST_C8_PRE_BUILD_HOOKS += APPS_HCUSBCAST_C8_ENTRY_ADDR_FROM_DTS

$(eval $(generic-package))

