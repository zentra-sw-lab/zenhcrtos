# Kernel build output directory (relative to $(obj))
KERNEL_BUILD_DIR := ../../kernel

# Kernel source directory (relative to $(src))
KERNEL_SRC := ../../../../kernel/source

lib-y := display_options.o
lib-y += uart.o
lib-y += stub.o ctype.o printf.o

# Kernel objects output to bl/build/kernel/ instead of source tree
lib-y += $(KERNEL_BUILD_DIR)/lib/fdt/fdt_api.o
lib-y += $(KERNEL_BUILD_DIR)/lib/fdt/fdt.o
lib-y += $(KERNEL_BUILD_DIR)/lib/fdt/fdt_ro.o
lib-y += $(KERNEL_BUILD_DIR)/lib/fdt/fdt_rw.o
lib-y += $(KERNEL_BUILD_DIR)/drivers/clock/hc_clk_gate.o
lib-y += $(KERNEL_BUILD_DIR)/drivers/clock/hc_cpu_clk.o
lib-y += $(KERNEL_BUILD_DIR)/drivers/gpio/gpio.o
lib-y += $(KERNEL_BUILD_DIR)/drivers/pinmux/pinmux.o
lib-y += $(KERNEL_BUILD_DIR)/lib/libc/alloc.o
lib-y += $(KERNEL_BUILD_DIR)/lib/libc/mallocr.o
lib-y += $(KERNEL_BUILD_DIR)/lib/libc/freer.o
lib-y += $(KERNEL_BUILD_DIR)/lib/libc/callocr.o
lib-y += $(KERNEL_BUILD_DIR)/lib/libc/reallocr.o
lib-y += $(KERNEL_BUILD_DIR)/lib/libc/isatty.o
lib-y += $(KERNEL_BUILD_DIR)/lib/crc/crc32.o
lib-y += $(KERNEL_BUILD_DIR)/arch/mips/cpu.o
lib-y += $(KERNEL_BUILD_DIR)/arch/mips/init_hook.o
lib-y += $(KERNEL_BUILD_DIR)/arch/mips/hcprogrammer.o
lib-y += $(KERNEL_BUILD_DIR)/arch/mips/lib/mips-atomic.o

CFLAGS_printf.o += -Wno-implicit-fallthrough

# LZMA library objects
ifeq ($(CONFIG_MINIBOOT_LIB_LZMA),y)
lib-y += $(KERNEL_BUILD_DIR)/lib/lzma/LzmaDec.o
lib-y += $(KERNEL_BUILD_DIR)/lib/lzma/LzmaUtils.o
endif

ifeq ($(CONFIG_MINIBOOT_LIB_GZIP),y)
cflags-y += -Wno-implicit-fallthrough -Wno-sign-compare
lib-y += $(KERNEL_BUILD_DIR)/lib/zlib/gunzip.o
endif


# MIPS architecture specific objects
ifeq ($(CONFIG_SOC_HC15XX),y)
MIPS_ARCH := mips32r1
else ifeq ($(CONFIG_SOC_HC16XX),y)
MIPS_ARCH := mips74kef
else ifeq ($(CONFIG_SOC_HC17XX),y)
MIPS_ARCH := mips74kef
endif

ifdef MIPS_ARCH
MIPS_ARCH_OBJS := boot.o init_hook.o cache.o mips-bswap.o icache.o
lib-y += $(addprefix $(KERNEL_BUILD_DIR)/arch/mips/$(MIPS_ARCH)/,$(MIPS_ARCH_OBJS))
endif

# Custom build rules: compile from kernel/source to bl/build/kernel
$(obj)/$(KERNEL_BUILD_DIR)/%.o: $(src)/$(KERNEL_SRC)/%.c
	@echo "Compiling $@"
	@mkdir -p $(@D)
	$(Q)$(CC) -c $(__cflags-y) $(CFLAGS_$(@F)) -o $@ $<

$(obj)/$(KERNEL_BUILD_DIR)/%.o: $(src)/$(KERNEL_SRC)/%.S
	@echo "Compiling $@"
	@mkdir -p $(@D)
	$(Q)$(AS) -c $(__asflags-y) $(CFLAGS_$(@F)) -o $@ $<

$(obj)/$(KERNEL_BUILD_DIR)/lib/fdt/fdt_api.o: $(DTS).dtb

cflags-y += -DCONFIG_OF_EMBED
cflags-y += -DCONFIG_DEFAULT_DEVICE_TREE=\"$(CONFIG_MINIBOOT_DEFAULT_DEVICE_TREE)\"
cflags-y += -Wno-sign-compare
cflags-y += -DCONFIG_MEM_NR_MMZ=1

obj-y += lib.o
