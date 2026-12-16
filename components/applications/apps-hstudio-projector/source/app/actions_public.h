/* actions_public.h */
#ifndef __ACTIONS_PUBLIC_H__
#define __ACTIONS_PUBLIC_H__

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void actions_set_key_disable(bool disable);
bool actions_get_key_disable(void);
void actions_watchdog_stop(void);
int actions_app_command_upgrade(const char *url);

#ifdef __cplusplus
}
#endif

#endif
