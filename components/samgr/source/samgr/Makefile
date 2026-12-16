cflags-y += -I$(src)/adapter
cflags-y += -I$(src)/registry
cflags-y += -I$(srctree)interfaces/kits/registry
cflags-y += -I$(srctree)interfaces/kits/samgr

__samgr-y += \
	registry/service_registry.o \
	source/samgr_lite.o

obj-y += __samgr.o
obj-y += source/
obj-y += adapter/
