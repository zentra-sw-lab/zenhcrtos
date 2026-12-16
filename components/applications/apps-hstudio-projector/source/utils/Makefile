cflags-y += -Wno-error=ignored-qualifiers
cflags-y += -Wno-error=narrowing

cflags-y += -Wno-error=int-conversion
cflags-y += -Wno-error=format-nonliteral
cflags-y += -Wno-error=type-limits
cflags-y += -Wno-error=missing-field-initializers
cflags-y += -Wno-error=sign-compare

__utils-y += actions_common.o
ifdef BR2_PACKAGE_SIMU_KEY_TEST
__utils-y += key_simu_test.o
endif

obj-y += __utils.o
