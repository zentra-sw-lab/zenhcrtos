APPS_HCAUTH_VERIFY_VERSION = 3c9db8a5393bdbc82fba776d336268ba7238924b
APPS_HCAUTH_VERIFY_SITE_METHOD = git
APPS_HCAUTH_VERIFY_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/apps-hcauth-verify.git
APPS_HCAUTH_VERIFY_DEPENDENCIES += $(apps_deps-y)
APPS_HCAUTH_VERIFY_ALWAYS_BUILD = yes
APPS_HCAUTH_VERIFY_SUPPORT_SEPARATE_OUTPUT = YES

APPS_HCAUTH_VERIFY_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(APPS_HCAUTH_VERIFY_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(APPS_HCAUTH_VERIFY_VERSION)

APPS_HCAUTH_VERIFY_DTS_NAME = $(basename $(filter %.dts,$(notdir $(call qstrip,$(CONFIG_CUSTOM_DTS_PATH)))))

APPS_HCAUTH_VERIFY_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(APPS_HCAUTH_VERIFY_MAKE_ENV) $(MAKE) $(APPS_HCAUTH_VERIFY_MAKE_FLAGS) -C $(@D) clean
APPS_HCAUTH_VERIFY_BUILD_CMDS = \
		     if [ -f $(@D)/Makefile ];then \
		     mv $(@D)/Makefile $(@D)/Makefile.old; fi && \
		     cp $(@D)/Makefile.rtos $(@D)/Makefile;\
		     cp $(@D)/main.rtos.c $(@D)/main.c;\
			 mkdir -p $(@D)/src;\
			 ln -sf $(@D)/Makefile.src.rtos $(@D)/src/Makefile;\
			 ln -sf $(@D)/hcauth_verify_app $(@D)/src/;\
		     $(TARGET_MAKE_ENV) $(APPS_HCAUTH_VERIFY_MAKE_ENV) $(MAKE) $(APPS_HCAUTH_VERIFY_MAKE_FLAGS) -C $(@D) all

APPS_HCAUTH_VERIFY_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(APPS_HCAUTH_VERIFY_MAKE_ENV) $(MAKE) $(APPS_HCAUTH_VERIFY_MAKE_FLAGS) -C $(@D) install

ifneq ($(CONFIG_CUSTOM_DTS_PATH),)
define APPS_HCAUTH_VERIFY_ENTRY_ADDR_FROM_DTS
	-rm -rf $(@D)/.tmp-for-load-addr
	mkdir -p $(@D)/.tmp-for-load-addr
	$(foreach dts,$(call qstrip,$(CONFIG_CUSTOM_DTS_PATH)),
		cp -f $(dts) $(@D)/.tmp-for-load-addr/
	)
	echo "" >> $(@D)/.tmp-for-load-addr/$(strip $(APPS_HCAUTH_VERIFY_DTS_NAME)).dts
	echo "unsigned int avp_load_addr = (HCRTOS_SYSMEM_OFFSET + 0x1000);" >> $(@D)/.tmp-for-load-addr/$(strip $(APPS_HCAUTH_VERIFY_DTS_NAME)).dts
	gcc -O2 -I$(KERNEL_PKGD)/include -E -Wp,-MMD,$(@D)/.tmp-for-load-addr/$(strip $(APPS_HCAUTH_VERIFY_DTS_NAME)).dtb.d.pre.tmp -nostdinc -undef -D__DTS__ -x assembler-with-cpp -o $(@D)/.tmp-for-load-addr/$(strip $(APPS_HCAUTH_VERIFY_DTS_NAME)).dtb.dts.tmp $(@D)/.tmp-for-load-addr/$(strip $(APPS_HCAUTH_VERIFY_DTS_NAME)).dts
	cat $(@D)/.tmp-for-load-addr/$(strip $(APPS_HCAUTH_VERIFY_DTS_NAME)).dtb.dts.tmp | grep avp_load_addr > $(@D)/.tmp-for-load-addr/main.c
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
else ifeq ($(BR2_PACKAGE_APPS_HCAUTH_VERIFY),y)
$(info "CONFIG_CUSTOM_DTS_PATH is not defined, not able to update entry address of avp application")
endif

APPS_HCAUTH_VERIFY_PRE_BUILD_HOOKS += APPS_HCAUTH_VERIFY_ENTRY_ADDR_FROM_DTS

$(eval $(generic-package))
