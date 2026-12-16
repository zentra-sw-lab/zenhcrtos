DUALSCREEN_DIR_NAME ?= dualscreen_app
DUALSCREEN_SRC += $(wildcard $(CUR_APP_DIR)/$(DUALSCREEN_DIR_NAME)/*.c)
DUALSCREEN_SRC += $(shell find -L $(CUR_APP_DIR)/$(DUALSCREEN_DIR_NAME)/channel -name "*.c")
DUALSCREEN_SRC += $(wildcard $(CUR_APP_DIR)/$(DUALSCREEN_DIR_NAME)/public/*.c)
DUALSCREEN_SRC += $(shell find -L $(CUR_APP_DIR)/$(DUALSCREEN_DIR_NAME)/setup -name "*.c")
DUALSCREEN_SRC += $(wildcard $(CUR_APP_DIR)/$(DUALSCREEN_DIR_NAME)/volume/*.c)

ifeq ($(BATTERY_MONITOR_SUPPORT),BATTERY_MONITOR_SUPPORT)
	DUALSCREEN_SRC += $(wildcard $(CUR_APP_DIR)/$(DUALSCREEN_DIR_NAME)/battery_monitor/*.c)
endif

ifeq ($(APPS_RESOLUTION_240P_SUPPORT),APPS_RESOLUTION_240P_SUPPORT)
	DUALSCREEN_SRC += $(shell find -L $(CUR_APP_DIR)/$(DUALSCREEN_DIR_NAME)/ui_rsc/320x240 -name "*.c")
else
	DUALSCREEN_SRC += $(shell find -L $(CUR_APP_DIR)/$(DUALSCREEN_DIR_NAME)/ui_rsc/1280x720 -name "*.c")
endif

#DUALSCREEN_CPP_SRC += $(shell find -L $(CUR_APP_DIR)/DUALSCREEN_app -name "*.cpp")

