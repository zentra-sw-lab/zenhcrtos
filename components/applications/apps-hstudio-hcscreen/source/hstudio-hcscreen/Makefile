cflags-y += -Wno-error=ignored-qualifiers
cflags-y += -Wno-error=narrowing

cflags-y += -Wno-error=int-conversion
cflags-y += -Wno-error=format-nonliteral
cflags-y += -Wno-error=type-limits
cflags-y += -Wno-error=missing-field-initializers
cflags-y += -Wno-error=sign-compare

C_SOURCES := $(notdir $(wildcard $(src)/*.c))
CPP_SOURCES := $(notdir $(wildcard $(src)/*.cpp))
APP_OBJS := $(C_SOURCES:.c=.o) $(CPP_SOURCES:.cpp=.o)

__app-y += libui.o $(APP_OBJS)

obj-y += __app.o
