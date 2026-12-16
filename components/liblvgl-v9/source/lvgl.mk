LVGL_DIR ?= ${shell pwd}

# Collect assembly files, but exclude ARM-specific optimizations for non-ARM architectures
# Helium (MVE) is ARM Cortex-M specific, NEON is ARM Cortex-A specific
ASRCS += $(shell find $(LVGL_DIR)/src -type f -name '*.S' ! -path '*/helium/*' ! -path '*/neon/*')
CSRCS += $(shell find $(LVGL_DIR)/src -type f -name '*.c')
CSRCS += $(shell find $(LVGL_DIR)/demos -type f -name '*.c')
CSRCS += $(shell find $(LVGL_DIR)/examples -type f -name '*.c')
CXXEXT := .cpp
CXXSRCS += $(shell find $(LVGL_DIR)/src -type f -name '*${CXXEXT}')

AFLAGS += -I$(LVGL_DIR)
CFLAGS += -I$(LVGL_DIR)
CXXFLAGS += -I$(LVGL_DIR)
