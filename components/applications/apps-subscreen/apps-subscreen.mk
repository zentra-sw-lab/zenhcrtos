APPS_SUBSCREEN_VERSION  = db68a56d45bd5d882aa8a54fd76ccbc324515587
APPS_SUBSCREEN_SITE_METHOD = git
APPS_SUBSCREEN_SITE = ssh://git@hichiptech.gitlab.com:33888/hcrtos_sdk/apps-subscreen.git
APPS_SUBSCREEN_DEPENDENCIES += $(apps_deps-y)

APPS_SUBSCREEN_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(APPS_SUBSCREEN_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(APPS_SUBSCREEN_VERSION)

APPS_SUBSCREEN_MAKE_FLAGS ?= \
	CROSS_COMPILE=$(TARGET_CROSS) CXXFLAGS="$(TARGET_CXXFLAGS)" CFLAGS="$(TARGET_CFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"

APPS_SUBSCREEN_ALWAYS_BUILD = yes

APPS_SUBSCREEN_DTS_NAME = $(basename $(filter %.dts,$(notdir $(call qstrip,$(CONFIG_CUSTOM_DTS_PATH)))))

APPS_SUBSCREEN_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(APPS_SUBSCREEN_MAKE_ENV) $(MAKE) $(APPS_SUBSCREEN_MAKE_FLAGS) -C $(@D) clean

APPS_SUBSCREEN_BUILD_CMDS = rsync -au --chmod=u=rwX,go=rX  --exclude .svn --exclude .git --exclude .hg --exclude .bzr --exclude CVS $(TOPDIR)/components/applications/apps-subscreen/ $(@D) && \
		     if [ -f $(@D)/Makefile ];then \
		     mv $(@D)/source/Makefile $(@D)/Makefile.old; fi && \
		     cp $(@D)/source/Makefile.rtos $(@D)/Makefile;\
		     cp $(@D)/source/main.rtos.c $(@D)/main.c;\
		     cp $(@D)/source/subscreen_app/logo_bg.264 ${IMAGES_DIR}/fs-partition1-root/logo_bg.264;\
		     cp $(@D)/source/subscreen_app/language.264 ${IMAGES_DIR}/fs-partition1-root/language.264;\
			 mkdir -p $(@D)/src;\
			 ln -sf $(@D)/source/Makefile.src.rtos $(@D)/src/Makefile;\
			 ln -sf $(@D)/source/subscreen_app $(@D)/src/;\
		     $(TARGET_MAKE_ENV) $(APPS_SUBSCREEN_MAKE_ENV) $(MAKE) $(APPS_SUBSCREEN_MAKE_FLAGS) -C $(@D) all

APPS_SUBSCREEN_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(APPS_SUBSCREEN_MAKE_ENV) $(MAKE) $(APPS_SUBSCREEN_MAKE_FLAGS) -C $(@D) install

ifneq ($(CONFIG_CUSTOM_DTS_PATH),)
define APPS_SUBSCREEN_ENTRY_ADDR_FROM_DTS
	-rm -rf $(APPS_SUBSCREEN_DIR)/.tmp-for-load-addr
	mkdir -p $(APPS_SUBSCREEN_DIR)/.tmp-for-load-addr
	$(foreach dts,$(call qstrip,$(CONFIG_CUSTOM_DTS_PATH)),
		cp -f $(dts) $(APPS_SUBSCREEN_DIR)/.tmp-for-load-addr/
	)

	echo "" >> $(APPS_SUBSCREEN_DIR)/.tmp-for-load-addr/$(strip $(APPS_SUBSCREEN_DTS_NAME)).dts
	echo "unsigned int avp_load_addr = (HCRTOS_SYSMEM_OFFSET + 0x1000);" >> $(APPS_SUBSCREEN_DIR)/.tmp-for-load-addr/$(strip $(APPS_SUBSCREEN_DTS_NAME)).dts
	gcc -O2 -I$(KERNEL_PKGD)/include -E -Wp,-MMD,$(APPS_SUBSCREEN_DIR)/.tmp-for-load-addr/$(strip $(APPS_SUBSCREEN_DTS_NAME)).dtb.d.pre.tmp -nostdinc -undef -D__DTS__ -x assembler-with-cpp -o $(APPS_SUBSCREEN_DIR)/.tmp-for-load-addr/$(strip $(APPS_SUBSCREEN_DTS_NAME)).dtb.dts.tmp $(APPS_SUBSCREEN_DIR)/.tmp-for-load-addr/$(strip $(APPS_SUBSCREEN_DTS_NAME)).dts
	cat $(APPS_SUBSCREEN_DIR)/.tmp-for-load-addr/$(strip $(APPS_SUBSCREEN_DTS_NAME)).dtb.dts.tmp | grep avp_load_addr > $(APPS_SUBSCREEN_DIR)/.tmp-for-load-addr/main.c
	echo -e " \
#include <stdio.h>\n \
int main(int argc, char **argv) \
{ \
	printf(\"0x%08x\", avp_load_addr | 0x80000000); \
	return 0; \
}" >> $(APPS_SUBSCREEN_DIR)/.tmp-for-load-addr/main.c
	gcc -o $(APPS_SUBSCREEN_DIR)/.tmp-for-load-addr/a.out $(APPS_SUBSCREEN_DIR)/.tmp-for-load-addr/main.c
	$(TOPDIR)/build/scripts/update_entry_addr.sh \
		--genaddrout $(APPS_SUBSCREEN_DIR)/.tmp-for-load-addr/a.out \
		--entryld $(APPS_SUBSCREEN_DIR)/entry.ld

endef
else ifeq ($(BR2_PACKAGE_APPS_SUBSCREEN),y)
$(info "CONFIG_CUSTOM_DTS_PATH is not defined, not able to update entry address of avp application")
endif

APPS_SUBSCREEN_PRE_BUILD_HOOKS += APPS_SUBSCREEN_ENTRY_ADDR_FROM_DTS

$(eval $(generic-package))
