cflags-y += -Wno-error=ignored-qualifiers
cflags-y += -Wno-error=narrowing

cflags-y += -Wno-error=int-conversion
cflags-y += -Wno-error=format-nonliteral
cflags-y += -Wno-error=type-limits
cflags-y += -Wno-error=missing-field-initializers
cflags-y += -Wno-error=sign-compare

C_SOURCES := $(notdir $(wildcard $(src)/*.c))
CPP_SOURCES := $(notdir $(wildcard $(src)/*.cpp))

ifdef BR2_PACKAGE_PROJECTOR_FLATTEN_FILELIST
CPP_SOURCES := $(filter-out actions_idd_filelist.cpp,$(CPP_SOURCES))
else
CPP_SOURCES := $(filter-out actions_idd_filelist2.cpp,$(CPP_SOURCES))
endif

APP_OBJS := $(C_SOURCES:.c=.o) $(CPP_SOURCES:.cpp=.o)

__app-y += $(APP_OBJS)

obj-y += __app.o
