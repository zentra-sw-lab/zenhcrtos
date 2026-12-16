# Add include paths for HBT API headers
# From hbt_tests/ to app_api/include/ relative path: ../../hclib/hbt/source/app_api/include
cflags-y += -I$(PREBUILT_BASE_DIR)/usr/include

# HBT test source files
hbt_tests-y += main.o
hbt_tests-y += ios_dual_arch_test.o
hbt_tests-y += bt_test_helper.o
hbt_tests-y += bt_test_audio_rtos.o
hbt_tests-y += bt_test_sco_audio_rtos.o

obj-y += hbt_tests.o
