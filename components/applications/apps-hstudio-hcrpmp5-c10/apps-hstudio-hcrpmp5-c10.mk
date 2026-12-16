#APPS_HSTUDIO_HCRPMP5_C10_DEBUG:=TRUE

ifdef APPS_HSTUDIO_HCRPMP5_C10_DEBUG
APPS_HSTUDIO_HCRPMP5_C10_SITE_METHOD = UNDEFINED
APPS_HSTUDIO_HCRPMP5_C10_OVERRIDE_SRCDIR = $(TOPDIR)/components/applications/apps-hstudio-hcrpmp5-c10/source
else
APPS_HSTUDIO_HCRPMP5_C10_VERSION  = 4a295b4e71b6425b43055114d6e82b6a19a2cadb
APPS_HSTUDIO_HCRPMP5_C10_SITE_METHOD = git
APPS_HSTUDIO_HCRPMP5_C10_SITE = ssh://git@hichiptech.gitlab.com:33888/hcrtos_sdk/apps-hstudio-hcrpmp5-c10.git
endif

APPS_HSTUDIO_HCRPMP5_C10_DEPENDENCIES += $(apps_deps-y)

APPS_HSTUDIO_HCRPMP5_C10_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(APPS_HSTUDIO_HCRPMP5_C10_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(APPS_HSTUDIO_HCRPMP5_C10_VERSION)

APPS_HSTUDIO_HCRPMP5_C10_MAKE_FLAGS ?= \
	CROSS_COMPILE=$(TARGET_CROSS) CXXFLAGS="$(TARGET_CXXFLAGS)" CFLAGS="$(TARGET_CFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"

APPS_HSTUDIO_HCRPMP5_C10_ALWAYS_BUILD = yes

APPS_HSTUDIO_HCRPMP5_C10_DTS_NAME = $(basename $(filter %.dts,$(notdir $(call qstrip,$(CONFIG_CUSTOM_DTS_PATH)))))

APPS_HSTUDIO_HCRPMP5_C10_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(APPS_HSTUDIO_HCRPMP5_C10_MAKE_ENV) $(MAKE) $(APPS_HSTUDIO_HCRPMP5_C10_MAKE_FLAGS) -C $(@D) clean

APPS_HSTUDIO_HCRPMP5_C10_BUILD_CMDS = $(TARGET_MAKE_ENV) $(APPS_HSTUDIO_HCRPMP5_C10_MAKE_ENV) $(MAKE) $(APPS_HSTUDIO_HCRPMP5_C10_MAKE_FLAGS) -C $(@D) all

APPS_HSTUDIO_HCRPMP5_C10_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(APPS_HSTUDIO_HCRPMP5_C10_MAKE_ENV) $(MAKE) $(APPS_HSTUDIO_HCRPMP5_C10_MAKE_FLAGS) -C $(@D) install

ifneq ($(CONFIG_CUSTOM_DTS_PATH),)
define APPS_HSTUDIO_HCRPMP5_C10_ENTRY_ADDR_FROM_DTS
	-rm -rf $(APPS_HSTUDIO_HCRPMP5_C10_DIR)/.tmp-for-load-addr
	mkdir -p $(APPS_HSTUDIO_HCRPMP5_C10_DIR)/.tmp-for-load-addr
	$(foreach dts,$(call qstrip,$(CONFIG_CUSTOM_DTS_PATH)),
		cp -f $(dts) $(APPS_HSTUDIO_HCRPMP5_C10_DIR)/.tmp-for-load-addr/
	)
	echo "" >> $(APPS_HSTUDIO_HCRPMP5_C10_DIR)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_HCRPMP5_C10_DTS_NAME)).dts
	echo "unsigned int avp_load_addr = (HCRTOS_SYSMEM_OFFSET + 0x1000);" >> $(APPS_HSTUDIO_HCRPMP5_C10_DIR)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_HCRPMP5_C10_DTS_NAME)).dts
	gcc -O2 -I$(KERNEL_PKGD)/include -E -Wp,-MMD,$(APPS_HSTUDIO_HCRPMP5_C10_DIR)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_HCRPMP5_C10_DTS_NAME)).dtb.d.pre.tmp -nostdinc -undef -D__DTS__ -x assembler-with-cpp -o $(APPS_HSTUDIO_HCRPMP5_C10_DIR)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_HCRPMP5_C10_DTS_NAME)).dtb.dts.tmp $(APPS_HSTUDIO_HCRPMP5_C10_DIR)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_HCRPMP5_C10_DTS_NAME)).dts
	cat $(APPS_HSTUDIO_HCRPMP5_C10_DIR)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_HCRPMP5_C10_DTS_NAME)).dtb.dts.tmp | grep avp_load_addr > $(APPS_HSTUDIO_HCRPMP5_C10_DIR)/.tmp-for-load-addr/main.c
	echo -e " \
#include <stdio.h>\n \
int main(int argc, char **argv) \
{ \
	printf(\"0x%08x\", avp_load_addr | 0x80000000); \
	return 0; \
}" >> $(APPS_HSTUDIO_HCRPMP5_C10_DIR)/.tmp-for-load-addr/main.c
	gcc -o $(APPS_HSTUDIO_HCRPMP5_C10_DIR)/.tmp-for-load-addr/a.out $(APPS_HSTUDIO_HCRPMP5_C10_DIR)/.tmp-for-load-addr/main.c
	$(TOPDIR)/build/scripts/update_entry_addr.sh \
		--genaddrout $(APPS_HSTUDIO_HCRPMP5_C10_DIR)/.tmp-for-load-addr/a.out \
		--entryld $(APPS_HSTUDIO_HCRPMP5_C10_DIR)/entry.ld
endef
else ifeq ($(BR2_PACKAGE_APPS_HSTUDIO_HCRPMP5_C10),y)
$(info "CONFIG_CUSTOM_DTS_PATH is not defined, not able to update entry address of avp application")
endif

APPS_HSTUDIO_HCRPMP5_C10_PRE_BUILD_HOOKS += APPS_HSTUDIO_HCRPMP5_C10_ENTRY_ADDR_FROM_DTS

$(eval $(generic-package))
