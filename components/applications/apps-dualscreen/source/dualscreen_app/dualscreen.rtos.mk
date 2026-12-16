DUALSCREEN_DIR_NAME ?= dualscreen_app

CSRCS += $(wildcard $(DUALSCREEN_DIR)/$(DUALSCREEN_DIR_NAME)/*.c)
CSRCS += $(shell find -L $(DUALSCREEN_DIR)/$(DUALSCREEN_DIR_NAME)/channel -name "*.c")
CSRCS += $(wildcard $(DUALSCREEN_DIR)/$(DUALSCREEN_DIR_NAME)/public/*.c)
CSRCS += $(shell find -L $(DUALSCREEN_DIR)/$(DUALSCREEN_DIR_NAME)/setup -name "*.c")
CSRCS += $(wildcard $(DUALSCREEN_DIR)/$(DUALSCREEN_DIR_NAME)/volume/*.c)

ifeq ($(CONFIG_APPS_DUALSCREEN_BATTERY_MONITOR),y)
	CSRCS += $(wildcard $(DUALSCREEN_DIR)/$(DUALSCREEN_DIR_NAME)/battery_monitor/*.c)
endif

ifeq ($(CONFIG_APPS_DUALSCREEN_LVGL_RESOLUTION_240P),y)
	CSRCS += $(shell find -L $(DUALSCREEN_DIR)/$(DUALSCREEN_DIR_NAME)/ui_rsc/320x240 -name "*.c")
else
	CSRCS += $(shell find -L $(DUALSCREEN_DIR)/$(DUALSCREEN_DIR_NAME)/ui_rsc/1280x720 -name "*.c")
endif


CFLAGS += -I$(DUALSCREEN_DIR)

