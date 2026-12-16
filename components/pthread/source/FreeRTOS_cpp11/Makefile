cflags-y += -I$(src)/FreeRTOS/cpp11_gcc/
cflags-y += -I$(src)/FreeRTOS/cpp11_gcc/std

__freertos_cpp11-y += \
	FreeRTOS/cpp11_gcc/freertos_time.o \
	FreeRTOS/cpp11_gcc/gthr_key.o \
	FreeRTOS/cpp11_gcc/thread.o \
	FreeRTOS/cpp11_gcc/iostream.o \
	libstdc++_gcc/v10/mutex.o \
	libstdc++_gcc/v10/condition_variable.o \
	libstdc++_gcc/v10/chrono.o \
	libstdc++_gcc/v10/ostream-inst.o \
	libstdc++_gcc/v10/future.o \
	libstdc++_gcc/v10/libatomic.o

obj-y += __freertos_cpp11.o
