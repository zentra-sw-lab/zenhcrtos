APPS_HSTUDIO_MULTIDIS_VERSION = ef110acbe4e562e3dc363115e957d73046561954
APPS_HSTUDIO_MULTIDIS_SITE_METHOD = git
APPS_HSTUDIO_MULTIDIS_SITE = ssh://git@hichiptech.gitlab.com:33888/hcrtos_sdk/apps-hstudio-multidis.git

APPS_HSTUDIO_MULTIDIS_SUPPORT_SEPARATE_OUTPUT = YES
APPS_HSTUDIO_MULTIDIS_DEPENDENCIES += $(apps_deps-y)
APPS_HSTUDIO_MULTIDIS_ALWAYS_BUILD = yes

APPS_HSTUDIO_MULTIDIS_MAKE_FLAGS ?= \
	CROSS_COMPILE=$(TARGET_CROSS) CXXFLAGS="$(TARGET_CXXFLAGS)" CFLAGS="$(TARGET_CFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"

APPS_HSTUDIO_MULTIDIS_DTS_NAME = $(basename $(filter %.dts,$(notdir $(call qstrip,$(CONFIG_CUSTOM_DTS_PATH)))))

APPS_HSTUDIO_MULTIDIS_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(APPS_HSTUDIO_MULTIDIS_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(APPS_HSTUDIO_MULTIDIS_VERSION)

APPS_HSTUDIO_MULTIDIS_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(APPS_HSTUDIO_MULTIDIS_MAKE_ENV) $(MAKE) $(APPS_HSTUDIO_MULTIDIS_MAKE_FLAGS) -C $(@D) clean

APPS_HSTUDIO_MULTIDIS_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(APPS_HSTUDIO_MULTIDIS_MAKE_ENV) $(MAKE) -C $(@D) install

APPS_HSTUDIO_MULTIDIS_BUILD_CMDS = \
	$(TARGET_MAKE_ENV) $(APPS_HSTUDIO_MULTIDIS_MAKE_ENV) $(MAKE) $(APPS_HSTUDIO_MULTIDIS_MAKE_FLAGS) -C $(@D) all

ifneq ($(CONFIG_CUSTOM_DTS_PATH),)
define APPS_HSTUDIO_MULTIDIS_ENTRY_ADDR_FROM_DTS
	-rm -rf $(@D)/.tmp-for-load-addr
	mkdir -p $(@D)/.tmp-for-load-addr
	$(foreach dts,$(call qstrip,$(CONFIG_CUSTOM_DTS_PATH)),
		cp -f $(dts) $(@D)/.tmp-for-load-addr/
	)
	echo "" >> $(@D)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_MULTIDIS_DTS_NAME)).dts
	echo "unsigned int avp_load_addr = (HCRTOS_SYSMEM_OFFSET + 0x1000);" >> $(@D)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_MULTIDIS_DTS_NAME)).dts
	gcc -O2 -I$(KERNEL_PKGD)/include -E -Wp,-MMD,$(@D)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_MULTIDIS_DTS_NAME)).dtb.d.pre.tmp -nostdinc -undef -D__DTS__ -x assembler-with-cpp -o $(@D)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_MULTIDIS_DTS_NAME)).dtb.dts.tmp $(@D)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_MULTIDIS_DTS_NAME)).dts
	cat $(@D)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_MULTIDIS_DTS_NAME)).dtb.dts.tmp | grep avp_load_addr > $(@D)/.tmp-for-load-addr/main.c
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
else ifeq ($(BR2_PACKAGE_APPS_HSTUDIO_MULTIDIS),y)
$(info "CONFIG_CUSTOM_DTS_PATH is not defined, not able to update entry address of avp application")
endif

APPS_HSTUDIO_MULTIDIS_PRE_BUILD_HOOKS += APPS_HSTUDIO_MULTIDIS_ENTRY_ADDR_FROM_DTS

$(eval $(generic-package))
