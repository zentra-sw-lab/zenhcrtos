APPS_HSTUDIO_PROJECTOR_SUPPORT_SEPARATE_OUTPUT = YES
APPS_HSTUDIO_PROJECTOR_DEPENDENCIES += $(apps_deps-y)
APPS_HSTUDIO_PROJECTOR_ALWAYS_BUILD = yes

APPS_HSTUDIO_PROJECTOR_DTS_NAME = $(basename $(filter %.dts,$(notdir $(call qstrip,$(CONFIG_CUSTOM_DTS_PATH)))))

ifneq ($(CONFIG_CUSTOM_DTS_PATH),)
define APPS_HSTUDIO_PROJECTOR_ENTRY_ADDR_FROM_DTS
	-rm -rf $(APPS_HSTUDIO_PROJECTOR_DIR)/.tmp-for-load-addr
	mkdir -p $(APPS_HSTUDIO_PROJECTOR_DIR)/.tmp-for-load-addr
	$(foreach dts,$(call qstrip,$(CONFIG_CUSTOM_DTS_PATH)),
		cp -f $(dts) $(APPS_HSTUDIO_PROJECTOR_DIR)/.tmp-for-load-addr/
	)
	echo "" >> $(APPS_HSTUDIO_PROJECTOR_DIR)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_PROJECTOR_DTS_NAME)).dts
	echo "unsigned int avp_load_addr = (HCRTOS_SYSMEM_OFFSET + 0x1000);" >> $(APPS_HSTUDIO_PROJECTOR_DIR)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_PROJECTOR_DTS_NAME)).dts
	gcc -O2 -I$(KERNEL_PKGD)/include -E -Wp,-MMD,$(APPS_HSTUDIO_PROJECTOR_DIR)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_PROJECTOR_DTS_NAME)).dtb.d.pre.tmp -nostdinc -undef -D__DTS__ -x assembler-with-cpp -o $(APPS_HSTUDIO_PROJECTOR_DIR)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_PROJECTOR_DTS_NAME)).dtb.dts.tmp $(APPS_HSTUDIO_PROJECTOR_DIR)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_PROJECTOR_DTS_NAME)).dts
	cat $(APPS_HSTUDIO_PROJECTOR_DIR)/.tmp-for-load-addr/$(strip $(APPS_HSTUDIO_PROJECTOR_DTS_NAME)).dtb.dts.tmp | grep avp_load_addr > $(APPS_HSTUDIO_PROJECTOR_DIR)/.tmp-for-load-addr/main.c
	echo -e " \
#include <stdio.h>\n \
int main(int argc, char **argv) \
{ \
	printf(\"0x%08x\", avp_load_addr | 0x80000000); \
	return 0; \
}" >> $(APPS_HSTUDIO_PROJECTOR_DIR)/.tmp-for-load-addr/main.c
	gcc -o $(APPS_HSTUDIO_PROJECTOR_DIR)/.tmp-for-load-addr/a.out $(APPS_HSTUDIO_PROJECTOR_DIR)/.tmp-for-load-addr/main.c
	$(TOPDIR)/build/scripts/update_entry_addr.sh \
		--genaddrout $(APPS_HSTUDIO_PROJECTOR_DIR)/.tmp-for-load-addr/a.out \
		--entryld $(APPS_HSTUDIO_PROJECTOR_PKGD)/entry.ld
endef
else ifeq ($(BR2_PACKAGE_APPS_HSTUDIO_PROJECTOR),y)
$(info "CONFIG_CUSTOM_DTS_PATH is not defined, not able to update entry address of avp application")
endif

APPS_HSTUDIO_PROJECTOR_SRC_DIR=$(TOPDIR)/components/applications/apps-hstudio-projector/source

ifdef BR2_PACKAGE_HSVC_VDEC_LOGO_CAST
ifndef BR2_PACKAGE_PROJECTOR_LITE
define APPS_HSTUDIO_PROJECTOR_INSTALL_FILES
	cp $(APPS_HSTUDIO_PROJECTOR_SRC_DIR)/res/*.264 ${IMAGES_DIR}/fs-partition1-root/ -rf;
endef
endif
endif

APPS_HSTUDIO_PROJECTOR_PRE_BUILD_HOOKS += APPS_HSTUDIO_PROJECTOR_ENTRY_ADDR_FROM_DTS APPS_HSTUDIO_PROJECTOR_INSTALL_FILES

$(eval $(generic-package))
