#ifndef __SAMGR_LAYER_INIT_H
#define __SAMGR_LAYER_INIT_H
#ifdef __cplusplus
#if __cplusplus
extern "C" {
#endif
#endif
typedef void (*InitCall)(void);

#define USED_ATTR __attribute__((used))

#ifdef __HCRTOS__
#define LAYER_INITCALL(func, layer, clayer, priority)                                                                  \
        static const InitCall USED_ATTR __zinitcall_##layer##_##func                                                   \
                __attribute__((section(".zinitcall." clayer #priority ".init"))) = func

#define SYS_CALL(name, step)                                                                                           \
	do {                                                                                                           \
		InitCall *initcall = (InitCall *)(SYS_BEGIN(name, step));                                              \
		InitCall *initend = (InitCall *)(SYS_END(name, step));                                                 \
		for (; initcall < initend; initcall++) {                                                               \
			(*initcall)();                                                                                 \
		}                                                                                                      \
	} while (0)

#define MODULE_CALL(name, step)                                                                                        \
	do {                                                                                                           \
		InitCall *initcall = (InitCall *)(MODULE_BEGIN(name, step));                                           \
		InitCall *initend = (InitCall *)(MODULE_END(name, step));                                              \
		for (; initcall < initend; initcall++) {                                                               \
			(*initcall)();                                                                                 \
		}                                                                                                      \
	} while (0)

#define SYS_BEGIN(name, step)                                                                                          \
	({                                                                                                             \
		extern InitCall __zinitcall_sys_##name##_start;                                                        \
		InitCall *initCall = &__zinitcall_sys_##name##_start;                                                  \
		(initCall);                                                                                            \
	})

#define SYS_END(name, step)                                                                                            \
	({                                                                                                             \
		extern InitCall __zinitcall_sys_##name##_end;                                                          \
		InitCall *initCall = &__zinitcall_sys_##name##_end;                                                    \
		(initCall);                                                                                            \
	})

#define MODULE_BEGIN(name, step)                                                                                       \
	({                                                                                                             \
		extern InitCall __zinitcall_##name##_start;                                                            \
		InitCall *initCall = &__zinitcall_##name##_start;                                                      \
		(initCall);                                                                                            \
	})
#define MODULE_END(name, step)                                                                                         \
	({                                                                                                             \
		extern InitCall __zinitcall_##name##_end;                                                              \
		InitCall *initCall = &__zinitcall_##name##_end;                                                        \
		(initCall);                                                                                            \
	})

#define APP_CALL(name, step)                                                                                           \
	do {                                                                                                           \
		InitCall *initcall = (InitCall *)(APP_BEGIN(name, step));                                              \
		InitCall *initend = (InitCall *)(APP_END(name, step));                                                 \
		for (; initcall < initend; initcall++) {                                                               \
			(*initcall)();                                                                                 \
		}                                                                                                      \
	} while (0)

#define APP_BEGIN(name, step)                                                                                          \
	({                                                                                                             \
		extern InitCall __zinitcall_app_##name##_start;                                                        \
		InitCall *initCall = &__zinitcall_app_##name##_start;                                                  \
		(initCall);                                                                                            \
	})

#define APP_END(name, step)                                                                                            \
	({                                                                                                             \
		extern InitCall __zinitcall_app_##name##_end;                                                          \
		InitCall *initCall = &__zinitcall_app_##name##_end;                                                    \
		(initCall);                                                                                            \
	})

#define SYS_INIT(name)                                                                                                 \
	do {                                                                                                           \
		SYS_CALL(name, 0);                                                                                     \
	} while (0)

#define MODULE_INIT(name)                                                                                              \
	do {                                                                                                           \
		MODULE_CALL(name, 0);                                                                                  \
	} while (0)

#define INIT_APP_CALL(name)                                                                                            \
	do {                                                                                                           \
		APP_CALL(name, 0);                                                                                     \
	} while (0)
#else
#define LAYER_INIT_LEVEL_0 0
#define LAYER_INIT_LEVEL_1 1
#define LAYER_INIT_LEVEL_2 2
#define LAYER_INIT_LEVEL_3 3
#define LAYER_INIT_LEVEL_4 4
#define CTOR_VALUE_device 100
#define CTOR_VALUE_core 110
#define CTOR_VALUE_sys_service 120
#define CTOR_VALUE_sys_feature 130
#define CTOR_VALUE_app_service 140
#define CTOR_VALUE_app_feature 150
#define CTOR_VALUE_run  700
#define LAYER_INITCALL(func, layer, clayer, priority)                                                                  \
        static __attribute__(                                                                                          \
                (constructor(CTOR_VALUE_##layer + LAYER_INIT_LEVEL_##priority))) void BOOT_##layer##priority##func()   \
        {                                                                                                              \
                func();                                                                                                \
        }
#endif

// Default priority is 2, priority range is [0, 4]
#define LAYER_INITCALL_DEF(func, layer, clayer) LAYER_INITCALL(func, layer, clayer, 2)

#define SYS_SERVICE_INIT(func) LAYER_INITCALL_DEF(func, sys_service, "sys.service")
#define SYS_SERVICE_INIT_PRI(func, priority) LAYER_INITCALL(func, sys_service, "sys.service", priority)
#define SYS_FEATURE_INIT(func) LAYER_INITCALL_DEF(func, sys_feature, "sys.feature")
#define SYS_FEATURE_INIT_PRI(func, priority) LAYER_INITCALL(func, sys_feature, "sys.feature", priority)
#define SYS_RUN(func) LAYER_INITCALL_DEF(func, run, "run")
#define SYS_RUN_PRI(func, priority) LAYER_INITCALL(func, run, "run", priority)
#define SYSEX_SERVICE_INIT(func) LAYER_INITCALL_DEF(func, app_service, "app.service")
#define SYSEX_SERVICE_INIT_PRI(func, priority) LAYER_INITCALL(func, app_service, "app.service", priority)
#define SYSEX_FEATURE_INIT(func) LAYER_INITCALL_DEF(func, app_feature, "app.feature")
#define SYSEX_FEATURE_INIT_PRI(func, priority) LAYER_INITCALL(func, app_feature, "app.feature", priority)
#define APP_SERVICE_INIT(func) LAYER_INITCALL_DEF(func, app_service, "app.service")
#define APP_SERVICE_INIT_PRI(func, priority) LAYER_INITCALL(func, app_service, "app.service", priority)
#define APP_FEATURE_INIT(func) LAYER_INITCALL_DEF(func, app_feature, "app.feature")
#define APP_FEATURE_INIT_PRI(func, priority) LAYER_INITCALL(func, app_feature, "app.feature", priority)

#ifdef __cplusplus
#if __cplusplus
}
#endif
#endif
#endif
